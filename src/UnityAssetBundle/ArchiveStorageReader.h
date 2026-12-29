#pragma once

#include "ArchiveStorageHeader.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iosfwd>
#include <vector>

namespace unityasset {

// Reader layer named after ArchiveStorageReader in
// Runtime/VirtualFileSystem/ArchiveFileSystem. It owns the parsed bundle
// metadata and provides block and node reads backed by the source file.
//
// Raw pointer ownership stays at the API boundary: the C API creates this
// object with new and deletes it explicitly. No smart pointers are used.
class ArchiveStorageReader {
public:
    explicit ArchiveStorageReader(std::filesystem::path path);

    ArchiveStorageReader(const ArchiveStorageReader&) = delete;
    ArchiveStorageReader& operator=(const ArchiveStorageReader&) = delete;

    // Opens the file, reads the header, decompresses blocks info and parses
    // the block and node tables. Throws ArchiveError on failure.
    void Initialize();

    [[nodiscard]] const ArchiveStorageHeader::Header& GetHeader() const noexcept {
        return header_;
    }
    [[nodiscard]] const ArchiveStorageHeader::BlocksInfo& GetBlocksInfo() const noexcept {
        return blocksInfo_;
    }
    [[nodiscard]] const ArchiveStorageHeader::DirectoryInfo& GetDirectoryInfo() const noexcept {
        return directoryInfo_;
    }
    [[nodiscard]] const std::filesystem::path& GetPath() const noexcept { return path_; }
    [[nodiscard]] uint64_t GetFileSize() const noexcept { return fileSize_; }
    [[nodiscard]] uint64_t GetHeaderSize() const noexcept { return headerSize_; }
    [[nodiscard]] uint64_t GetSerializedHeaderSize() const noexcept { return serializedHeaderSize_; }
    [[nodiscard]] uint64_t GetBlocksInfoOffset() const noexcept { return blocksInfoOffset_; }
    [[nodiscard]] uint64_t GetDataOffset() const noexcept { return dataOffset_; }
    [[nodiscard]] uint64_t GetTotalUncompressedSize() const noexcept {
        return totalUncompressedSize_;
    }
    [[nodiscard]] uint64_t GetTotalCompressedSize() const noexcept { return totalCompressedSize_; }
    [[nodiscard]] bool IsBlocksInfoAtTheEnd() const noexcept {
        return (header_.flags & kArchiveFlagsBlocksInfoAtTheEnd) != 0;
    }

    // Decompresses (or reads raw) one data block. The returned reference is
    // invalidated by the next ReadBlock call. Only the most recent block is
    // cached, so copy data before advancing to another block.
    const std::vector<uint8_t>& ReadBlock(uint32_t blockIndex) const;

    // Returns the complete uncompressed bytes of one directory node.
    std::vector<uint8_t> ReadNode(uint32_t nodeIndex) const;

private:
    friend class ArchiveStorageCreator;

    void OpenInput() const;
    void ReadHeader();
    void ReadBlocksAndDirectory();
    [[nodiscard]] std::vector<uint8_t> ReadFileRange(uint64_t offset, uint64_t size) const;
    void CopyFileRangeTo(std::ostream& out, uint64_t offset, uint64_t size) const;
    void CloseInputForReplace() const;
    void ReopenInputAfterReplace() const;

    std::filesystem::path path_;
    mutable std::ifstream input_;
    mutable uint64_t fileSize_ = 0;

    ArchiveStorageHeader::Header header_;
    ArchiveStorageHeader::BlocksInfo blocksInfo_;
    ArchiveStorageHeader::DirectoryInfo directoryInfo_;

    uint64_t serializedHeaderSize_ = 0;
    uint64_t headerSize_ = 0;
    std::vector<uint8_t> headerPadding_;
    uint64_t blocksInfoOffset_ = 0;
    uint64_t dataOffset_ = 0;
    uint64_t sourceDataLimit_ = 0;

    std::vector<uint8_t> decompressedBlocksInfo_;
    std::vector<uint64_t> uncompressedBlocksOffsets_;
    std::vector<uint64_t> compressedBlocksOffsets_;
    uint64_t totalUncompressedSize_ = 0;
    uint64_t totalCompressedSize_ = 0;

    mutable int64_t cachedBlockIndex_ = -1;
    mutable std::vector<uint8_t> cachedBlockData_;
};

}  // namespace unityasset
