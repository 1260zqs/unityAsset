#include "ArchiveStorageHeader.h"

#include "Binary.h"

#include <limits>

namespace unityasset {

namespace {

uint64_t Align16(uint64_t value) {
    return (value + 15) & ~uint64_t{15};
}

}  // namespace

uint64_t ArchiveStorageHeader::GetSerializedHeaderSize(const Header& header) {
    const uint64_t stringBytes =
        static_cast<uint64_t>(header.unityVersion.size()) +
        static_cast<uint64_t>(header.unityRevision.size());
    if ((header.flags & kArchiveFlagsOldWebPluginCompatibility) != 0) {
        return stringBytes + 36;
    }
    return static_cast<uint64_t>(header.signature.size()) + stringBytes + 27;
}

uint64_t ArchiveStorageHeader::GetHeaderSize(const Header& header) {
    const uint64_t rawSize = GetSerializedHeaderSize(header);
    return header.version >= 7 ? Align16(rawSize) : rawSize;
}

uint64_t ArchiveStorageHeader::GetBlocksInfoOffsetChecked(const Header& header) {
    if ((header.flags & kArchiveFlagsBlocksInfoAtTheEnd) != 0) {
        if (header.size == 0 || header.size < header.compressedBlocksInfoSize) {
            return kInvalidOffset;
        }
        return header.size - header.compressedBlocksInfoSize;
    }
    if (header.signature == "UnityWeb" || header.signature == "UnityRaw") {
        return 9;
    }
    return GetHeaderSize(header);
}

uint64_t ArchiveStorageHeader::GetBlocksInfoOffset(const Header& header) {
    if ((header.flags & kArchiveFlagsBlocksInfoAtTheEnd) != 0) {
        return header.size ? header.size - header.compressedBlocksInfoSize : kInvalidOffset;
    }
    if (header.signature == "UnityWeb" || header.signature == "UnityRaw") {
        return 9;
    }
    return GetHeaderSize(header);
}

uint64_t ArchiveStorageHeader::GetDataOffset(const Header& header) {
    if (header.signature == "UnityArchive") {
        return header.compressedBlocksInfoSize;
    }

    uint64_t headerSize = 0;
    if (header.signature == "UnityFS") {
        headerSize = GetHeaderSize(header);
    }

    if ((header.flags & kArchiveFlagsBlocksInfoAtTheEnd) == 0) {
        const uint64_t blocksInfoSize = header.compressedBlocksInfoSize;
        if ((header.flags & kArchiveFlagsBlockInfoNeedPaddingAtStart) != 0) {
            return headerSize + Align16(blocksInfoSize);
        }
        return headerSize + blocksInfoSize;
    }
    return headerSize;
}

uint64_t ArchiveStorageHeader::GetBlocksInfoSize(const BlocksInfo& blocksInfo) {
    const uint64_t blockCount = static_cast<uint64_t>(blocksInfo.blocks.size());
    if (blockCount > (std::numeric_limits<uint64_t>::max() - 20) / 10) {
        return std::numeric_limits<uint64_t>::max();
    }
    return 20 + 10 * blockCount;
}

uint64_t ArchiveStorageHeader::GetDirectoryInfoSize(const DirectoryInfo& directoryInfo) {
    uint64_t size = 4;
    for (const Node& node : directoryInfo.nodes) {
        const uint64_t nodeSize = 21 + static_cast<uint64_t>(node.path.size());
        if (nodeSize > std::numeric_limits<uint64_t>::max() - size) {
            return std::numeric_limits<uint64_t>::max();
        }
        size += nodeSize;
    }
    return size;
}

void ArchiveStorageHeader::WriteHeader(std::vector<uint8_t>& out, const Header& header) {
    AppendCString(out, header.signature);
    AppendU32BE(out, header.version);
    AppendCString(out, header.unityVersion);
    AppendCString(out, header.unityRevision);
    AppendU64BE(out, header.size);
    AppendU32BE(out, header.compressedBlocksInfoSize);
    AppendU32BE(out, header.uncompressedBlocksInfoSize);
    AppendU32BE(out, header.flags);
}

void ArchiveStorageHeader::WriteBlocksInfo(std::vector<uint8_t>& out,
                                           const BlocksInfo& blocksInfo) {
    out.insert(out.end(), blocksInfo.hash.begin(), blocksInfo.hash.end());
    if (blocksInfo.blocks.size() > std::numeric_limits<uint32_t>::max()) {
        ThrowFormatError("block count does not fit in a 32-bit field");
    }
    AppendU32BE(out, static_cast<uint32_t>(blocksInfo.blocks.size()));
    for (const StorageBlock& block : blocksInfo.blocks) {
        AppendU32BE(out, block.uncompressedSize);
        AppendU32BE(out, block.compressedSize);
        AppendU16BE(out, block.flags);
    }
}

void ArchiveStorageHeader::WriteDirectoryInfo(std::vector<uint8_t>& out,
                                              const DirectoryInfo& directoryInfo) {
    if (directoryInfo.nodes.size() > std::numeric_limits<uint32_t>::max()) {
        ThrowFormatError("node count does not fit in a 32-bit field");
    }
    AppendU32BE(out, static_cast<uint32_t>(directoryInfo.nodes.size()));
    for (const Node& node : directoryInfo.nodes) {
        AppendU64BE(out, node.offset);
        AppendU64BE(out, node.size);
        AppendU32BE(out, node.flags);
        AppendCString(out, node.path);
    }
}

const char* CompressionTypeName(CompressionType type) {
    switch (type) {
        case CompressionType::None:
            return "none";
        case CompressionType::Lzma:
            return "LZMA";
        case CompressionType::Lz4:
            return "LZ4";
        case CompressionType::Lz4Hc:
            return "LZ4HC";
        default:
            return "unknown";
    }
}

const char* CompressionTypeName(uint32_t rawType) {
    if (rawType > 3) {
        return "unknown";
    }
    return CompressionTypeName(static_cast<CompressionType>(rawType));
}

}  // namespace unityasset
