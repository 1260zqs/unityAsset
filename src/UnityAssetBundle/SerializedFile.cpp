#include "SerializedFile.h"

#include "VersionData.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace unityasset {

namespace {

constexpr uint32_t kSupportedSerializedFileVersion = 22;
constexpr uint32_t kMaxTypeCount = 1'000'000;
constexpr uint32_t kMaxObjectCount = 1'000'000;
constexpr uint32_t kMaxArrayElements = 4'000'000;
constexpr uint32_t kMaxTypeTreeNodes = 1'000'000;
constexpr size_t kMaxSerializedString = 1'048'576;
constexpr uint32_t kAlignBytesFlag = 0x4000u;

uint16_t ReadU16(const uint8_t* data, bool bigEndian) {
    if (bigEndian) {
        return static_cast<uint16_t>((static_cast<uint16_t>(data[0]) << 8) |
                                     static_cast<uint16_t>(data[1]));
    }
    return static_cast<uint16_t>(static_cast<uint16_t>(data[0]) |
                                 (static_cast<uint16_t>(data[1]) << 8));
}

uint32_t ReadU32(const uint8_t* data, bool bigEndian) {
    if (bigEndian) {
        return (static_cast<uint32_t>(data[0]) << 24) |
               (static_cast<uint32_t>(data[1]) << 16) |
               (static_cast<uint32_t>(data[2]) << 8) |
               static_cast<uint32_t>(data[3]);
    }
    return static_cast<uint32_t>(data[0]) |
           (static_cast<uint32_t>(data[1]) << 8) |
           (static_cast<uint32_t>(data[2]) << 16) |
           (static_cast<uint32_t>(data[3]) << 24);
}

uint64_t ReadU64(const uint8_t* data, bool bigEndian) {
    if (bigEndian) {
        return (static_cast<uint64_t>(ReadU32(data, true)) << 32) |
               static_cast<uint64_t>(ReadU32(data + 4, true));
    }
    return static_cast<uint64_t>(ReadU32(data, false)) |
           (static_cast<uint64_t>(ReadU32(data + 4, false)) << 32);
}

void AppendU16(std::vector<uint8_t>& out, uint16_t value, bool bigEndian) {
    if (bigEndian) {
        out.push_back(static_cast<uint8_t>(value >> 8));
        out.push_back(static_cast<uint8_t>(value));
    } else {
        out.push_back(static_cast<uint8_t>(value));
        out.push_back(static_cast<uint8_t>(value >> 8));
    }
}

void AppendU32(std::vector<uint8_t>& out, uint32_t value, bool bigEndian) {
    if (bigEndian) {
        out.push_back(static_cast<uint8_t>(value >> 24));
        out.push_back(static_cast<uint8_t>(value >> 16));
        out.push_back(static_cast<uint8_t>(value >> 8));
        out.push_back(static_cast<uint8_t>(value));
    } else {
        out.push_back(static_cast<uint8_t>(value));
        out.push_back(static_cast<uint8_t>(value >> 8));
        out.push_back(static_cast<uint8_t>(value >> 16));
        out.push_back(static_cast<uint8_t>(value >> 24));
    }
}

void AppendU64(std::vector<uint8_t>& out, uint64_t value, bool bigEndian) {
    if (bigEndian) {
        AppendU32(out, static_cast<uint32_t>(value >> 32), true);
        AppendU32(out, static_cast<uint32_t>(value), true);
    } else {
        AppendU32(out, static_cast<uint32_t>(value), false);
        AppendU32(out, static_cast<uint32_t>(value >> 32), false);
    }
}

void AppendU32BE(std::vector<uint8_t>& out, uint32_t value) {
    AppendU32(out, value, true);
}

void AppendU64BE(std::vector<uint8_t>& out, uint64_t value) {
    AppendU64(out, value, true);
}

class MetadataReader {
public:
    MetadataReader(const uint8_t* data, size_t size, bool bigEndian)
        : data_(data), size_(size), bigEndian_(bigEndian) {}

    [[nodiscard]] size_t Position() const noexcept { return position_; }
    [[nodiscard]] size_t Remaining() const noexcept { return size_ - position_; }
    [[nodiscard]] const uint8_t* Current() const {
        Require(0);
        return data_ + position_;
    }

    void Skip(size_t count) {
        Require(count);
        position_ += count;
    }

    uint8_t U8() {
        Require(1);
        return data_[position_++];
    }

    uint16_t U16() {
        Require(2);
        const uint16_t value = ReadU16(data_ + position_, bigEndian_);
        position_ += 2;
        return value;
    }

    int16_t I16() { return static_cast<int16_t>(U16()); }
    uint32_t U32() {
        Require(4);
        const uint32_t value = ReadU32(data_ + position_, bigEndian_);
        position_ += 4;
        return value;
    }
    int32_t I32() { return static_cast<int32_t>(U32()); }
    uint64_t U64() {
        Require(8);
        const uint64_t value = ReadU64(data_ + position_, bigEndian_);
        position_ += 8;
        return value;
    }
    int64_t I64() { return static_cast<int64_t>(U64()); }

    void Align(size_t alignment) {
        const size_t aligned = (position_ + alignment - 1) & ~(alignment - 1);
        if (aligned > size_) {
            ThrowFormatError("unexpected end of serialized file metadata while aligning");
        }
        position_ = aligned;
    }

    void ReadBytes(uint8_t* destination, size_t count) {
        Require(count);
        if (count != 0) {
            std::memcpy(destination, data_ + position_, count);
            position_ += count;
        }
    }

    std::vector<uint8_t> ReadBytes(size_t count) {
        Require(count);
        std::vector<uint8_t> result(data_ + position_, data_ + position_ + count);
        position_ += count;
        return result;
    }

    std::string CString(size_t maxLength) {
        const auto* begin = data_ + position_;
        const size_t available = size_ - position_;
        const void* found = std::memchr(begin, 0, available);
        if (found == nullptr) {
            ThrowFormatError("unterminated string in serialized file metadata");
        }
        const auto* end = static_cast<const uint8_t*>(found);
        const size_t length = static_cast<size_t>(end - begin);
        if (length > maxLength) {
            ThrowFormatError("string in serialized file metadata exceeds the allowed length");
        }
        std::string result(reinterpret_cast<const char*>(begin), length);
        position_ += length + 1;
        return result;
    }

private:
    void Require(size_t count) const {
        if (count > size_ - position_) {
            ThrowFormatError("unexpected end of serialized file metadata");
        }
    }

