#include "ArchiveStorageCreator.h"

#include "ArchiveError.h"
#include "Binary.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

namespace unityasset {

namespace {

constexpr uint64_t kMaxBlocksInfoSerializedSize = std::numeric_limits<uint32_t>::max();

bool CheckedAdd(uint64_t left, uint64_t right, uint64_t& result) {
    if (right > std::numeric_limits<uint64_t>::max() - left) {
        return false;
    }
    result = left + right;
    return true;
}

bool SameFile(const std::filesystem::path& left, const std::filesystem::path& right) {
    std::error_code ec;
    if (!std::filesystem::exists(left, ec) || ec) {
        return false;
    }
    const bool equivalent = std::filesystem::equivalent(left, right, ec);
    return !ec && equivalent;
}

void WriteBytes(std::ofstream& out, const std::vector<uint8_t>& bytes) {
    if (bytes.empty()) {
        return;
    }
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    if (!out) {
        ThrowIoError("failed to write output archive");
    }
}

void WriteZeros(std::ofstream& out, uint64_t count) {
    static constexpr uint8_t kZeros[4096] = {};
    while (count > 0) {
        const uint64_t chunk = std::min<uint64_t>(count, sizeof(kZeros));
        out.write(reinterpret_cast<const char*>(kZeros), static_cast<std::streamsize>(chunk));
        if (!out) {
            ThrowIoError("failed to write padding to output archive");
        }
        count -= chunk;
    }
}

std::vector<uint8_t> SerializeHeader(const ArchiveStorageHeader::Header& header,
                                     const std::vector<uint8_t>& padding) {
    std::vector<uint8_t> bytes;
    ArchiveStorageHeader::WriteHeader(bytes, header);
    bytes.insert(bytes.end(), padding.begin(), padding.end());
    return bytes;
}

std::filesystem::path MakeTempPath(const std::filesystem::path& outputPath) {
    std::filesystem::path tempPath = outputPath;
    tempPath += L".tmp";
    return tempPath;
}

void RemoveQuietly(const std::filesystem::path& path) {
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}

}  // namespace

// Writes to a temporary file beside outputPath, then replaces the output.
// When outputPath is the source archive, the reader's input handle is closed
// only after the temporary file is complete and reopened afterwards.
void ArchiveStorageCreator::ReplaceOutput(const std::filesystem::path& tempPath,
                                          const std::filesystem::path& outputPath) const {
    const bool sameFile = SameFile(outputPath, reader_.GetPath());

    if (sameFile) {
        reader_.CloseInputForReplace();
    }

    std::error_code ec;
    std::filesystem::remove(outputPath, ec);
    if (ec) {
        if (sameFile) {
            reader_.ReopenInputAfterReplace();
        }
        RemoveQuietly(tempPath);
        ThrowIoError("cannot replace output archive '" + PathToUtf8(outputPath) +
                     "': " + ec.message());
    }

    std::filesystem::rename(tempPath, outputPath, ec);
    if (ec) {
        if (sameFile) {
            reader_.ReopenInputAfterReplace();
        }
        RemoveQuietly(tempPath);
        ThrowIoError("cannot move temporary archive to '" + PathToUtf8(outputPath) +
                     "': " + ec.message());
    }

    if (sameFile) {
        reader_.ReopenInputAfterReplace();
    }
}

void ArchiveStorageCreator::WritePreserved(const std::filesystem::path& outputPath) const {
    const ArchiveStorageReader& reader = reader_;
    const std::filesystem::path tempPath = MakeTempPath(outputPath);
    RemoveQuietly(tempPath);

    std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
    if (!out) {
        ThrowIoError("cannot create output archive '" + PathToUtf8(tempPath) + "'");
    }

    try {
        const std::vector<uint8_t> headerBytes =
            SerializeHeader(reader.header_, reader.headerPadding_);
        if (headerBytes.size() != reader.headerSize_) {
            ThrowFormatError("header serialization size mismatch");
        }
        WriteBytes(out, headerBytes);

        if (reader.IsBlocksInfoAtTheEnd()) {
            // Header, [data + gaps up to blocks info], stored blocks info, tail.
            if (reader.blocksInfoOffset_ < reader.headerSize_) {
                ThrowFormatError("blocks info at the end overlaps the header");
            }
            reader.CopyFileRangeTo(out, reader.headerSize_,
                                   reader.blocksInfoOffset_ - reader.headerSize_);
            reader.CopyFileRangeTo(out, reader.blocksInfoOffset_,
                                   reader.header_.compressedBlocksInfoSize);
            const uint64_t blocksInfoEnd =
                reader.blocksInfoOffset_ + reader.header_.compressedBlocksInfoSize;
            if (blocksInfoEnd < reader.fileSize_) {
                reader.CopyFileRangeTo(out, blocksInfoEnd, reader.fileSize_ - blocksInfoEnd);
            }
        } else {
            // Front layout: everything after the header stays in place.
            reader.CopyFileRangeTo(out, reader.headerSize_, reader.fileSize_ - reader.headerSize_);
        }

        out.flush();
        if (!out) {
            ThrowIoError("failed to flush output archive '" + PathToUtf8(tempPath) + "'");
        }
        out.close();
        if (!out) {
            ThrowIoError("failed to close output archive '" + PathToUtf8(tempPath) + "'");
        }
    } catch (...) {
        out.close();
        RemoveQuietly(tempPath);
        throw;
    }

    ReplaceOutput(tempPath, outputPath);
}

void ArchiveStorageCreator::RepackUncompressed(const std::filesystem::path& outputPath) const {
    const ArchiveStorageReader& reader = reader_;
    const std::filesystem::path tempPath = MakeTempPath(outputPath);
    RemoveQuietly(tempPath);

    ArchiveStorageHeader::Header newHeader = reader.header_;
    ArchiveStorageHeader::BlocksInfo newBlocks = reader.blocksInfo_;

    for (ArchiveStorageHeader::StorageBlock& block : newBlocks.blocks) {
        block.compressedSize = block.uncompressedSize;
        block.flags = 0;
    }

    const bool hasDirectory =
        (newHeader.flags & kArchiveFlagsBlocksAndDirectoryInfoCombined) != 0;

    std::vector<uint8_t> blocksInfoBytes;
    ArchiveStorageHeader::WriteBlocksInfo(blocksInfoBytes, newBlocks);
    if (hasDirectory) {
        ArchiveStorageHeader::WriteDirectoryInfo(blocksInfoBytes, reader.directoryInfo_);
    }
    if (blocksInfoBytes.size() > kMaxBlocksInfoSerializedSize) {
        ThrowFormatError("rebuilt blocks info is too large for a 32-bit size field");
    }

    newHeader.flags =
        (newHeader.flags & ~kArchiveFlagsCompressionTypeMask) |
        kArchiveFlagsBlocksAndDirectoryInfoCombined;
    newHeader.compressedBlocksInfoSize = static_cast<uint32_t>(blocksInfoBytes.size());
    newHeader.uncompressedBlocksInfoSize = static_cast<uint32_t>(blocksInfoBytes.size());

    const bool atEnd = (newHeader.flags & kArchiveFlagsBlocksInfoAtTheEnd) != 0;
    const uint64_t headerSize = ArchiveStorageHeader::GetHeaderSize(newHeader);
    const uint64_t serializedHeaderSize = ArchiveStorageHeader::GetSerializedHeaderSize(newHeader);
    const uint64_t dataOffset = ArchiveStorageHeader::GetDataOffset(newHeader);
    if (headerSize < serializedHeaderSize || dataOffset < headerSize + blocksInfoBytes.size()) {
        ThrowFormatError("cannot compute a valid layout for the repacked archive");
    }

    uint64_t totalSize = 0;
    if (!CheckedAdd(dataOffset, reader.totalUncompressedSize_, totalSize)) {
        ThrowFormatError("repacked archive size overflows a 64-bit value");
    }
    if (atEnd && !CheckedAdd(totalSize, blocksInfoBytes.size(), totalSize)) {
        ThrowFormatError("repacked archive size overflows a 64-bit value");
    }
    newHeader.size = totalSize;

    const uint64_t headerPaddingSize = headerSize - serializedHeaderSize;
    std::vector<uint8_t> headerPadding(static_cast<size_t>(headerPaddingSize), 0);
    const std::vector<uint8_t> headerBytes = SerializeHeader(newHeader, headerPadding);

    std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
    if (!out) {
        ThrowIoError("cannot create output archive '" + PathToUtf8(tempPath) + "'");
    }

    try {
        WriteBytes(out, headerBytes);

        if (!atEnd) {
            WriteBytes(out, blocksInfoBytes);
            const uint64_t paddingSize =
                dataOffset - headerSize - static_cast<uint64_t>(blocksInfoBytes.size());
            WriteZeros(out, paddingSize);
        }

        for (uint32_t index = 0; index < static_cast<uint32_t>(newBlocks.blocks.size());
             ++index) {
            const std::vector<uint8_t>& blockData = reader.ReadBlock(index);
            if (blockData.size() != static_cast<size_t>(newBlocks.blocks[index].uncompressedSize)) {
                ThrowFormatError("block " + std::to_string(index) +
                                 " decompressed to an unexpected size while repacking");
            }
            out.write(reinterpret_cast<const char*>(blockData.data()),
                      static_cast<std::streamsize>(blockData.size()));
            if (!out) {
                ThrowIoError("failed to write block data to output archive");
            }
        }

        if (atEnd) {
            WriteBytes(out, blocksInfoBytes);
        }

        out.flush();
        if (!out) {
            ThrowIoError("failed to flush output archive '" + PathToUtf8(tempPath) + "'");
        }
        out.close();
        if (!out) {
            ThrowIoError("failed to close output archive '" + PathToUtf8(tempPath) + "'");
        }
    } catch (...) {
        out.close();
        RemoveQuietly(tempPath);
        throw;
    }

    ReplaceOutput(tempPath, outputPath);
}

}  // namespace unityasset
