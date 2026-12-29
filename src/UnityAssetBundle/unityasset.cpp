#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "unityasset/unityasset.h"

#include "ArchiveError.h"
#include "AssetBundle.h"

#include <Windows.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <new>
#include <string>
#include <system_error>
#include <utility>

struct ua_context {
    std::string last_error;

    // Owned raw pointer. Created with new in ua_bundle_open and released with
    // delete in ua_bundle_close / ua_bundle_open / ua_context_destroy.
    unityasset::AssetBundle* bundle = nullptr;
};

namespace {

void clear_error(ua_context* context) noexcept {
    if (context == nullptr) {
        return;
    }
    try {
        context->last_error.clear();
    } catch (...) {
        // A C API entry point must never let an exception escape.
    }
}

void set_error(ua_context* context, std::string message) noexcept {
    if (context == nullptr) {
        return;
    }
    try {
        context->last_error = std::move(message);
    } catch (...) {
        // Best effort only; the status code still reports the failure.
    }
}

std::wstring utf8_to_wide(const char* utf8) {
    if (utf8 == nullptr || *utf8 == '\0') {
        return std::wstring();
    }

    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, nullptr, 0);
    if (size <= 0) {
        return std::wstring();
    }

    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, wide.data(), size) <= 0) {
        return std::wstring();
    }

    // MultiByteToWideChar includes the terminating NUL in the count.
    wide.pop_back();
    return wide;
}

bool path_from_utf8(const char* utf8, std::filesystem::path& out_path) {
    const std::wstring wide = utf8_to_wide(utf8);
    if (wide.empty()) {
        return false;
    }
    out_path = std::filesystem::path(wide);
    return true;
}

ua_status status_from_kind(unityasset::ErrorKind kind) noexcept {
    switch (kind) {
        case unityasset::ErrorKind::Io:
            return UA_STATUS_IO_ERROR;
        case unityasset::ErrorKind::Format:
            return UA_STATUS_FORMAT_ERROR;
        case unityasset::ErrorKind::Unsupported:
            return UA_STATUS_NOT_IMPLEMENTED;
        case unityasset::ErrorKind::InvalidArgument:
            return UA_STATUS_INVALID_ARGUMENT;
        case unityasset::ErrorKind::Internal:
            return UA_STATUS_INTERNAL_ERROR;
        default:
            return UA_STATUS_INTERNAL_ERROR;
    }
}

template <typename Function>
ua_status guard(ua_context* context, Function&& function) noexcept {
    try {
        return function();
    } catch (const unityasset::ArchiveError& error) {
        set_error(context, error.what());
        return status_from_kind(error.kind());
    } catch (const std::bad_alloc&) {
        set_error(context, "out of memory");
        return UA_STATUS_OUT_OF_MEMORY;
    } catch (const std::exception& error) {
        set_error(context, std::string("unexpected error: ") + error.what());
        return UA_STATUS_INTERNAL_ERROR;
    } catch (...) {
        set_error(context, "unexpected non-standard error");
        return UA_STATUS_INTERNAL_ERROR;
    }
}

unityasset::AssetBundle* require_bundle(ua_context* context) noexcept {
    if (context->bundle == nullptr) {
        set_error(context, "no bundle is open");
        return nullptr;
    }
    return context->bundle;
}

char* copy_to_caller(const std::string& text) {
    char* copy = static_cast<char*>(std::malloc(text.size() + 1));
    if (copy == nullptr) {
        throw std::bad_alloc();
    }
    if (!text.empty()) {
        std::memcpy(copy, text.data(), text.size());
    }
    copy[text.size()] = '\0';
    return copy;
}

}  // namespace