    const uint8_t* data_;
    size_t size_;
    bool bigEndian_;
    size_t position_ = 0;
};

std::string ResolveTreeString(uint32_t offset, const uint8_t* localBuffer, size_t localSize) {
    const uint8_t* buffer = localBuffer;
    size_t size = localSize;
    size_t position = offset;
    if ((offset & 0x80000000u) != 0) {
        size_t commonSize = 0;
        buffer = GetCommonStringBuffer(commonSize);
        size = commonSize;
        position = static_cast<size_t>(offset & 0x7FFFFFFFu);
    }
    if (position >= size) {
        ThrowFormatError("TypeTree string offset " + std::to_string(position) +
                         " is outside the string buffer");
    }
    const void* found = std::memchr(buffer + position, 0, size - position);
    if (found == nullptr) {
        ThrowFormatError("unterminated string in TypeTree string buffer");
    }
    const auto* end = static_cast<const uint8_t*>(found);
    return std::string(reinterpret_cast<const char*>(buffer + position),
                       static_cast<size_t>(end - (buffer + position)));
}

void ParseTypeTree(MetadataReader& reader, uint32_t version, std::vector<TypeTreeNode>& roots) {
    (void)version;
    roots.clear();

    const int32_t nodeCount = reader.I32();
    if (nodeCount < 0 || static_cast<uint32_t>(nodeCount) > kMaxTypeTreeNodes) {
        ThrowFormatError("invalid TypeTree node count " + std::to_string(nodeCount));
    }
    if (nodeCount == 0) {
        return;
    }

    const int32_t stringBufferSize = reader.I32();
    if (stringBufferSize < 0 ||
        static_cast<uint64_t>(stringBufferSize) > reader.Remaining()) {
        ThrowFormatError("invalid TypeTree string buffer size " + std::to_string(stringBufferSize));
    }

    std::vector<TypeTreeNode> flat(static_cast<size_t>(nodeCount));
    for (TypeTreeNode& node : flat) {
        node.version = reader.U16();
        node.level = reader.U8();
        node.typeFlags = reader.U8();
        node.typeStringOffset = reader.U32();
        node.nameStringOffset = reader.U32();
        node.byteSize = reader.U32();
        node.index = reader.U32();
        node.metaFlag = reader.U32();
        node.refTypeHash = reader.U64();
    }

    const size_t localSize = static_cast<size_t>(stringBufferSize);
    const uint8_t* localBuffer = reader.Current();
    reader.Skip(localSize);

    for (TypeTreeNode& node : flat) {
        node.type = ResolveTreeString(node.typeStringOffset, localBuffer, localSize);
        node.name = ResolveTreeString(node.nameStringOffset, localBuffer, localSize);
    }

    std::vector<std::vector<size_t>> childIndices(flat.size());
    std::vector<size_t> rootIndices;
    std::vector<size_t> stack;
    stack.reserve(64);

    for (size_t i = 0; i < flat.size(); ++i) {
        const uint8_t level = flat[i].level;
        if (level == 0) {
            stack.clear();
            rootIndices.push_back(i);
            stack.push_back(i);
            continue;
        }
        while (!stack.empty() && flat[stack.back()].level >= level) {
            stack.pop_back();
        }
        if (stack.empty()) {
            ThrowFormatError("invalid TypeTree node level at node " + std::to_string(i));
        }
        childIndices[stack.back()].push_back(i);
        stack.push_back(i);
    }

    std::function<TypeTreeNode(size_t)> build = [&](size_t index) -> TypeTreeNode {
        TypeTreeNode node = std::move(flat[index]);
        node.children.clear();
        for (const size_t child : childIndices[index]) {
            node.children.push_back(build(child));
        }
        return node;
    };

    for (const size_t rootIndex : rootIndices) {
        roots.push_back(build(rootIndex));
    }
}

const char* ClassNameFromID(int32_t classID, std::string& storage) {
    switch (classID) {
        case 1:
            return "GameObject";
        case 4:
            return "Transform";
        case 20:
            return "Camera";
        case 21:
            return "Material";
        case 28:
            return "Texture2D";
        case 43:
            return "Mesh";
        case 48:
            return "Shader";
        case 49:
            return "TextAsset";
        case 83:
            return "AudioClip";
        case 114:
            return "MonoBehaviour";
        case 142:
            return "AssetBundle";
        case 213:
            return "Sprite";
        case 290:
            return "AssetBundleManifest";
        default:
            storage = "Class" + std::to_string(classID);
            return storage.c_str();
    }
}

void ParseSerializedType(MetadataReader& reader, uint32_t version, bool enableTypeTree,
                         SerializedFile::SerializedType& type) {
    type.classID = reader.I32();
    if (version >= 16) {
        type.isStrippedType = reader.U8();
    }
    if (version >= 17) {
        type.scriptTypeIndex = reader.I16();
    }

    const bool hasScript = (type.classID == -1 || type.classID == 114 ||
                            (version >= 17 && type.scriptTypeIndex >= 0));
    if (hasScript) {
        type.hasScriptID = true;
        reader.ReadBytes(type.scriptID.data(), type.scriptID.size());
    }
    reader.ReadBytes(type.oldTypeHash.data(), type.oldTypeHash.size());

    type.roots.clear();
    if (enableTypeTree) {
        ParseTypeTree(reader, version, type.roots);
        if (version >= 21) {
            const int32_t referenceHashCount = reader.I32();
            if (referenceHashCount < 0 ||
                static_cast<uint64_t>(referenceHashCount) > reader.Remaining() / 4) {
                ThrowFormatError("invalid TypeTree reference hash count " +
                                 std::to_string(referenceHashCount));
            }
            reader.Skip(static_cast<size_t>(referenceHashCount) * 4);
        }
    }

    std::string fallback;
    if (!type.roots.empty()) {
        type.className = type.roots.front().type;
    } else {
        type.className = ClassNameFromID(type.classID, fallback);
    }
}

enum class PrimitiveKind {
    Bool,
    Signed,
    Unsigned,
    Float,
    Double,
};

struct PrimitiveInfo {
    PrimitiveKind kind;
    uint8_t size;
};

bool GetPrimitiveInfo(const std::string& typeName, PrimitiveInfo& out) {
    if (typeName == "bool") {
        out = {PrimitiveKind::Bool, 1};
        return true;
    }
    if (typeName == "SInt8") {
        out = {PrimitiveKind::Signed, 1};
        return true;
    }
    if (typeName == "SInt16" || typeName == "short") {
        out = {PrimitiveKind::Signed, 2};
        return true;
    }
    if (typeName == "SInt32" || typeName == "int" || typeName == "Type*") {
        out = {PrimitiveKind::Signed, 4};
        return true;
    }
    if (typeName == "SInt64" || typeName == "long long") {
        out = {PrimitiveKind::Signed, 8};
        return true;
    }
    if (typeName == "UInt8" || typeName == "char") {
        out = {PrimitiveKind::Unsigned, 1};
        return true;
    }
    if (typeName == "UInt16" || typeName == "unsigned short") {
        out = {PrimitiveKind::Unsigned, 2};
        return true;
    }
    if (typeName == "UInt32" || typeName == "unsigned int") {
        out = {PrimitiveKind::Unsigned, 4};
        return true;
    }
    if (typeName == "UInt64" || typeName == "unsigned long long" || typeName == "FileSize") {
        out = {PrimitiveKind::Unsigned, 8};
        return true;
    }
    if (typeName == "float") {
        out = {PrimitiveKind::Float, 4};
        return true;
    }
    if (typeName == "double") {
        out = {PrimitiveKind::Double, 8};
        return true;
    }
    return false;
}

const TypeTreeNode* FindArrayChild(const TypeTreeNode& node) {
    for (const TypeTreeNode& child : node.children) {
        if (child.type == "Array" && child.IsArray()) {
            return &child;
        }
    }
    return nullptr;
}

const TypeTreeNode& ArrayElementNode(const TypeTreeNode& arrayNode) {
    if (arrayNode.children.size() < 2) {
        ThrowFormatError("array TypeTree node '" + arrayNode.name + "' has no element node");
    }
    return arrayNode.children[1];
}

const TypeTreeNode& GetArrayElementNode(const TypeTreeNode& node) {
    if (node.type == "string") {
        ThrowInvalidArgumentError("field '" + node.name + "' is a string, not an array");
    }
    if (node.IsArray()) {
        return ArrayElementNode(node);
    }
    const TypeTreeNode* arrayChild = FindArrayChild(node);
    if (arrayChild == nullptr) {
        ThrowInvalidArgumentError("field '" + node.name + "' is not an array");
    }
    return ArrayElementNode(*arrayChild);
}

class ValueReader {
public:
    ValueReader(const uint8_t* data, size_t size, bool bigEndian)
        : data_(data), size_(size), bigEndian_(bigEndian) {}

