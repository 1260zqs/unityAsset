#pragma once

#include "ArchiveStorageReader.h"
#include "SerializedFile.h"

#include <cstdint>
#include <filesystem>
#include <vector>

namespace unityasset {

// Top-level loaded bundle class. Naming is fixed by the project owner:
// the loaded AssetBundle wrapper is `AssetBundle`; serialized Unity object
// classes are identified by strings from their TypeTrees.
//
// Ownership is explicit and raw-pointer based: archive_ is created with new
// by Load() and deleted by the destructor (or before replacing it in Load).
class AssetBundle {
public:
    explicit AssetBundle(std::filesystem::path path);
    ~AssetBundle();

    AssetBundle(const AssetBundle&) = delete;
    AssetBundle& operator=(const AssetBundle&) = delete;

    // Opens the UnityFS archive and parses every SerializedFile node.
    // Resource nodes (.resS, .resource, .assets) are left in the archive and
    // are not parsed as serialized files.
    void Load();

    [[nodiscard]] bool IsLoaded() const noexcept { return archive_ != nullptr; }
    [[nodiscard]] const ArchiveStorageReader& GetArchive() const;
    [[nodiscard]] ArchiveStorageReader& GetArchive();

    [[nodiscard]] uint32_t GetSerializedFileCount() const noexcept {
        return static_cast<uint32_t>(serializedFiles_.size());
    }
    [[nodiscard]] SerializedFile& GetSerializedFile(uint32_t index);
    [[nodiscard]] const SerializedFile& GetSerializedFile(uint32_t index) const;

    [[nodiscard]] SerializedFile::ObjectData* FindObject(uint32_t fileIndex, int64_t pathID);
    [[nodiscard]] const SerializedFile::ObjectData* FindObject(uint32_t fileIndex,
                                                              int64_t pathID) const;

    [[nodiscard]] bool HasEdits() const noexcept;

    // Byte-preserving rewrite of the original archive. Fails when objects have
    // pending edits; use WriteRepacked to apply edits.
    void WritePreserved(const std::filesystem::path& outputPath) const;

    // Writes the bundle back with an uncompressed container. If objects were
    // edited, affected SerializedFile nodes are rebuilt and replaced first.
    void WriteRepacked(const std::filesystem::path& outputPath);

private:
    std::filesystem::path path_;
    ArchiveStorageReader* archive_ = nullptr;
    std::vector<SerializedFile> serializedFiles_;
};

}  // namespace unityasset
