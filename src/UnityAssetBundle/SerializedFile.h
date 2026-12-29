#pragma once

#include "ArchiveError.h"
#include "Buffer.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace unityasset {

// TypeTree node names and fields follow the editor's TypeTreeNode /
// TypeTreeShareableData layout for Unity 2022.3.74f1 (serialized file v22).
struct TypeTreeNode {
    uint16_t version = 0;
    uint8_t level = 0;
    uint8_t typeFlags = 0;
    uint32_t typeStringOffset = 0;
    uint32_t nameStringOffset = 0;
    uint32_t byteSize = 0;
    uint32_t index = 0;
    uint32_t metaFlag = 0;
    uint64_t refTypeHash = 0;

    std::string type;
    std::string name;
    std::vector<TypeTreeNode> children;

    [[nodiscard]] bool IsArray() const noexcept { return (typeFlags & 1u) != 0; }
    [[nodiscard]] bool AlignAfter() const noexcept { return (metaFlag & 0x4000u) != 0; }
};

enum class ValueKind {
    Primitive,
    String,
    Array,
    Struct,
};

// Generic decoded serialized value. For strings and primitives the original
// serialized bytes are retained so unchanged objects re-encode exactly.
struct ObjectValue {
    ValueKind kind = ValueKind::Struct;
    Buffer primitiveBytes;
    Buffer stringBytes;
    std::string text;
    bool stringDirty = false;
    // Struct fields (parallel to TypeTreeNode::children) or array elements.
    std::vector<ObjectValue> children;
};

// SerializedFile layer named after Runtime/Serialize/SerializedFile.
// Currently handles the version 22 layout emitted by Unity 2022.3.74f1.
class SerializedFile {
public:
    struct SerializedType {
        int32_t classID = 0;
        uint8_t isStrippedType = 0;
        int16_t scriptTypeIndex = -1;
        bool hasScriptID = false;
        std::array<uint8_t, 16> scriptID{};
        std::array<uint8_t, 16> oldTypeHash{};
        std::vector<TypeTreeNode> roots;
        std::string className;
    };

    struct ObjectInfo {
        int64_t pathID = 0;
        uint64_t byteStart = 0;  // relative to the serialized file data offset
        uint32_t byteSize = 0;
        uint32_t typeID = 0;
    };

    struct ObjectData {
        ObjectInfo info;
        Buffer bytes;
        ObjectValue value;
        bool decoded = false;
        bool dirty = false;
        std::string decodeError;
    };

    struct FileIdentifier {
        std::string tempEmpty;
        std::array<uint8_t, 16> guid{};
        int32_t type = 0;
        std::string path;
    };

    struct LocalScript {
        int32_t fileIndex = -1;
        int64_t localIdentifier = 0;
    };

    // Takes a non-owning view (Unity-style pointer + size); parsed data is
    // copied into owned Buffers inside the returned SerializedFile.
    static SerializedFile Parse(const uint8_t* data, size_t size, std::string nodePath,
                                uint32_t nodeIndex);

    [[nodiscard]] const std::string& GetNodePath() const noexcept { return nodePath_; }
    [[nodiscard]] uint32_t GetNodeIndex() const noexcept { return nodeIndex_; }
    [[nodiscard]] uint32_t GetVersion() const noexcept { return version_; }
    [[nodiscard]] bool IsMetadataBigEndian() const noexcept { return metadataBigEndian_; }
    [[nodiscard]] uint64_t GetMetadataSize() const noexcept { return metadataSize_; }
    [[nodiscard]] uint64_t GetFileSize() const noexcept { return fileSize_; }
    [[nodiscard]] uint64_t GetDataOffset() const noexcept { return dataOffset_; }
    [[nodiscard]] const std::string& GetUnityVersion() const noexcept { return unityVersion_; }
    [[nodiscard]] uint32_t GetTargetPlatform() const noexcept { return targetPlatform_; }
    [[nodiscard]] bool IsTypeTreeEnabled() const noexcept { return enableTypeTree_; }

    [[nodiscard]] const std::vector<SerializedType>& GetTypes() const noexcept { return types_; }
    [[nodiscard]] uint32_t GetTypeCount() const noexcept {
        return static_cast<uint32_t>(types_.size());
    }
    [[nodiscard]] const std::vector<SerializedType>& GetRefTypes() const noexcept {
        return refTypes_;
    }
    [[nodiscard]] const std::vector<LocalScript>& GetScripts() const noexcept { return scripts_; }
    [[nodiscard]] const std::vector<FileIdentifier>& GetExternals() const noexcept {
        return externals_;
    }
    // Pre-order flattening of one type's TypeTree (including reference types).
    [[nodiscard]] std::vector<const TypeTreeNode*> FlattenTypeNodes(uint32_t typeIndex) const;
    [[nodiscard]] const std::vector<ObjectData>& GetObjects() const noexcept { return objects_; }
    [[nodiscard]] uint32_t GetObjectCount() const noexcept {
        return static_cast<uint32_t>(objects_.size());
    }

    [[nodiscard]] ObjectData* FindObject(int64_t pathID);
    [[nodiscard]] const ObjectData* FindObject(int64_t pathID) const;
    [[nodiscard]] bool HasDirtyObjects() const noexcept;

    // Rebuilds the serialized file from the current object bytes and value
    // trees. Dirty objects are re-encoded; other objects keep their raw bytes.
    // Updates ObjectInfo byteStart/byteSize to the new data layout.
    Buffer Serialize();

    // Field path access, e.g. "m_Name" or "m_Container[0].first".
    [[nodiscard]] std::string GetField(ObjectData& object, const std::string& fieldPath) const;
    void SetField(ObjectData& object, const std::string& fieldPath, const std::string& value);

    [[nodiscard]] std::string DumpObject(ObjectData& object, uint32_t maxArrayItems) const;

private:
    void DecodeAllObjects();
    void DecodeObject(ObjectData& object) const;
    [[nodiscard]] Buffer EncodeObject(const ObjectData& object) const;

    std::string nodePath_;
    uint32_t nodeIndex_ = 0;

    std::array<uint8_t, 8> headerQ0_{};
    uint32_t version_ = 0;
    std::array<uint8_t, 4> headerU12_{};
    std::array<uint8_t, 8> headerFlags64_{};
    bool metadataBigEndian_ = false;

    uint64_t metadataSize_ = 0;
    uint64_t fileSize_ = 0;
    uint64_t dataOffset_ = 0;

    std::string unityVersion_;
    uint32_t targetPlatform_ = 0;
    bool enableTypeTree_ = false;

    // Raw metadata slices kept between the dynamic parts. Unity metadata is
    // [prefix][objectCount + object table][suffix]; only the object table is
    // rewritten when object data changes.
    Buffer metadataPrefix_;
    Buffer metadataSuffix_;
    Buffer metadataPadding_;

    std::vector<SerializedType> types_;
    std::vector<SerializedType> refTypes_;
    std::vector<LocalScript> scripts_;
    std::vector<FileIdentifier> externals_;
    std::string userInformation_;
    std::vector<ObjectData> objects_;
};

}  // namespace unityasset