    [[nodiscard]] bool BigEndian() const noexcept { return bigEndian_; }
    [[nodiscard]] size_t Remaining() const noexcept { return size_ - position_; }
    [[nodiscard]] size_t Position() const noexcept { return position_; }
    [[nodiscard]] const uint8_t* Current() const { return data_ + position_; }

    void Require(size_t count) const {
        if (count > size_ - position_) {
            ThrowFormatError("unexpected end of serialized object data at offset " +
                             std::to_string(position_));
        }
    }

    std::vector<uint8_t> ReadBytes(size_t count) {
        Require(count);
        std::vector<uint8_t> result(data_ + position_, data_ + position_ + count);
        position_ += count;
        return result;
    }

    int32_t I32() {
        Require(4);
        const uint32_t value = ReadU32(data_ + position_, bigEndian_);
        position_ += 4;
        return static_cast<int32_t>(value);
    }

    void Align4() {
        const size_t aligned = (position_ + 3) & ~size_t{3};
        if (aligned > size_) {
            ThrowFormatError("serialized object data ends inside alignment padding");
        }
        position_ = aligned;
    }

private:
    const uint8_t* data_;
    size_t size_;
    bool bigEndian_;
    size_t position_ = 0;
};

class ValueWriter {
public:
    explicit ValueWriter(bool bigEndian) : bigEndian_(bigEndian) {}

    [[nodiscard]] bool BigEndian() const noexcept { return bigEndian_; }

    void U32(uint32_t value) { AppendU32(bytes, value, bigEndian_); }
    void Bytes(const std::vector<uint8_t>& data) {
        bytes.insert(bytes.end(), data.begin(), data.end());
    }
    void Align4() {
        while ((bytes.size() & 3u) != 0) {
            bytes.push_back(0);
        }
    }

