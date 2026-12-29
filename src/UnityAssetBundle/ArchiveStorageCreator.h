#pragma once

#include "ArchiveStorageReader.h"

#include <filesystem>

namespace unityasset {

// Writer layer named after ArchiveStorageCreator in
// Runtime/VirtualFileSystem/ArchiveFileSystem. The recovered UnityFS layout
// is reconstructed from an already parsed ArchiveStorageReader.
class ArchiveStorageCreator {
public:
    explicit ArchiveStorageCreator(const ArchiveStorageReader& reader) : reader_(reader) {}

    // Re-emits the original header fields and copies the original stored
    // blocks info and block data in their original order. For bundles whose
    // header padding is zero this is byte-identical to the input.
    void WritePreserved(const std::filesystem::path& outputPath) const;

    // Rebuilds the container with uncompressed blocks and uncompressed
    // blocks info. Node data and the uncompressed data stream are unchanged.
    void RepackUncompressed(const std::filesystem::path& outputPath) const;

private:
    void ReplaceOutput(const std::filesystem::path& tempPath,
                       const std::filesystem::path& outputPath) const;

    const ArchiveStorageReader& reader_;
};

}  // namespace unityasset