extern "C" {

UA_API const char* ua_version(void) {
    return UA_VERSION_STRING;
}

UA_API const char* ua_status_message(ua_status status) {
    switch (status) {
        case UA_STATUS_OK:
            return "success";
        case UA_STATUS_INVALID_ARGUMENT:
            return "invalid argument";
        case UA_STATUS_IO_ERROR:
            return "I/O error";
        case UA_STATUS_NOT_IMPLEMENTED:
            return "not implemented";
        case UA_STATUS_FORMAT_ERROR:
            return "invalid bundle format";
        case UA_STATUS_OUT_OF_MEMORY:
            return "out of memory";
        case UA_STATUS_INTERNAL_ERROR:
            return "internal error";
        default:
            return "unknown status";
    }
}

UA_API ua_status ua_context_create(ua_context** out_context) {
    if (out_context == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    *out_context = nullptr;

    ua_context* context = new (std::nothrow) ua_context();
    if (context == nullptr) {
        return UA_STATUS_OUT_OF_MEMORY;
    }

    *out_context = context;
    return UA_STATUS_OK;
}

UA_API void ua_context_destroy(ua_context* context) {
    if (context == nullptr) {
        return;
    }
    delete context->bundle;
    context->bundle = nullptr;
    delete context;
}

UA_API const char* ua_context_last_error(const ua_context* context) {
    if (context == nullptr) {
        return nullptr;
    }
    return context->last_error.c_str();
}

UA_API ua_status ua_bundle_open(ua_context* context, const char* utf8_path) {
    if (context == nullptr || utf8_path == nullptr || *utf8_path == '\0') {
        set_error(context, "bundle path is empty");
        return UA_STATUS_INVALID_ARGUMENT;
    }

    clear_error(context);

    return guard(context, [&]() -> ua_status {
        std::filesystem::path path;
        if (!path_from_utf8(utf8_path, path)) {
            set_error(context, "bundle path is not valid UTF-8");
            return UA_STATUS_INVALID_ARGUMENT;
        }

        delete context->bundle;
        context->bundle = nullptr;

        unityasset::AssetBundle* bundle = new unityasset::AssetBundle(std::move(path));
        try {
            bundle->Load();
        } catch (...) {
            delete bundle;
            throw;
        }
        context->bundle = bundle;
        return UA_STATUS_OK;
    });
}

UA_API ua_status ua_bundle_get_info(const ua_context* context, ua_bundle_info* out_info) {
    if (context == nullptr || out_info == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    try {
        const unityasset::ArchiveStorageReader& reader = context->bundle->GetArchive();
        const unityasset::ArchiveStorageHeader::Header& header = reader.GetHeader();

        ua_bundle_info info = {};
        info.signature = header.signature.c_str();
        info.unity_version = header.unityVersion.c_str();
        info.unity_revision = header.unityRevision.c_str();
        info.version = header.version;
        info.flags = header.flags;
        info.compression_type = header.flags & unityasset::kArchiveFlagsCompressionTypeMask;
        info.declared_size = header.size;
        info.file_size = reader.GetFileSize();
        info.header_size = reader.GetHeaderSize();
        info.blocks_info_offset = reader.GetBlocksInfoOffset();
        info.compressed_blocks_info_size = header.compressedBlocksInfoSize;
        info.uncompressed_blocks_info_size = header.uncompressedBlocksInfoSize;
        info.data_offset = reader.GetDataOffset();
        info.block_count = static_cast<uint32_t>(reader.GetBlocksInfo().blocks.size());
        info.node_count = static_cast<uint32_t>(reader.GetDirectoryInfo().nodes.size());
        info.total_uncompressed_size = reader.GetTotalUncompressedSize();
        info.total_compressed_size = reader.GetTotalCompressedSize();

        *out_info = info;
        return UA_STATUS_OK;
    } catch (const std::bad_alloc&) {
        set_error(mutable_context, "out of memory");
        return UA_STATUS_OUT_OF_MEMORY;
    } catch (...) {
        set_error(mutable_context, "unexpected error while reading bundle info");
        return UA_STATUS_INTERNAL_ERROR;
    }
}

UA_API ua_status ua_bundle_get_block(const ua_context* context, uint32_t index,
                                     ua_block_info* out_block) {
    if (context == nullptr || out_block == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    const std::vector<unityasset::ArchiveStorageHeader::StorageBlock>& blocks =
        context->bundle->GetArchive().GetBlocksInfo().blocks;
    if (index >= blocks.size()) {
        set_error(mutable_context, "block index " + std::to_string(index) +
                                       " is out of range (block count " +
                                       std::to_string(blocks.size()) + ")");
        return UA_STATUS_INVALID_ARGUMENT;
    }

    const unityasset::ArchiveStorageHeader::StorageBlock& block = blocks[index];
    out_block->uncompressed_size = block.uncompressedSize;
    out_block->compressed_size = block.compressedSize;
    out_block->flags = block.flags;
    return UA_STATUS_OK;
}

UA_API ua_status ua_bundle_get_node(const ua_context* context, uint32_t index,
                                    ua_node_info* out_node) {
    if (context == nullptr || out_node == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    const std::vector<unityasset::ArchiveStorageHeader::Node>& nodes =
        context->bundle->GetArchive().GetDirectoryInfo().nodes;
    if (index >= nodes.size()) {
        set_error(mutable_context, "node index " + std::to_string(index) +
                                       " is out of range (node count " +
                                       std::to_string(nodes.size()) + ")");
        return UA_STATUS_INVALID_ARGUMENT;
    }

    const unityasset::ArchiveStorageHeader::Node& node = nodes[index];
    out_node->path = node.path.c_str();
    out_node->offset = node.offset;
    out_node->size = node.size;
    out_node->flags = node.flags;
    return UA_STATUS_OK;
}

UA_API ua_status ua_bundle_extract_node(const ua_context* context, uint32_t node_index,
                                        const char* utf8_output_path) {
    if (context == nullptr || utf8_output_path == nullptr || *utf8_output_path == '\0') {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    return guard(mutable_context, [&]() -> ua_status {
        std::filesystem::path outputPath;
        if (!path_from_utf8(utf8_output_path, outputPath)) {
            set_error(mutable_context, "output path is not valid UTF-8");
            return UA_STATUS_INVALID_ARGUMENT;
        }

        const unityasset::Buffer data = context->bundle->GetArchive().ReadNode(node_index);

        std::ofstream out(outputPath, std::ios::binary | std::ios::trunc);
        if (!out) {
            unityasset::ThrowIoError("cannot create output file '" +
                                     unityasset::PathToUtf8(outputPath) + "'");
        }
        if (!data.Empty()) {
            out.write(reinterpret_cast<const char*>(data.Data()),
                      static_cast<std::streamsize>(data.Size()));
            if (!out) {
                unityasset::ThrowIoError("failed to write output file '" +
                                         unityasset::PathToUtf8(outputPath) + "'");
            }
        }
        out.close();
        if (!out) {
            unityasset::ThrowIoError("failed to close output file '" +
                                     unityasset::PathToUtf8(outputPath) + "'");
        }
        return UA_STATUS_OK;
    });
}

UA_API ua_status ua_bundle_write(const ua_context* context, const char* utf8_output_path,
                                 ua_write_mode mode) {
    if (context == nullptr || utf8_output_path == nullptr || *utf8_output_path == '\0') {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    if (mode != UA_WRITE_PRESERVE && mode != UA_WRITE_REPACK) {
        set_error(mutable_context, "unknown write mode");
        return UA_STATUS_INVALID_ARGUMENT;
    }

    return guard(mutable_context, [&]() -> ua_status {
        std::filesystem::path outputPath;
        if (!path_from_utf8(utf8_output_path, outputPath)) {
            set_error(mutable_context, "output path is not valid UTF-8");
            return UA_STATUS_INVALID_ARGUMENT;
        }

        if (mode == UA_WRITE_PRESERVE) {
            context->bundle->WritePreserved(outputPath);
        } else {
            context->bundle->WriteRepacked(outputPath);
        }
        return UA_STATUS_OK;
    });
}

UA_API void ua_bundle_close(ua_context* context) {
    if (context == nullptr) {
        return;
    }
    delete context->bundle;
    context->bundle = nullptr;
    clear_error(context);
}

UA_API ua_status ua_bundle_get_serialized_file_count(const ua_context* context,
                                                     uint32_t* out_count) {
    if (context == nullptr || out_count == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    *out_count = context->bundle->GetSerializedFileCount();
    return UA_STATUS_OK;
}

UA_API ua_status ua_bundle_get_serialized_file(const ua_context* context, uint32_t index,
                                               ua_serialized_file_info* out_info) {
    if (context == nullptr || out_info == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    return guard(mutable_context, [&]() -> ua_status {
        const unityasset::SerializedFile& file = context->bundle->GetSerializedFile(index);
        ua_serialized_file_info info = {};
        info.node_path = file.GetNodePath().c_str();
        info.unity_version = file.GetUnityVersion().c_str();
        info.version = file.GetVersion();
        info.type_count = file.GetTypeCount();
        info.object_count = file.GetObjectCount();
        info.data_offset = file.GetDataOffset();
        info.file_size = file.GetFileSize();
        info.metadata_size = file.GetMetadataSize();
        info.target_platform = file.GetTargetPlatform();
        info.enable_type_tree = file.IsTypeTreeEnabled() ? 1u : 0u;
        info.metadata_big_endian = file.IsMetadataBigEndian() ? 1u : 0u;
        info.script_count = static_cast<uint32_t>(file.GetScripts().size());
        info.external_count = static_cast<uint32_t>(file.GetExternals().size());
        info.ref_type_count = static_cast<uint32_t>(file.GetRefTypes().size());
        *out_info = info;
        return UA_STATUS_OK;
    });
}

UA_API ua_status ua_serialized_file_get_external(const ua_context* context, uint32_t file_index,
                                                 uint32_t external_index,
                                                 ua_external_info* out_info) {
    if (context == nullptr || out_info == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    return guard(mutable_context, [&]() -> ua_status {
        const unityasset::SerializedFile& file = context->bundle->GetSerializedFile(file_index);
        const auto& externals = file.GetExternals();
        if (external_index >= externals.size()) {
            unityasset::ThrowInvalidArgumentError(
                "external index " + std::to_string(external_index) +
                " is out of range (external count " + std::to_string(externals.size()) + ")");
        }
        const unityasset::SerializedFile::FileIdentifier& entry = externals[external_index];
        ua_external_info info = {};
        info.path = entry.path.c_str();
        info.temp_empty = entry.tempEmpty.c_str();
        std::memcpy(info.guid, entry.guid.data(), sizeof(info.guid));
        info.type = entry.type;
        info.file_id = external_index + 1;
        *out_info = info;
        return UA_STATUS_OK;
    });
}

UA_API ua_status ua_serialized_file_get_type(const ua_context* context, uint32_t file_index,
                                             uint32_t type_index, ua_type_info* out_info) {
    if (context == nullptr || out_info == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    return guard(mutable_context, [&]() -> ua_status {
        const unityasset::SerializedFile& file = context->bundle->GetSerializedFile(file_index);
        const auto& types = file.GetTypes();
        if (type_index >= types.size()) {
            unityasset::ThrowInvalidArgumentError(
                "type index " + std::to_string(type_index) + " is out of range (type count " +
                std::to_string(types.size()) + ")");
        }
        const unityasset::SerializedFile::SerializedType& type = types[type_index];
        ua_type_info info = {};
        info.class_id = type.classID;
        info.class_name = type.className.c_str();
        info.script_type_index = type.scriptTypeIndex;
        info.is_stripped = type.isStrippedType;
        info.node_count = static_cast<uint32_t>(file.FlattenTypeNodes(type_index).size());
        std::memcpy(info.old_type_hash, type.oldTypeHash.data(), sizeof(info.old_type_hash));
        *out_info = info;
        return UA_STATUS_OK;
    });
}

UA_API ua_status ua_serialized_file_get_type_node(const ua_context* context, uint32_t file_index,
                                                  uint32_t type_index, uint32_t node_index,
                                                  ua_type_node_info* out_info) {
    if (context == nullptr || out_info == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    return guard(mutable_context, [&]() -> ua_status {
        const unityasset::SerializedFile& file = context->bundle->GetSerializedFile(file_index);
        const auto nodes = file.FlattenTypeNodes(type_index);
        if (node_index >= nodes.size()) {
            unityasset::ThrowInvalidArgumentError(
                "TypeTree node index " + std::to_string(node_index) +
                " is out of range (node count " + std::to_string(nodes.size()) + ")");
        }
        const unityasset::TypeTreeNode& node = *nodes[node_index];
        ua_type_node_info info = {};
        info.level = node.level;
        info.type_name = node.type.c_str();
        info.name = node.name.c_str();
        info.byte_size = node.byteSize;
        info.type_flags = node.typeFlags;
        info.meta_flag = node.metaFlag;
        info.version = node.version;
        info.index = node.index;
        *out_info = info;
        return UA_STATUS_OK;
    });
}

UA_API ua_status ua_serialized_file_get_object_count(const ua_context* context,
                                                     uint32_t file_index, uint32_t* out_count) {
    if (context == nullptr || out_count == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    return guard(mutable_context, [&]() -> ua_status {
        const unityasset::SerializedFile& file = context->bundle->GetSerializedFile(file_index);
        *out_count = file.GetObjectCount();
        return UA_STATUS_OK;
    });
}

UA_API ua_status ua_serialized_file_get_object(const ua_context* context, uint32_t file_index,
                                               uint32_t object_index,
                                               ua_object_info* out_info) {
    if (context == nullptr || out_info == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    return guard(mutable_context, [&]() -> ua_status {
        const unityasset::SerializedFile& file = context->bundle->GetSerializedFile(file_index);
        if (object_index >= file.GetObjects().size()) {
            unityasset::ThrowInvalidArgumentError(
                "object index " + std::to_string(object_index) + " is out of range (object count " +
                std::to_string(file.GetObjects().size()) + ")");
        }
        const unityasset::SerializedFile::ObjectData& object = file.GetObjects()[object_index];
        ua_object_info info = {};
        info.path_id = object.info.pathID;
        info.class_id =
            object.info.typeID < file.GetTypes().size()
                ? static_cast<uint32_t>(file.GetTypes()[object.info.typeID].classID)
                : 0;
        info.class_name = object.info.typeID < file.GetTypes().size()
                              ? file.GetTypes()[object.info.typeID].className.c_str()
                              : "Unknown";
        info.type_index = object.info.typeID;
        info.byte_start = object.info.byteStart;
        info.byte_size = object.info.byteSize;
        info.modified = object.dirty ? 1u : 0u;
        info.decoded = object.decoded ? 1u : 0u;
        *out_info = info;
        return UA_STATUS_OK;
    });
}

UA_API ua_status ua_object_get_field(const ua_context* context, uint32_t file_index,
                                     int64_t path_id, const char* utf8_field_path,
                                     char** out_utf8) {
    if (out_utf8 != nullptr) {
        *out_utf8 = nullptr;
    }
    if (context == nullptr || utf8_field_path == nullptr || *utf8_field_path == '\0' ||
        out_utf8 == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    return guard(mutable_context, [&]() -> ua_status {
        unityasset::SerializedFile& file = context->bundle->GetSerializedFile(file_index);
        unityasset::SerializedFile::ObjectData* object =
            context->bundle->FindObject(file_index, path_id);
        const std::string value = file.GetField(*object, utf8_field_path);
        *out_utf8 = copy_to_caller(value);
        return UA_STATUS_OK;
    });
}

UA_API ua_status ua_object_dump(const ua_context* context, uint32_t file_index, int64_t path_id,
                                uint32_t max_array_items, char** out_utf8) {
    if (out_utf8 != nullptr) {
        *out_utf8 = nullptr;
    }
    if (context == nullptr || out_utf8 == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    return guard(mutable_context, [&]() -> ua_status {
        unityasset::SerializedFile& file = context->bundle->GetSerializedFile(file_index);
        unityasset::SerializedFile::ObjectData* object =
            context->bundle->FindObject(file_index, path_id);
        const std::string text = file.DumpObject(*object, max_array_items);
        *out_utf8 = copy_to_caller(text);
        return UA_STATUS_OK;
    });
}

UA_API ua_status ua_object_set_field(const ua_context* context, uint32_t file_index,
                                     int64_t path_id, const char* utf8_field_path,
                                     const char* utf8_value) {
    if (context == nullptr || utf8_field_path == nullptr || *utf8_field_path == '\0' ||
        utf8_value == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    return guard(mutable_context, [&]() -> ua_status {
        unityasset::SerializedFile& file = context->bundle->GetSerializedFile(file_index);
        unityasset::SerializedFile::ObjectData* object =
            context->bundle->FindObject(file_index, path_id);
        file.SetField(*object, utf8_field_path, utf8_value);
        return UA_STATUS_OK;
    });
}

UA_API ua_status ua_object_read_raw(const ua_context* context, uint32_t file_index,
                                    int64_t path_id, void** out_data, size_t* out_size) {
    if (out_data != nullptr) {
        *out_data = nullptr;
    }
    if (out_size != nullptr) {
        *out_size = 0;
    }
    if (context == nullptr || out_data == nullptr || out_size == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    ua_context* mutable_context = const_cast<ua_context*>(context);
    clear_error(mutable_context);
    if (require_bundle(mutable_context) == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }

    return guard(mutable_context, [&]() -> ua_status {
        const unityasset::SerializedFile::ObjectData* object =
            context->bundle->FindObject(file_index, path_id);
        const size_t size = object->bytes.Size();
        void* data = nullptr;
        if (size != 0) {
            data = std::malloc(size);
            if (data == nullptr) {
                throw std::bad_alloc();
            }
            std::memcpy(data, object->bytes.Data(), size);
        }
        *out_data = data;
        *out_size = size;
        return UA_STATUS_OK;
    });
}

UA_API void ua_free(void* memory) {
    std::free(memory);
}

}  // extern "C"
