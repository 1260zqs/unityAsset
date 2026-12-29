#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace unityasset {

// Values observed in ArchiveStorageReader::ReadHeader / CreateDecompressor
// and the writer path at 0x14101f7c0. The names mirror Unity's public
// ArchiveFlags / CompressionType naming.
enum class CompressionType : uint32_t {
    None = 0,
    Lzma = 1,
    Lz4 = 2,
    Lz4Hc = 3,
};

constexpr uint32_t kArchiveFlagsCompressionTypeMask = 0x3Fu;
constexpr uint32_t kArchiveFlagsBlocksAndDirectoryInfoCombined = 0x40u;
constexpr uint32_t kArchiveFlagsBlocksInfoAtTheEnd = 0x80u;
constexpr uint32_t kArchiveFlagsOldWebPluginCompatibility = 0x100u;
constexpr uint32_t kArchiveFlagsBlockInfoNeedPaddingAtStart = 0x200u;

constexpr uint16_t kStorageBlockIsStreamed = 0x40u;
constexpr uint64_t kInvalidOffset = std::numeric_limits<uint64_t>::max();

// Names and method roles follow ArchiveStorageHeader in the Unity Editor.
// Layout facts come from the IDA functions listed in docs/evidence.
class ArchiveStorageHeader {
public:
    struct Header {
        std::string signature;
        uint32_t version = 0;
        std::string unityVersion;
        std::string unityRevision;
        uint64_t size = 0;
        uint32_t compressedBlocksInfoSize = 0;
        uint32_t uncompressedBlocksInfoSize = 0;
        uint32_t flags = 0;
    };

    struct StorageBlock {
        uint32_t uncompressedSize = 0;
        uint32_t compressedSize = 0;
        uint16_t flags = 0;

        [[nodiscard]] CompressionType Compression() const noexcept {
            return static_cast<CompressionType>(flags & kArchiveFlagsCompressionTypeMask);
        }
        [[nodiscard]] bool IsStreamed() const noexcept {
            return (flags & kStorageBlockIsStreamed) != 0;
        }
    };

    struct BlocksInfo {
        std::array<uint8_t, 16> hash{};
        std::vector<StorageBlock> blocks;
    };

    struct Node {
        uint64_t offset = 0;
        uint64_t size = 0;
        uint32_t flags = 0;
        std::string path;
    };

    struct DirectoryInfo {
        std::vector<Node> nodes;
    };

    // ArchiveStorageHeader::kSignature ("UnityFS").
    static constexpr const char* kSignature = "UnityFS";
    // ArchiveStorageHeader::kAlignment.
    static constexpr uint64_t kAlignment = 16;

    // ArchiveStorageHeader::GetHeaderSize @ 0x1410126c0.
    [[nodiscard]] static uint64_t GetHeaderSize(const Header& header);

    // Bytes written by WriteHeader before alignment padding.
    [[nodiscard]] static uint64_t GetSerializedHeaderSize(const Header& header);

    // ArchiveStorageHeader::GetBlocksInfoOffset @ 0x141012410.
    [[nodiscard]] static uint64_t GetBlocksInfoOffset(const Header& header);

    // ArchiveStorageHeader::GetDataOffset @ 0x1410124d0.
    [[nodiscard]] static uint64_t GetDataOffset(const Header& header);

    // ArchiveStorageHeader::GetBlocksInfoSize @ 0x141012490
    // (hash + block count + 10 bytes per block).
    [[nodiscard]] static uint64_t GetBlocksInfoSize(const BlocksInfo& blocksInfo);

    // ArchiveStorageHeader::GetDirectoryInfoSize @ 0x141012680
    // (node count + 21 bytes per node plus path bytes).
    [[nodiscard]] static uint64_t GetDirectoryInfoSize(const DirectoryInfo& directoryInfo);

    // ArchiveStorageHeader::GetBlocksInfoOffset's end-of-file case requires
    // the declared archive size. Returns kInvalidOffset when it cannot be
    // computed safely.
    [[nodiscard]] static uint64_t GetBlocksInfoOffsetChecked(const Header& header);

    static void WriteHeader(std::vector<uint8_t>& out, const Header& header);
    static void WriteBlocksInfo(std::vector<uint8_t>& out, const BlocksInfo& blocksInfo);
    static void WriteDirectoryInfo(std::vector<uint8_t>& out, const DirectoryInfo& directoryInfo);
};

[[nodiscard]] const char* CompressionTypeName(CompressionType type);
[[nodiscard]] const char* CompressionTypeName(uint32_t rawType);

}  // namespace unityasset
