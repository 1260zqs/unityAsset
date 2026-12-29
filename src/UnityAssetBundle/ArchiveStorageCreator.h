#pragma once

#include "ArchiveStorageReader.h"

#include <cstdint>
#include <filesystem>
#include <vector>

namespace unityasset {

// Replacement payload for one directory node, passed as Unity-style raw
// pointer + length. The data must stay alive for the duration of the repack.
struct NodeOverride {
    uint32_t nodeIndex = 0;
    const uint8_t* data = nullptr;
    uint64_t size = 0;
};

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

    // Rebuilds the container while replacing selected node payloads. Nodes
    // are packed in directory order; node offsets/sizes and the block table
    // are recomputed. Replacement buffers must outlive this call.
    void RepackUncompressed(const std::filesystem::path& outputPath,
                            const std::vector<NodeOverride>& overrides) const;

private:
    void ReplaceOutput(const std::filesystem::path& tempPath,
                       const std::filesystem::path& outputPath) const;

    const ArchiveStorageReader& reader_;
};

}  // namespace unityasset
