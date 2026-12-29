#include "ArchiveStorageReader.h"

#include "ArchiveError.h"
#include "Binary.h"
#include "Compression.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <ostream>
#include <string>
#include <utility>

namespace unityasset {

namespace {

constexpr uint64_t kMaxBlocksInfoUncompressedSize = 128ull * 1024 * 1024;
constexpr uint64_t kMaxDataBlockUncompressedSize = 512ull * 1024 * 1024;
constexpr uint32_t kMaxBlockCount = 1'000'000;
constexpr uint32_t kMaxNodeCount = 1'000'000;
constexpr size_t kMaxSignatureLength = 64;
constexpr size_t kMaxVersionStringLength = 512;
constexpr size_t kMaxNodePathLength = 65535;
constexpr uint64_t kCopyChunkSize = 64 * 1024;

bool CheckedAdd(uint64_t left, uint64_t right, uint64_t& result) {
    if (right > std::numeric_limits<uint64_t>::max() - left) {
        return false;
    }
    result = left + right;
    return true;
}

std::string Quote(const std::string& value) {
    return "'" + value + "'";
}

// Sequential reader used only for the header fields at the start of a file.
class FileCursor {
public:
    FileCursor(std::ifstream& input, uint64_t fileSize) : input_(input), fileSize_(fileSize) {}

    [[nodiscard]] uint64_t Position() const noexcept { return position_; }

    void ReadExact(void* destination, size_t size) {
        if (size > fileSize_ - position_) {
            ThrowFormatError("unexpected end of file while reading the archive header");
        }
        input_.clear();
        input_.seekg(static_cast<std::streamoff>(position_), std::ios::beg);
        input_.read(static_cast<char*>(destination), static_cast<std::streamsize>(size));
        if (!input_ || static_cast<size_t>(input_.gcount()) != size) {
            ThrowIoError("failed to read the archive header");
        }
        position_ += size;
    }

    uint32_t U32BE() {
        uint8_t bytes[4] = {};
        ReadExact(bytes, sizeof(bytes));
        return (static_cast<uint32_t>(bytes[0]) << 24) |
               (static_cast<uint32_t>(bytes[1]) << 16) |
               (static_cast<uint32_t>(bytes[2]) << 8) |
               static_cast<uint32_t>(bytes[3]);
    }

    uint64_t U64BE() {
        const uint64_t high = U32BE();
        const uint64_t low = U32BE();
        return (high << 32) | low;
    }