    std::vector<uint8_t> bytes;

private:
    bool bigEndian_;
};

void ReadValue(const TypeTreeNode& node, ValueReader& reader, ObjectValue& value);

void ReadArrayElements(const TypeTreeNode& elementNode, int32_t count, ValueReader& reader,
                       ObjectValue& value) {
    if (count < 0 || static_cast<uint32_t>(count) > kMaxArrayElements) {
        ThrowFormatError("invalid array element count " + std::to_string(count) +
                         " for field '" + elementNode.name + "'");
    }
    value.kind = ValueKind::Array;
    value.children.clear();
    value.children.reserve(static_cast<size_t>(count));
    for (int32_t i = 0; i < count; ++i) {
        ObjectValue element;
        ReadValue(elementNode, reader, element);
        value.children.push_back(std::move(element));
    }
}

void ReadValue(const TypeTreeNode& node, ValueReader& reader, ObjectValue& value) {
    value = ObjectValue{};

    PrimitiveInfo primitive{};
    if (GetPrimitiveInfo(node.type, primitive)) {
        value.kind = ValueKind::Primitive;
        value.primitiveBytes = reader.ReadBytes(primitive.size);
    } else if (node.type == "string") {
        const TypeTreeNode* arrayChild = FindArrayChild(node);
        if (arrayChild == nullptr) {
            ThrowFormatError("string node '" + node.name + "' has no Array child");
        }
        const int32_t length = reader.I32();
        if (length < 0 || static_cast<size_t>(length) > reader.Remaining()) {
            ThrowFormatError("invalid string length " + std::to_string(length) +
                             " for field '" + node.name + "'");
        }
        value.kind = ValueKind::String;
        value.stringBytes = reader.ReadBytes(static_cast<size_t>(length));
        value.text.clear();
        if (!value.stringBytes.empty()) {
            const auto nul =
                std::find(value.stringBytes.begin(), value.stringBytes.end(), uint8_t{0});
            const size_t textLength =
                nul != value.stringBytes.end()
                    ? static_cast<size_t>(nul - value.stringBytes.begin())
                    : value.stringBytes.size();
            value.text.assign(reinterpret_cast<const char*>(value.stringBytes.data()), textLength);
        }
        value.stringDirty = false;
        if (arrayChild->AlignAfter()) {
            reader.Align4();
        }
    } else if (node.IsArray()) {
        const int32_t count = reader.I32();
        ReadArrayElements(ArrayElementNode(node), count, reader, value);
        if (node.AlignAfter()) {
            reader.Align4();
        }
    } else if (const TypeTreeNode* arrayChild = FindArrayChild(node)) {
        const int32_t count = reader.I32();
        ReadArrayElements(ArrayElementNode(*arrayChild), count, reader, value);
        if (arrayChild->AlignAfter()) {
            reader.Align4();
        }
    } else if (!node.children.empty()) {
        value.kind = ValueKind::Struct;
        value.children.reserve(node.children.size());
        for (const TypeTreeNode& child : node.children) {
            ObjectValue field;
            ReadValue(child, reader, field);
            value.children.push_back(std::move(field));
        }
    } else {
        ThrowUnsupportedError("unsupported TypeTree leaf type '" + node.type + "' for field '" +
                              node.name + "'");
    }

    if (node.AlignAfter()) {
        reader.Align4();
    }
}

void WriteValue(const TypeTreeNode& node, const ObjectValue& value, ValueWriter& writer);

void WriteArrayElements(const TypeTreeNode& elementNode, const ObjectValue& value,
                        ValueWriter& writer) {
    if (value.kind != ValueKind::Array) {
        ThrowFormatError("value for array field '" + elementNode.name + "' is not an array");
    }
    if (value.children.size() > static_cast<size_t>(std::numeric_limits<int32_t>::max())) {
        ThrowFormatError("array field '" + elementNode.name + "' is too large to serialize");
    }
    writer.U32(static_cast<uint32_t>(value.children.size()));
    for (const ObjectValue& element : value.children) {
        WriteValue(elementNode, element, writer);
    }
}

void WriteValue(const TypeTreeNode& node, const ObjectValue& value, ValueWriter& writer) {
    PrimitiveInfo primitive{};
    if (GetPrimitiveInfo(node.type, primitive)) {
        if (value.kind != ValueKind::Primitive ||
            value.primitiveBytes.size() != static_cast<size_t>(primitive.size)) {
            ThrowFormatError("primitive value for field '" + node.name + "' has the wrong size");
        }
        writer.Bytes(value.primitiveBytes);
    } else if (node.type == "string") {
        if (value.kind != ValueKind::String) {
            ThrowFormatError("value for string field '" + node.name + "' is not a string");
        }
        const TypeTreeNode* arrayChild = FindArrayChild(node);
        if (arrayChild == nullptr) {
            ThrowFormatError("string node '" + node.name + "' has no Array child");
        }
        const std::vector<uint8_t>* raw = &value.stringBytes;
        std::vector<uint8_t> generated;
        if (value.stringDirty) {
            generated.assign(value.text.begin(), value.text.end());
            generated.push_back(0);
            raw = &generated;
        }
        if (raw->size() > static_cast<size_t>(std::numeric_limits<int32_t>::max())) {
            ThrowFormatError("string field '" + node.name + "' is too large to serialize");
        }
        writer.U32(static_cast<uint32_t>(raw->size()));
        writer.Bytes(*raw);
        if (arrayChild->AlignAfter()) {
            writer.Align4();
        }
    } else if (node.IsArray()) {
        WriteArrayElements(ArrayElementNode(node), value, writer);
        if (node.AlignAfter()) {
            writer.Align4();
        }
    } else if (const TypeTreeNode* arrayChild = FindArrayChild(node)) {
        WriteArrayElements(ArrayElementNode(*arrayChild), value, writer);
        if (arrayChild->AlignAfter()) {
            writer.Align4();
        }
    } else if (!node.children.empty()) {
        if (value.kind != ValueKind::Struct || value.children.size() != node.children.size()) {
            ThrowFormatError("struct value for field '" + node.name + "' does not match its TypeTree");
        }
        for (size_t i = 0; i < node.children.size(); ++i) {
            WriteValue(node.children[i], value.children[i], writer);
        }
    } else {
        ThrowUnsupportedError("unsupported TypeTree leaf type '" + node.type + "' for field '" +
                              node.name + "'");
    }

    if (node.AlignAfter()) {
        writer.Align4();
    }
}

uint64_t ReadRawUnsigned(const std::vector<uint8_t>& bytes, bool bigEndian, uint8_t size) {
    uint64_t value = 0;
    for (uint8_t i = 0; i < size; ++i) {
        const uint8_t byte = bigEndian ? bytes[i] : bytes[size - 1 - i];
        value = (value << 8) | static_cast<uint64_t>(byte);
    }
    return value;
}

int64_t SignExtend(uint64_t value, uint8_t size) {
    if (size >= 8) {
        return static_cast<int64_t>(value);
    }
    const uint64_t signBit = uint64_t{1} << (size * 8 - 1);
    if ((value & signBit) != 0) {
        value |= ~((uint64_t{1} << (size * 8)) - 1);
    }
    return static_cast<int64_t>(value);
}

std::string FormatFloat(float value) {
    char buffer[64] = {};
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (result.ec == std::errc()) {
        return std::string(buffer, result.ptr);
    }
    return "0";
}

std::string FormatDouble(double value) {
    char buffer[64] = {};
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (result.ec == std::errc()) {
        return std::string(buffer, result.ptr);
    }
    return "0";
}

std::string FormatPrimitive(const TypeTreeNode& node, const std::vector<uint8_t>& bytes,
                            bool bigEndian) {
    PrimitiveInfo info{};
    if (!GetPrimitiveInfo(node.type, info) || bytes.size() != static_cast<size_t>(info.size)) {
        ThrowFormatError("invalid primitive value for field '" + node.name + "'");
    }
    const uint64_t raw = ReadRawUnsigned(bytes, bigEndian, info.size);
    switch (info.kind) {
        case PrimitiveKind::Bool:
            return raw != 0 ? "true" : "false";
        case PrimitiveKind::Signed:
            return std::to_string(SignExtend(raw, info.size));
        case PrimitiveKind::Unsigned:
            return std::to_string(raw);
        case PrimitiveKind::Float: {
            const uint32_t bits = static_cast<uint32_t>(raw);
            float value = 0.0f;
            std::memcpy(&value, &bits, sizeof(value));
            return FormatFloat(value);
        }
        case PrimitiveKind::Double: {
            double value = 0.0;
            std::memcpy(&value, &raw, sizeof(value));
            return FormatDouble(value);
        }
    }
    return std::string();
}

std::vector<uint8_t> EncodeUnsigned(uint64_t value, uint8_t size, bool bigEndian) {
    std::vector<uint8_t> bytes(size);
    for (uint8_t i = 0; i < size; ++i) {
        const uint8_t shift = static_cast<uint8_t>((bigEndian ? (size - 1 - i) : i) * 8);
        bytes[i] = static_cast<uint8_t>(value >> shift);
    }
    return bytes;
}

std::vector<uint8_t> ParsePrimitive(const TypeTreeNode& node, const std::string& text,
                                    bool bigEndian) {
    PrimitiveInfo info{};
    if (!GetPrimitiveInfo(node.type, info)) {
        ThrowInvalidArgumentError("field '" + node.name + "' is not a primitive");
    }

    if (info.kind == PrimitiveKind::Bool) {
        std::string lowered = text;
        for (char& c : lowered) {
            if (c >= 'A' && c <= 'Z') {
                c = static_cast<char>(c - 'A' + 'a');
            }
        }
        if (lowered == "true" || lowered == "1") {
            return std::vector<uint8_t>{1};
        }
        if (lowered == "false" || lowered == "0") {
            return std::vector<uint8_t>{0};
        }
        ThrowInvalidArgumentError("cannot parse '" + text + "' as bool for field '" + node.name + "'");
    }

    if (info.kind == PrimitiveKind::Signed) {
        int64_t value = 0;
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        if (result.ec != std::errc() || result.ptr != text.data() + text.size()) {
            ThrowInvalidArgumentError("cannot parse '" + text + "' as signed integer for field '" +
                                      node.name + "'");
        }
        if (info.size < 8) {
            const int64_t minimum = -(int64_t{1} << (info.size * 8 - 1));
            const int64_t maximum = (int64_t{1} << (info.size * 8 - 1)) - 1;
            if (value < minimum || value > maximum) {
                ThrowInvalidArgumentError("value '" + text + "' is out of range for field '" +
                                          node.name + "'");
            }
        }
        return EncodeUnsigned(static_cast<uint64_t>(value), info.size, bigEndian);
    }

    if (info.kind == PrimitiveKind::Unsigned) {
        uint64_t value = 0;
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        if (result.ec != std::errc() || result.ptr != text.data() + text.size()) {
            ThrowInvalidArgumentError("cannot parse '" + text + "' as unsigned integer for field '" +
                                      node.name + "'");
        }
        if (info.size < 8) {
            const uint64_t maximum = (uint64_t{1} << (info.size * 8)) - 1;
            if (value > maximum) {
                ThrowInvalidArgumentError("value '" + text + "' is out of range for field '" +
                                          node.name + "'");
            }
        }
        return EncodeUnsigned(value, info.size, bigEndian);
    }

    double parsed = 0.0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (result.ec != std::errc() || result.ptr != text.data() + text.size()) {
        ThrowInvalidArgumentError("cannot parse '" + text + "' as floating point for field '" +
                                  node.name + "'");
    }
    if (info.kind == PrimitiveKind::Float) {
        const float value = static_cast<float>(parsed);
        uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        return EncodeUnsigned(bits, 4, bigEndian);
    }
    uint64_t bits = 0;
    std::memcpy(&bits, &parsed, sizeof(bits));
    return EncodeUnsigned(bits, 8, bigEndian);
}

std::string JsonQuote(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 2);
    out.push_back('"');
    for (const char rawChar : text) {
        const auto c = static_cast<unsigned char>(rawChar);
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20) {
                    static constexpr char kHex[] = "0123456789abcdef";
                    out += "\\u00";
                    out.push_back(kHex[(c >> 4) & 0x0F]);
                    out.push_back(kHex[c & 0x0F]);
                } else {
                    out.push_back(rawChar);
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

std::string FormatValueText(const TypeTreeNode& node, const ObjectValue& value, bool bigEndian,
                            bool topLevelString, uint32_t maxArrayItems, uint32_t depth,
                            uint32_t maxDepth) {
    if (value.kind == ValueKind::Primitive) {
        return FormatPrimitive(node, value.primitiveBytes, bigEndian);
    }
    if (value.kind == ValueKind::String) {
        return topLevelString ? value.text : JsonQuote(value.text);
    }
    if (value.kind == ValueKind::Array) {
        const TypeTreeNode& elementNode = GetArrayElementNode(node);
        if (depth >= maxDepth) {
            return "<array count=" + std::to_string(value.children.size()) + ">";
        }
        std::string out = "[";
        const size_t limit = std::min<size_t>(value.children.size(), maxArrayItems);
        for (size_t i = 0; i < limit; ++i) {
            if (i != 0) {
                out += ", ";
            }
            out += FormatValueText(elementNode, value.children[i], bigEndian, false, maxArrayItems,
                                   depth + 1, maxDepth);
        }
        if (limit < value.children.size()) {
            if (limit != 0) {
                out += ", ";
            }
            out += "... +" + std::to_string(value.children.size() - limit) + " more";
        }
        out += "]";
        return out;
    }
    if (value.kind == ValueKind::Struct) {
        if (depth >= maxDepth) {
            return "<" + node.type + ">";
        }
        std::string out = "{";
        for (size_t i = 0; i < node.children.size() && i < value.children.size(); ++i) {
            if (i != 0) {
                out += ", ";
            }
            out += JsonQuote(node.children[i].name);
            out += ": ";
            out += FormatValueText(node.children[i], value.children[i], bigEndian, false,
                                   maxArrayItems, depth + 1, maxDepth);
        }
        out += "}";
        return out;
    }
    return "<unknown value>";
}

struct PathStep {
    bool isIndex = false;
    std::string name;
    size_t index = 0;
};

std::vector<PathStep> ParseFieldPath(const std::string& path) {
    if (path.empty()) {
        ThrowInvalidArgumentError("field path is empty");
    }

    std::vector<PathStep> steps;
    size_t position = 0;
    while (position < path.size()) {
        if (path[position] == '.') {
            ThrowInvalidArgumentError("invalid field path '" + path + "'");
        }

        std::string name;
        while (position < path.size() && path[position] != '.' && path[position] != '[') {
            if (path[position] == ']') {
                ThrowInvalidArgumentError("invalid field path '" + path + "'");
            }
            name.push_back(path[position]);
            ++position;
        }
        if (!name.empty()) {
            PathStep step;
            step.name = std::move(name);
            steps.push_back(std::move(step));
        }

        while (position < path.size() && path[position] == '[') {
            ++position;
            const size_t start = position;
            size_t index = 0;
            while (position < path.size() && path[position] >= '0' && path[position] <= '9') {
                const size_t digit = static_cast<size_t>(path[position] - '0');
                if (index > (std::numeric_limits<size_t>::max() - digit) / 10) {
                    ThrowInvalidArgumentError("array index is too large in field path '" + path + "'");
                }
                index = index * 10 + digit;
                ++position;
            }
            if (position == start || position >= path.size() || path[position] != ']') {
                ThrowInvalidArgumentError("invalid array index in field path '" + path + "'");
            }
            ++position;
            PathStep step;
            step.isIndex = true;
            step.index = index;
            steps.push_back(std::move(step));
        }

        if (position < path.size()) {
            if (path[position] != '.') {
                ThrowInvalidArgumentError("invalid field path '" + path + "'");
            }
            ++position;
            if (position == path.size()) {
                ThrowInvalidArgumentError("field path ends with '.'");
            }
        }
    }

    if (steps.empty()) {
        ThrowInvalidArgumentError("field path is empty");
    }
    return steps;
}

struct ResolvedField {
    const TypeTreeNode* node = nullptr;
    ObjectValue* value = nullptr;
};

ResolvedField ResolveField(const TypeTreeNode& root, ObjectValue& value,
                           const std::vector<PathStep>& steps) {
    const TypeTreeNode* node = &root;
    ObjectValue* current = &value;
    std::string walked;

    for (const PathStep& step : steps) {
        if (!step.isIndex) {
            if (current->kind != ValueKind::Struct) {
                ThrowInvalidArgumentError("cannot access field '" + step.name +
                                          "' on a non-struct value");
            }
            size_t childIndex = node->children.size();
            for (size_t i = 0; i < node->children.size(); ++i) {
                if (node->children[i].name == step.name) {
                    childIndex = i;
                    break;
                }
            }
            if (childIndex == node->children.size() ||
                childIndex >= current->children.size()) {
                ThrowInvalidArgumentError("field '" + step.name + "' was not found" +
                                          (walked.empty() ? std::string()
                                                          : " below '" + walked + "'"));
            }
            node = &node->children[childIndex];
            current = &current->children[childIndex];
            if (!walked.empty()) {
                walked += '.';
            }
            walked += step.name;
        } else {
            if (current->kind != ValueKind::Array) {
                ThrowInvalidArgumentError("cannot index a non-array value" +
                                          (walked.empty() ? std::string()
                                                          : " below '" + walked + "'"));
            }
            if (step.index >= current->children.size()) {
                ThrowInvalidArgumentError("array index " + std::to_string(step.index) +
                                          " is out of range (count " +
                                          std::to_string(current->children.size()) + ")");
            }
            node = &GetArrayElementNode(*node);
            current = &current->children[step.index];
        }
    }
    return {node, current};
}

void AppendI32(std::vector<uint8_t>& out, int32_t value, bool bigEndian) {
    AppendU32(out, static_cast<uint32_t>(value), bigEndian);
}

void AppendI64(std::vector<uint8_t>& out, int64_t value, bool bigEndian) {
    AppendU64(out, static_cast<uint64_t>(value), bigEndian);
}

}  // namespace

SerializedFile SerializedFile::Parse(std::vector<uint8_t> bytes, std::string nodePath,
                                     uint32_t nodeIndex) {
    if (bytes.size() < 48) {
        ThrowFormatError("serialized file node '" + nodePath +
                         "' is smaller than the 48-byte header");
    }

    SerializedFile file;
    file.nodePath_ = std::move(nodePath);
    file.nodeIndex_ = nodeIndex;

    std::memcpy(file.headerQ0_.data(), bytes.data(), file.headerQ0_.size());
    file.version_ = ReadU32(bytes.data() + 8, true);
    std::memcpy(file.headerU12_.data(), bytes.data() + 12, file.headerU12_.size());
    const uint64_t metadataSize = ReadU64(bytes.data() + 16, true);
    const uint64_t fileSize = ReadU64(bytes.data() + 24, true);
    const uint64_t dataOffset = ReadU64(bytes.data() + 32, true);
    std::memcpy(file.headerFlags64_.data(), bytes.data() + 40, file.headerFlags64_.size());

    if (file.version_ != kSupportedSerializedFileVersion) {
        ThrowUnsupportedError("serialized file node '" + file.nodePath_ + "' uses format version " +
                              std::to_string(file.version_) + "; this branch supports version " +
                              std::to_string(kSupportedSerializedFileVersion));
    }
    if (fileSize != static_cast<uint64_t>(bytes.size())) {
        ThrowFormatError("serialized file node '" + file.nodePath_ + "' declares file size " +
                         std::to_string(fileSize) + " but has " +
                         std::to_string(bytes.size()) + " bytes");
    }
    if (dataOffset < 48 || dataOffset > fileSize || metadataSize > dataOffset - 48) {
        ThrowFormatError("invalid serialized file layout (metadata size " +
                         std::to_string(metadataSize) + ", data offset " +
                         std::to_string(dataOffset) + ", file size " +
                         std::to_string(fileSize) + ")");
    }

    file.metadataSize_ = metadataSize;
    file.fileSize_ = fileSize;
    file.dataOffset_ = dataOffset;
    file.metadataBigEndian_ = (file.headerFlags64_[0] & 0xFFu) != 0;
    const bool bigEndian = file.metadataBigEndian_;

    const uint8_t* metadataStart = bytes.data() + 48;
    MetadataReader reader(metadataStart, static_cast<size_t>(metadataSize), bigEndian);

    file.unityVersion_ = reader.CString(1024);
    file.targetPlatform_ = reader.U32();
    if (file.version_ >= 13) {
        file.enableTypeTree_ = reader.U8() != 0;
    }

    const int32_t typeCount = reader.I32();
    if (typeCount < 0 || static_cast<uint32_t>(typeCount) > kMaxTypeCount) {
        ThrowFormatError("invalid serialized type count " + std::to_string(typeCount));
    }
    file.types_.resize(static_cast<size_t>(typeCount));
    for (SerializedType& type : file.types_) {
        ParseSerializedType(reader, file.version_, file.enableTypeTree_, type);
    }

    if (file.version_ >= 7 && file.version_ <= 13) {
        reader.U32();
    }

    const size_t prefixEnd = reader.Position();
    file.metadataPrefix_.assign(metadataStart, metadataStart + prefixEnd);

    const int32_t objectCount = reader.I32();
    if (objectCount < 0 || static_cast<uint32_t>(objectCount) > kMaxObjectCount) {
        ThrowFormatError("invalid serialized object count " + std::to_string(objectCount));
    }
    file.objects_.resize(static_cast<size_t>(objectCount));
    const uint64_t availableData = fileSize - dataOffset;
    for (ObjectData& object : file.objects_) {
        reader.Align(4);
        object.info.pathID = reader.I64();
        object.info.byteStart = reader.U64();
        object.info.byteSize = reader.U32();
        object.info.typeID = reader.U32();
        if (object.info.byteStart > availableData ||
            object.info.byteSize > availableData - object.info.byteStart) {
            ThrowFormatError("object " + std::to_string(object.info.pathID) +
                             " range lies outside the serialized data section");
        }
    }

    const size_t suffixStart = reader.Position();

    const int32_t scriptCount = reader.I32();
    if (scriptCount < 0 || static_cast<uint32_t>(scriptCount) > kMaxObjectCount) {
        ThrowFormatError("invalid script count " + std::to_string(scriptCount));
    }
    file.scripts_.resize(static_cast<size_t>(scriptCount));
    for (LocalScript& script : file.scripts_) {
        script.fileIndex = reader.I32();
        if (file.version_ >= 14) {
            reader.Align(4);
        }
        script.localIdentifier = reader.I64();
    }

    const int32_t externalCount = reader.I32();
    if (externalCount < 0 || static_cast<uint32_t>(externalCount) > kMaxObjectCount) {
        ThrowFormatError("invalid external reference count " + std::to_string(externalCount));
    }
    file.externals_.resize(static_cast<size_t>(externalCount));
    for (FileIdentifier& external : file.externals_) {
        if (file.version_ >= 6) {
            external.tempEmpty = reader.CString(kMaxSerializedString);
            reader.ReadBytes(external.guid.data(), external.guid.size());
            external.type = reader.I32();
            external.path = reader.CString(kMaxSerializedString);
        } else {
            ThrowUnsupportedError("external references before serialized file v6 are not supported");
        }
    }

    if (file.version_ >= 20) {
        const int32_t refTypeCount = reader.I32();
        if (refTypeCount < 0 || static_cast<uint32_t>(refTypeCount) > kMaxTypeCount) {
            ThrowFormatError("invalid reference type count " + std::to_string(refTypeCount));
        }
        file.refTypes_.resize(static_cast<size_t>(refTypeCount));
        for (SerializedType& type : file.refTypes_) {
            ParseSerializedType(reader, file.version_, file.enableTypeTree_, type);
        }
    }

    file.userInformation_ = reader.CString(kMaxSerializedString);

    file.metadataSuffix_.assign(metadataStart + suffixStart,
                                metadataStart + static_cast<size_t>(metadataSize));
    file.metadataPadding_.assign(bytes.begin() + static_cast<std::ptrdiff_t>(48 + metadataSize),
                                 bytes.begin() + static_cast<std::ptrdiff_t>(dataOffset));

    for (ObjectData& object : file.objects_) {
        const size_t start = static_cast<size_t>(dataOffset + object.info.byteStart);
        const size_t size = static_cast<size_t>(object.info.byteSize);
        object.bytes.assign(bytes.begin() + static_cast<std::ptrdiff_t>(start),
                            bytes.begin() + static_cast<std::ptrdiff_t>(start + size));
    }

    file.DecodeAllObjects();
    return file;
}

void SerializedFile::DecodeAllObjects() {
    for (ObjectData& object : objects_) {
        object.decoded = false;
        object.decodeError.clear();
        object.value = ObjectValue{};
        try {
            DecodeObject(object);
            object.decoded = true;
        } catch (const ArchiveError& error) {
            object.decodeError = error.what();
        }
    }
}

void SerializedFile::DecodeObject(ObjectData& object) const {
    if (object.info.typeID >= types_.size()) {
        ThrowFormatError("object " + std::to_string(object.info.pathID) + " references type index " +
                         std::to_string(object.info.typeID) + " but the file has only " +
                         std::to_string(types_.size()) + " types");
    }
    const SerializedType& type = types_[object.info.typeID];
    if (!enableTypeTree_ || type.roots.empty()) {
        ThrowUnsupportedError("object " + std::to_string(object.info.pathID) + " (class " +
                              type.className + ") has no TypeTree");
    }
    if (type.roots.size() != 1) {
        ThrowFormatError("object " + std::to_string(object.info.pathID) +
                         " has a TypeTree with multiple roots");
    }

    ValueReader reader(object.bytes.data(), object.bytes.size(), metadataBigEndian_);
    ObjectValue value;
    ReadValue(type.roots.front(), reader, value);
    if (reader.Remaining() != 0) {
        for (size_t i = 0; i < reader.Remaining(); ++i) {
            if (reader.Current()[i] != 0) {
                ThrowFormatError("object " + std::to_string(object.info.pathID) +
                                 " has " + std::to_string(reader.Remaining()) +
                                 " unconsumed non-zero bytes");
            }
        }
    }
    object.value = std::move(value);
}

std::vector<uint8_t> SerializedFile::EncodeObject(const ObjectData& object) const {
    if (object.info.typeID >= types_.size()) {
        ThrowFormatError("object " + std::to_string(object.info.pathID) + " references type index " +
                         std::to_string(object.info.typeID) + " but the file has only " +
                         std::to_string(types_.size()) + " types");
    }
    const SerializedType& type = types_[object.info.typeID];
    if (!enableTypeTree_ || type.roots.size() != 1) {
        ThrowUnsupportedError("object " + std::to_string(object.info.pathID) + " (class " +
                              type.className + ") cannot be encoded without a TypeTree");
    }
    ValueWriter writer(metadataBigEndian_);
    WriteValue(type.roots.front(), object.value, writer);
    return writer.bytes;
}

SerializedFile::ObjectData* SerializedFile::FindObject(int64_t pathID) {
    for (ObjectData& object : objects_) {
        if (object.info.pathID == pathID) {
            return &object;
        }
    }
    return nullptr;
}

const SerializedFile::ObjectData* SerializedFile::FindObject(int64_t pathID) const {
    for (const ObjectData& object : objects_) {
        if (object.info.pathID == pathID) {
            return &object;
        }
    }
    return nullptr;
}

bool SerializedFile::HasDirtyObjects() const noexcept {
    for (const ObjectData& object : objects_) {
        if (object.dirty) {
            return true;
        }
    }
    return false;
}

std::vector<uint8_t> SerializedFile::Serialize() {
    std::vector<uint8_t> data;
    size_t estimated = 0;
    for (const ObjectData& object : objects_) {
        estimated += object.bytes.size() + 8;
    }
    data.reserve(estimated);

    for (ObjectData& object : objects_) {
        if (object.dirty) {
            if (!object.decoded) {
                ThrowUnsupportedError("object " + std::to_string(object.info.pathID) +
                                      " cannot be serialized because it was not decoded" +
                                      (object.decodeError.empty()
                                           ? std::string()
                                           : ": " + object.decodeError));
            }
            object.bytes = EncodeObject(object);
        }
        if (object.bytes.size() > static_cast<size_t>(std::numeric_limits<uint32_t>::max())) {
            ThrowFormatError("object " + std::to_string(object.info.pathID) +
                             " is too large for a 32-bit byteSize");
        }
        while ((data.size() & 7u) != 0) {
            data.push_back(0);
        }
        object.info.byteStart = static_cast<uint64_t>(data.size());
        object.info.byteSize = static_cast<uint32_t>(object.bytes.size());
        data.insert(data.end(), object.bytes.begin(), object.bytes.end());
    }

    std::vector<uint8_t> metadata = metadataPrefix_;
    AppendI32(metadata, static_cast<int32_t>(objects_.size()), metadataBigEndian_);
    for (const ObjectData& object : objects_) {
        while ((metadata.size() & 3u) != 0) {
            metadata.push_back(0);
        }
        AppendI64(metadata, object.info.pathID, metadataBigEndian_);
        AppendU64(metadata, object.info.byteStart, metadataBigEndian_);
        AppendU32(metadata, object.info.byteSize, metadataBigEndian_);
        AppendU32(metadata, object.info.typeID, metadataBigEndian_);
    }
    metadata.insert(metadata.end(), metadataSuffix_.begin(), metadataSuffix_.end());

    const uint64_t newMetadataSize = static_cast<uint64_t>(metadata.size());
    if (newMetadataSize > std::numeric_limits<uint64_t>::max() - 48) {
        ThrowFormatError("serialized file metadata size overflows");
    }
    const uint64_t newDataOffset = (48 + newMetadataSize + 15) & ~uint64_t{15};
    const uint64_t paddingSize = newDataOffset - 48 - newMetadataSize;

    std::vector<uint8_t> padding;
    if (newMetadataSize == metadataSize_ && paddingSize == metadataPadding_.size()) {
        padding = metadataPadding_;
    } else {
        padding.assign(static_cast<size_t>(paddingSize), 0);
    }

    if (data.size() > std::numeric_limits<uint64_t>::max() - newDataOffset) {
        ThrowFormatError("serialized file size overflows");
    }
    const uint64_t newFileSize = newDataOffset + static_cast<uint64_t>(data.size());

    std::vector<uint8_t> output;
    output.reserve(static_cast<size_t>(newFileSize));
    output.insert(output.end(), headerQ0_.begin(), headerQ0_.end());
    AppendU32BE(output, version_);
    output.insert(output.end(), headerU12_.begin(), headerU12_.end());
    AppendU64BE(output, newMetadataSize);
    AppendU64BE(output, newFileSize);
    AppendU64BE(output, newDataOffset);
    output.insert(output.end(), headerFlags64_.begin(), headerFlags64_.end());
    output.insert(output.end(), metadata.begin(), metadata.end());
    output.insert(output.end(), padding.begin(), padding.end());
    output.insert(output.end(), data.begin(), data.end());

    metadataSize_ = newMetadataSize;
    dataOffset_ = newDataOffset;
    fileSize_ = newFileSize;
    metadataPadding_ = std::move(padding);
    return output;
}

std::string SerializedFile::GetField(ObjectData& object, const std::string& fieldPath) const {
    if (!object.decoded) {
        ThrowUnsupportedError("object " + std::to_string(object.info.pathID) +
                              " cannot be decoded" +
                              (object.decodeError.empty() ? std::string()
                                                          : ": " + object.decodeError));
    }
    if (object.info.typeID >= types_.size() || types_[object.info.typeID].roots.size() != 1) {
        ThrowUnsupportedError("object " + std::to_string(object.info.pathID) +
                              " has no usable TypeTree");
    }
    const std::vector<PathStep> steps = ParseFieldPath(fieldPath);
    const SerializedType& type = types_[object.info.typeID];
    const ResolvedField resolved = ResolveField(type.roots.front(), object.value, steps);
    if (resolved.value->kind == ValueKind::String) {
        return resolved.value->text;
    }
    if (resolved.value->kind == ValueKind::Primitive) {
        return FormatPrimitive(*resolved.node, resolved.value->primitiveBytes, metadataBigEndian_);
    }
    return FormatValueText(*resolved.node, *resolved.value, metadataBigEndian_, false, 32, 0, 16);
}

void SerializedFile::SetField(ObjectData& object, const std::string& fieldPath,
                              const std::string& value) {
    if (!object.decoded) {
        ThrowUnsupportedError("object " + std::to_string(object.info.pathID) +
                              " cannot be decoded" +
                              (object.decodeError.empty() ? std::string()
                                                          : ": " + object.decodeError));
    }
    if (object.info.typeID >= types_.size() || types_[object.info.typeID].roots.size() != 1) {
        ThrowUnsupportedError("object " + std::to_string(object.info.pathID) +
                              " has no usable TypeTree");
    }
    const std::vector<PathStep> steps = ParseFieldPath(fieldPath);
    const SerializedType& type = types_[object.info.typeID];
    const ResolvedField resolved = ResolveField(type.roots.front(), object.value, steps);

    if (resolved.value->kind == ValueKind::String) {
        resolved.value->text = value;
        resolved.value->stringDirty = true;
        object.dirty = true;
        return;
    }
    if (resolved.value->kind == ValueKind::Primitive) {
        resolved.value->primitiveBytes = ParsePrimitive(*resolved.node, value, metadataBigEndian_);
        object.dirty = true;
        return;
    }
    ThrowInvalidArgumentError("field '" + fieldPath +
                              "' is not a primitive or string; only scalar field edits are supported");
}

std::string SerializedFile::DumpObject(ObjectData& object, uint32_t maxArrayItems) const {
    if (!object.decoded) {
        ThrowUnsupportedError("object " + std::to_string(object.info.pathID) +
                              " cannot be decoded" +
                              (object.decodeError.empty() ? std::string()
                                                          : ": " + object.decodeError));
    }
    if (object.info.typeID >= types_.size() || types_[object.info.typeID].roots.size() != 1) {
        ThrowUnsupportedError("object " + std::to_string(object.info.pathID) +
                              " has no usable TypeTree");
    }
    const SerializedType& type = types_[object.info.typeID];
    return FormatValueText(type.roots.front(), object.value, metadataBigEndian_, false, maxArrayItems,
                           0, 64);
}

}  // namespace unityasset
