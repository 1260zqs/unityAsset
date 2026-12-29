#include "AssetBundle.h"

#include "ArchiveError.h"
#include "ArchiveStorageCreator.h"

#include <algorithm>
#include <string>
#include <utility>

namespace unityasset {

namespace {

std::string LowerAscii(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return value;
}

bool IsResourceNodePath(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    const size_t dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) {
        return false;
    }
    const std::string extension = LowerAscii(path.substr(dot + 1));
    return extension == "ress" || extension == "resource" || extension == "assets";
}

}  // namespace

AssetBundle::AssetBundle(std::filesystem::path path) : path_(std::move(path)) {}

AssetBundle::~AssetBundle() {
    delete archive_;
    archive_ = nullptr;
}

void AssetBundle::Load() {
    ArchiveStorageReader* reader = new ArchiveStorageReader(path_);
    try {
        reader->Initialize();

        std::vector<SerializedFile> files;
        const std::vector<ArchiveStorageHeader::Node>& nodes = reader->GetDirectoryInfo().nodes;
        for (size_t i = 0; i < nodes.size(); ++i) {
            const std::string& nodePath = nodes[i].path;
            if (IsResourceNodePath(nodePath)) {
                continue;
            }
            const Buffer nodeBytes = reader->ReadNode(static_cast<uint32_t>(i));
            SerializedFile serializedFile =
                SerializedFile::Parse(nodeBytes.Data(), nodeBytes.Size(), nodePath,
                                      static_cast<uint32_t>(i));
            files.push_back(std::move(serializedFile));
        }

        delete archive_;
        archive_ = reader;
        serializedFiles_ = std::move(files);
    } catch (...) {
        delete reader;
        throw;
    }
}

const ArchiveStorageReader& AssetBundle::GetArchive() const {
    if (archive_ == nullptr) {
        ThrowInvalidArgumentError("bundle is not loaded");
    }
    return *archive_;
}

ArchiveStorageReader& AssetBundle::GetArchive() {
    if (archive_ == nullptr) {
        ThrowInvalidArgumentError("bundle is not loaded");
    }
    return *archive_;
}

SerializedFile& AssetBundle::GetSerializedFile(uint32_t index) {
    if (index >= serializedFiles_.size()) {
        ThrowInvalidArgumentError("serialized file index " + std::to_string(index) +
                                  " is out of range (count " +
                                  std::to_string(serializedFiles_.size()) + ")");
    }
    return serializedFiles_[index];
}

const SerializedFile& AssetBundle::GetSerializedFile(uint32_t index) const {
    if (index >= serializedFiles_.size()) {
        ThrowInvalidArgumentError("serialized file index " + std::to_string(index) +
                                  " is out of range (count " +
                                  std::to_string(serializedFiles_.size()) + ")");
    }
    return serializedFiles_[index];
}

SerializedFile::ObjectData* AssetBundle::FindObject(uint32_t fileIndex, int64_t pathID) {
    if (fileIndex >= serializedFiles_.size()) {
        ThrowInvalidArgumentError("serialized file index " + std::to_string(fileIndex) +
                                  " is out of range (count " +
                                  std::to_string(serializedFiles_.size()) + ")");
    }
    SerializedFile::ObjectData* object = serializedFiles_[fileIndex].FindObject(pathID);
    if (object == nullptr) {
        ThrowInvalidArgumentError("object with pathID " + std::to_string(pathID) +
                                  " was not found in serialized file " +
                                  std::to_string(fileIndex));
    }
    return object;
}

const SerializedFile::ObjectData* AssetBundle::FindObject(uint32_t fileIndex,
                                                          int64_t pathID) const {
    if (fileIndex >= serializedFiles_.size()) {
        ThrowInvalidArgumentError("serialized file index " + std::to_string(fileIndex) +
                                  " is out of range (count " +
                                  std::to_string(serializedFiles_.size()) + ")");
    }
    const SerializedFile::ObjectData* object = serializedFiles_[fileIndex].FindObject(pathID);
    if (object == nullptr) {
        ThrowInvalidArgumentError("object with pathID " + std::to_string(pathID) +
                                  " was not found in serialized file " +
                                  std::to_string(fileIndex));
    }
    return object;
}

bool AssetBundle::HasEdits() const noexcept {
    for (const SerializedFile& file : serializedFiles_) {
        if (file.HasDirtyObjects()) {
            return true;
        }
    }
    return false;
}

void AssetBundle::WritePreserved(const std::filesystem::path& outputPath) const {
    if (archive_ == nullptr) {
        ThrowInvalidArgumentError("bundle is not loaded");
    }
    if (HasEdits()) {
        ThrowInvalidArgumentError(
            "bundle has unsaved object edits; use repack to write edited content");
    }
    ArchiveStorageCreator creator(*archive_);
    creator.WritePreserved(outputPath);
}

void AssetBundle::WriteRepacked(const std::filesystem::path& outputPath) {
    if (archive_ == nullptr) {
        ThrowInvalidArgumentError("bundle is not loaded");
    }

    // Build all replacement buffers first; NodeOverride holds raw pointers
    // into blobs, so blobs must not reallocate after the pointers are taken.
    std::vector<Buffer> blobs;
    std::vector<uint32_t> nodeIndices;
    blobs.reserve(serializedFiles_.size());
    nodeIndices.reserve(serializedFiles_.size());
    for (SerializedFile& file : serializedFiles_) {
        if (!file.HasDirtyObjects()) {
            continue;
        }
        nodeIndices.push_back(file.GetNodeIndex());
        blobs.push_back(file.Serialize());
    }

    std::vector<NodeOverride> overrides;
    overrides.reserve(blobs.size());
    for (size_t i = 0; i < blobs.size(); ++i) {
        NodeOverride overrideEntry;
        overrideEntry.nodeIndex = nodeIndices[i];
        overrideEntry.data = blobs[i].Data();
        overrideEntry.size = static_cast<uint64_t>(blobs[i].Size());
        overrides.push_back(overrideEntry);
    }

    ArchiveStorageCreator creator(*archive_);
    creator.RepackUncompressed(outputPath, overrides);
}

}  // namespace unityasset