    std::string CString(size_t maxLength) {
        std::string result;
        for (;;) {
            uint8_t value = 0;
            ReadExact(&value, 1);
            if (value == 0) {
                return result;
            }
            if (result.size() >= maxLength) {
                ThrowFormatError("header string exceeds the allowed length of " +
                                 std::to_string(maxLength) + " bytes");
            }
            result.push_back(static_cast<char>(value));
        }
    }

private:
    std::ifstream& input_;
    uint64_t fileSize_;
    uint64_t position_ = 0;
};

}  // namespace

ArchiveStorageReader::ArchiveStorageReader(std::filesystem::path path)
    : path_(std::move(path)) {}

void ArchiveStorageReader::OpenInput() const {
    input_.close();
    input_.clear();
    input_.open(path_, std::ios::binary);
    if (!input_) {
        ThrowIoError("cannot open archive '" + PathToUtf8(path_) + "'");
    }

    input_.seekg(0, std::ios::end);
    const std::streampos end = input_.tellg();
    if (end < 0) {
        ThrowIoError("cannot determine the size of archive '" + PathToUtf8(path_) + "'");
    }
    fileSize_ = static_cast<uint64_t>(end);

    input_.seekg(0, std::ios::beg);
    if (!input_) {
        ThrowIoError("cannot seek in archive '" + PathToUtf8(path_) + "'");
    }
}

void ArchiveStorageReader::Initialize() {
    header_ = {};
    blocksInfo_ = {};
    directoryInfo_ = {};
    serializedHeaderSize_ = 0;
    headerSize_ = 0;
    headerPadding_.Clear();
    blocksInfoOffset_ = 0;
    dataOffset_ = 0;
    sourceDataLimit_ = 0;
    decompressedBlocksInfo_.Clear();
    uncompressedBlocksOffsets_.clear();
    compressedBlocksOffsets_.clear();
    totalUncompressedSize_ = 0;
    totalCompressedSize_ = 0;
    cachedBlockIndex_ = -1;
    cachedBlockData_.Clear();

    OpenInput();
    ReadHeader();
    ReadBlocksAndDirectory();
}

void ArchiveStorageReader::ReadHeader() {
    FileCursor cursor(input_, fileSize_);

    header_.signature = cursor.CString(kMaxSignatureLength);
    if (header_.signature != ArchiveStorageHeader::kSignature) {
        if (header_.signature == "UnityWeb" || header_.signature == "UnityRaw" ||
            header_.signature == "UnityArchive") {
            ThrowUnsupportedError("archive signature " + Quote(header_.signature) +
                                  " is not supported; only UnityFS is implemented");
        }
        ThrowFormatError("unrecognized archive signature " + Quote(header_.signature));
    }

    header_.version = cursor.U32BE();
    if (header_.version > 8) {
        ThrowFormatError("UnityFS version " + std::to_string(header_.version) +
                         " is newer than the maximum version 8 accepted by the "
                         "2022.3.74f1 reader");
    }

    header_.unityVersion = cursor.CString(kMaxVersionStringLength);
    header_.unityRevision = cursor.CString(kMaxVersionStringLength);
    header_.size = cursor.U64BE();
    header_.compressedBlocksInfoSize = cursor.U32BE();
    header_.uncompressedBlocksInfoSize = cursor.U32BE();
    header_.flags = cursor.U32BE();

    if (header_.compressedBlocksInfoSize > header_.uncompressedBlocksInfoSize) {
        ThrowFormatError("compressed blocks info size " +
                         std::to_string(header_.compressedBlocksInfoSize) +
                         " exceeds uncompressed size " +
                         std::to_string(header_.uncompressedBlocksInfoSize));
    }
    if ((header_.flags & kArchiveFlagsOldWebPluginCompatibility) != 0) {
        ThrowUnsupportedError(
            "archive flag 0x100 (old web-plugin compatibility) is not supported");
    }

    serializedHeaderSize_ = cursor.Position();
    headerSize_ = ArchiveStorageHeader::GetHeaderSize(header_);
    if (headerSize_ < serializedHeaderSize_) {
        ThrowFormatError("computed header size is smaller than the serialized header fields");
    }
    if (headerSize_ > fileSize_) {
        ThrowFormatError("header size " + std::to_string(headerSize_) +
                         " exceeds file size " + std::to_string(fileSize_));
    }
    if (header_.uncompressedBlocksInfoSize > kMaxBlocksInfoUncompressedSize) {
        ThrowFormatError("blocks info uncompressed size " +
                         std::to_string(header_.uncompressedBlocksInfoSize) +
                         " exceeds the safety limit of " +
                         std::to_string(kMaxBlocksInfoUncompressedSize) + " bytes");
    }

    headerPadding_ = ReadFileRange(serializedHeaderSize_, headerSize_ - serializedHeaderSize_);

    blocksInfoOffset_ = ArchiveStorageHeader::GetBlocksInfoOffsetChecked(header_);
    if (blocksInfoOffset_ == kInvalidOffset) {
        ThrowFormatError("cannot compute the blocks info offset from the declared archive size " +
                         std::to_string(header_.size));
    }
    if (blocksInfoOffset_ > fileSize_ ||
        header_.compressedBlocksInfoSize > fileSize_ - blocksInfoOffset_) {
        ThrowFormatError("blocks info range (offset " + std::to_string(blocksInfoOffset_) +
                         ", size " + std::to_string(header_.compressedBlocksInfoSize) +
                         ") lies outside the file of size " + std::to_string(fileSize_));
    }

    dataOffset_ = ArchiveStorageHeader::GetDataOffset(header_);
    if (dataOffset_ > fileSize_) {
        ThrowFormatError("data offset " + std::to_string(dataOffset_) +
                         " lies outside the file of size " + std::to_string(fileSize_));
    }

    const uint32_t compressionRaw = header_.flags & kArchiveFlagsCompressionTypeMask;
    Buffer stored = ReadFileRange(blocksInfoOffset_, header_.compressedBlocksInfoSize);

    if (compressionRaw == static_cast<uint32_t>(CompressionType::None)) {
        if (header_.compressedBlocksInfoSize != header_.uncompressedBlocksInfoSize) {
            ThrowFormatError("uncompressed blocks info has mismatched sizes (" +
                             std::to_string(header_.compressedBlocksInfoSize) + " stored, " +
                             std::to_string(header_.uncompressedBlocksInfoSize) + " declared)");
        }
        decompressedBlocksInfo_ = std::move(stored);
    } else {
        Buffer decompressed(static_cast<size_t>(header_.uncompressedBlocksInfoSize));
        DecompressArchiveData(static_cast<CompressionType>(compressionRaw), stored.Data(),
                              stored.Size(), decompressed.Data(), decompressed.Size(),
                              "blocks info");
        decompressedBlocksInfo_ = std::move(decompressed);
    }
}

void ArchiveStorageReader::ReadBlocksAndDirectory() {
    ByteReader reader(decompressedBlocksInfo_.Data(), decompressedBlocksInfo_.Size());

    reader.ReadBytes(blocksInfo_.hash.data(), blocksInfo_.hash.size());

    const uint32_t blockCount = reader.U32BE();
    if (blockCount > kMaxBlockCount) {
        ThrowFormatError("block count " + std::to_string(blockCount) +
                         " exceeds the safety limit of " + std::to_string(kMaxBlockCount));
    }
    if (static_cast<uint64_t>(blockCount) > reader.Remaining() / 10) {
        ThrowFormatError("block count " + std::to_string(blockCount) +
                         " exceeds the remaining blocks info data");
    }

    blocksInfo_.blocks.resize(blockCount);
    for (ArchiveStorageHeader::StorageBlock& block : blocksInfo_.blocks) {
        block.uncompressedSize = reader.U32BE();
        block.compressedSize = reader.U32BE();
        block.flags = reader.U16BE();
    }

    if ((header_.flags & kArchiveFlagsBlocksAndDirectoryInfoCombined) != 0) {
        const uint32_t nodeCount = reader.U32BE();
        if (nodeCount > kMaxNodeCount) {
            ThrowFormatError("node count " + std::to_string(nodeCount) +
                             " exceeds the safety limit of " + std::to_string(kMaxNodeCount));
        }
        if (static_cast<uint64_t>(nodeCount) > reader.Remaining() / 21) {
            ThrowFormatError("node count " + std::to_string(nodeCount) +
                             " exceeds the remaining directory data");
        }

        directoryInfo_.nodes.resize(nodeCount);
        for (ArchiveStorageHeader::Node& node : directoryInfo_.nodes) {
            node.offset = reader.U64BE();
            node.size = reader.U64BE();
            node.flags = reader.U32BE();
            node.path = reader.ReadCString(kMaxNodePathLength);
        }
    }

    uncompressedBlocksOffsets_.reserve(static_cast<size_t>(blockCount) + 1);
    compressedBlocksOffsets_.reserve(static_cast<size_t>(blockCount) + 1);
    uncompressedBlocksOffsets_.push_back(0);
    compressedBlocksOffsets_.push_back(0);

    uint64_t uncompressedTotal = 0;
    uint64_t compressedTotal = 0;
    for (const ArchiveStorageHeader::StorageBlock& block : blocksInfo_.blocks) {
        if (!CheckedAdd(uncompressedTotal, block.uncompressedSize, uncompressedTotal)) {
            ThrowFormatError("uncompressed block sizes overflow a 64-bit offset");
        }
        if (!CheckedAdd(compressedTotal, block.compressedSize, compressedTotal)) {
            ThrowFormatError("compressed block sizes overflow a 64-bit offset");
        }
        uncompressedBlocksOffsets_.push_back(uncompressedTotal);
        compressedBlocksOffsets_.push_back(compressedTotal);
    }
    totalUncompressedSize_ = uncompressedTotal;
    totalCompressedSize_ = compressedTotal;

    uint64_t dataEnd = 0;
    if (!CheckedAdd(dataOffset_, totalCompressedSize_, dataEnd) || dataEnd > fileSize_) {
        ThrowFormatError("data blocks (offset " + std::to_string(dataOffset_) +
                         ", size " + std::to_string(totalCompressedSize_) +
                         ") extend past the file of size " + std::to_string(fileSize_));
    }

    if (IsBlocksInfoAtTheEnd()) {
        if (blocksInfoOffset_ < dataOffset_ || dataEnd > blocksInfoOffset_) {
            ThrowFormatError("data blocks overlap or follow the blocks info stored at the end");
        }
        sourceDataLimit_ = blocksInfoOffset_;
    } else {
        uint64_t blocksInfoEnd = 0;
        if (!CheckedAdd(blocksInfoOffset_, header_.compressedBlocksInfoSize, blocksInfoEnd) ||
            blocksInfoEnd > dataOffset_) {
            ThrowFormatError("data offset " + std::to_string(dataOffset_) +
                             " overlaps the blocks info");
        }
        sourceDataLimit_ = fileSize_;
    }

    for (const ArchiveStorageHeader::Node& node : directoryInfo_.nodes) {
        if (node.offset > totalUncompressedSize_ ||
            node.size > totalUncompressedSize_ - node.offset) {
            ThrowFormatError("node " + Quote(node.path) + " range (offset " +
                             std::to_string(node.offset) + ", size " +
                             std::to_string(node.size) +
                             ") exceeds the uncompressed data size " +
                             std::to_string(totalUncompressedSize_));
        }
    }
}

Buffer ArchiveStorageReader::ReadFileRange(uint64_t offset, uint64_t size) const {
    if (offset > fileSize_ || size > fileSize_ - offset) {
        ThrowFormatError("requested file range (offset " + std::to_string(offset) + ", size " +
                         std::to_string(size) + ") lies outside the file of size " +
                         std::to_string(fileSize_));
    }
    if (size > static_cast<uint64_t>(std::numeric_limits<size_t>::max()) ||
        size > static_cast<uint64_t>(std::numeric_limits<std::streamsize>::max())) {
        ThrowFormatError("requested file range is too large to read in one piece");
    }
    if (size == 0) {
        return Buffer();
    }

    Buffer data(static_cast<size_t>(size));
    input_.clear();
    input_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    input_.read(reinterpret_cast<char*>(data.Data()), static_cast<std::streamsize>(size));
    if (!input_ || static_cast<uint64_t>(input_.gcount()) != size) {
        ThrowIoError("failed to read " + std::to_string(size) + " bytes at offset " +
                     std::to_string(offset) + " from '" + PathToUtf8(path_) + "'");
    }
    return data;
}

void ArchiveStorageReader::CopyFileRangeTo(std::ostream& out, uint64_t offset,
                                           uint64_t size) const {
    if (offset > fileSize_ || size > fileSize_ - offset) {
        ThrowFormatError("requested copy range lies outside the source archive");
    }

    uint64_t copied = 0;
    while (copied < size) {
        const uint64_t chunk = std::min(kCopyChunkSize, size - copied);
        const Buffer bytes = ReadFileRange(offset + copied, chunk);
        out.write(reinterpret_cast<const char*>(bytes.Data()),
                  static_cast<std::streamsize>(bytes.Size()));
        if (!out) {
            ThrowIoError("failed to write output archive data");
        }
        copied += chunk;
    }
}

const Buffer& ArchiveStorageReader::ReadBlock(uint32_t blockIndex) const {
    if (blockIndex >= blocksInfo_.blocks.size()) {
        ThrowFormatError("block index " + std::to_string(blockIndex) +
                         " is out of range (block count " +
                         std::to_string(blocksInfo_.blocks.size()) + ")");
    }
    if (cachedBlockIndex_ == static_cast<int64_t>(blockIndex)) {
        return cachedBlockData_;
    }

    const ArchiveStorageHeader::StorageBlock& block = blocksInfo_.blocks[blockIndex];
    const CompressionType type = block.Compression();
    if (block.IsStreamed() && type != CompressionType::Lzma &&
        type != CompressionType::None) {
        ThrowUnsupportedError("streamed data block " + std::to_string(blockIndex) +
                              " uses unsupported compression " + CompressionTypeName(type));
    }
    if (block.uncompressedSize > kMaxDataBlockUncompressedSize) {
        ThrowFormatError("data block " + std::to_string(blockIndex) + " uncompressed size " +
                         std::to_string(block.uncompressedSize) +
                         " exceeds the safety limit of " +
                         std::to_string(kMaxDataBlockUncompressedSize) + " bytes");
    }

    uint64_t blockOffset = 0;
    if (!CheckedAdd(dataOffset_, compressedBlocksOffsets_[blockIndex], blockOffset) ||
        blockOffset > sourceDataLimit_ ||
        block.compressedSize > sourceDataLimit_ - blockOffset) {
        ThrowFormatError("data block " + std::to_string(blockIndex) +
                         " lies outside the data area");
    }

    Buffer result;

    if (type == CompressionType::None) {
        if (block.compressedSize != block.uncompressedSize) {
            ThrowFormatError("uncompressed data block " + std::to_string(blockIndex) +
                             " has mismatched sizes (" +
                             std::to_string(block.compressedSize) + " stored, " +
                             std::to_string(block.uncompressedSize) + " declared)");
        }
        result = ReadFileRange(blockOffset, block.compressedSize);
    } else if (!block.IsStreamed() && block.compressedSize == block.uncompressedSize) {
        // ArchiveStorageReader::FillChunkCachedBlock @ 0x141011aa0 stores the
        // block directly when compressed and uncompressed sizes are equal.
        // ArchiveStorageReader::FillStreamCachedBlock always runs the
        // streaming decompressor, so this shortcut is limited to chunk blocks.
        result = ReadFileRange(blockOffset, block.compressedSize);
    } else {
        const Buffer compressed = ReadFileRange(blockOffset, block.compressedSize);
        result.Resize(static_cast<size_t>(block.uncompressedSize));
        DecompressArchiveData(type, compressed.Data(), compressed.Size(), result.Data(),
                              result.Size(), "data block");
    }

    cachedBlockIndex_ = static_cast<int64_t>(blockIndex);
    cachedBlockData_ = std::move(result);
    return cachedBlockData_;
}

Buffer ArchiveStorageReader::ReadNode(uint32_t nodeIndex) const {
    const ArchiveStorageHeader::DirectoryInfo& directory = directoryInfo_;
    if (nodeIndex >= directory.nodes.size()) {
        ThrowFormatError("node index " + std::to_string(nodeIndex) +
                         " is out of range (node count " +
                         std::to_string(directory.nodes.size()) + ")");
    }

    const ArchiveStorageHeader::Node& node = directory.nodes[nodeIndex];
    if (node.size == 0) {
        return Buffer();
    }
    if (node.size > static_cast<uint64_t>(std::numeric_limits<size_t>::max())) {
        ThrowFormatError("node " + Quote(node.path) + " is too large for this process");
    }
    if (node.offset < uncompressedBlocksOffsets_.front() ||
        node.offset >= uncompressedBlocksOffsets_.back()) {
        ThrowFormatError("node " + Quote(node.path) + " starts outside the block data");
    }

    Buffer output(static_cast<size_t>(node.size));

    const auto next = std::upper_bound(uncompressedBlocksOffsets_.begin(),
                                       uncompressedBlocksOffsets_.end(), node.offset);
    size_t blockIndex = next == uncompressedBlocksOffsets_.begin()
                            ? 0
                            : static_cast<size_t>((next - uncompressedBlocksOffsets_.begin()) - 1);

    uint64_t position = node.offset;
    uint64_t remaining = node.size;
    size_t outputPosition = 0;

    while (remaining > 0) {
        if (blockIndex >= blocksInfo_.blocks.size()) {
            ThrowFormatError("node " + Quote(node.path) +
                             " extends beyond the available data blocks");
        }
        const uint64_t blockStart = uncompressedBlocksOffsets_[blockIndex];
        const uint64_t blockEnd = uncompressedBlocksOffsets_[blockIndex + 1];
        if (position >= blockEnd) {
            ++blockIndex;
            continue;
        }

        const uint64_t withinBlock = position - blockStart;
        const Buffer& blockData = ReadBlock(static_cast<uint32_t>(blockIndex));
        if (blockData.Size() != static_cast<size_t>(blockEnd - blockStart)) {
            ThrowFormatError("data block " + std::to_string(blockIndex) +
                             " produced an unexpected size");
        }

        const uint64_t available = blockEnd - position;
        const uint64_t take = std::min(remaining, available);
        std::memcpy(output.Data() + outputPosition, blockData.Data() + withinBlock,
                    static_cast<size_t>(take));

        position += take;
        outputPosition += static_cast<size_t>(take);
        remaining -= take;
        ++blockIndex;
    }

    return output;
}

void ArchiveStorageReader::CloseInputForReplace() const {
    input_.close();
    input_.clear();
}

void ArchiveStorageReader::ReopenInputAfterReplace() const {
    OpenInput();
}

}  // namespace unityasset
