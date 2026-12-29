#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "unityasset/unityasset.h"

#include "ArchiveError.h"
#include "ArchiveStorageCreator.h"
#include "ArchiveStorageReader.h"

#include <Windows.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <new>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

struct ua_context {
    std::string last_error;

    // Owned raw pointer. Created with new in ua_bundle_open and released with
    // delete in ua_bundle_close / ua_bundle_open / ua_context_destroy.
    unityasset::ArchiveStorageReader* bundle = nullptr;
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

        unityasset::ArchiveStorageReader* reader =
            new unityasset::ArchiveStorageReader(std::move(path));
        try {
            reader->Initialize();
        } catch (...) {
            delete reader;
            throw;
        }
        context->bundle = reader;
        return UA_STATUS_OK;
    });
}

UA_API ua_status ua_bundle_get_info(const ua_context* context, ua_bundle_info* out_info) {
    if (context == nullptr || out_info == nullptr) {
        return UA_STATUS_INVALID_ARGUMENT;
    }
    clear_error(const_cast<ua_context*>(context));
    if (context->bundle == nullptr) {
        set_error(const_cast<ua_context*>(context), "no bundle is open");
        return UA_STATUS_INVALID_ARGUMENT;
    }

    try {
        const unityasset::ArchiveStorageReader& reader = *context->bundle;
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
        set_error(const_cast<ua_context*>(context), "out of memory");
        return UA_STATUS_OUT_OF_MEMORY;
    } catch (...) {
        set_error(const_cast<ua_context*>(context), "unexpected error while reading bundle info");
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
    if (context->bundle == nullptr) {
        set_error(mutable_context, "no bundle is open");
        return UA_STATUS_INVALID_ARGUMENT;
    }

    const std::vector<unityasset::ArchiveStorageHeader::StorageBlock>& blocks =
        context->bundle->GetBlocksInfo().blocks;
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
    if (context->bundle == nullptr) {
        set_error(mutable_context, "no bundle is open");
        return UA_STATUS_INVALID_ARGUMENT;
    }

    const std::vector<unityasset::ArchiveStorageHeader::Node>& nodes =
        context->bundle->GetDirectoryInfo().nodes;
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
    if (context->bundle == nullptr) {
        set_error(mutable_context, "no bundle is open");
        return UA_STATUS_INVALID_ARGUMENT;
    }

    return guard(mutable_context, [&]() -> ua_status {
        std::filesystem::path outputPath;
        if (!path_from_utf8(utf8_output_path, outputPath)) {
            set_error(mutable_context, "output path is not valid UTF-8");
            return UA_STATUS_INVALID_ARGUMENT;
        }

        const std::vector<uint8_t> data = context->bundle->ReadNode(node_index);

        std::ofstream out(outputPath, std::ios::binary | std::ios::trunc);
        if (!out) {
            unityasset::ThrowIoError("cannot create output file '" +
                                     unityasset::PathToUtf8(outputPath) + "'");
        }
        if (!data.empty()) {
            out.write(reinterpret_cast<const char*>(data.data()),
                      static_cast<std::streamsize>(data.size()));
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
    if (context->bundle == nullptr) {
        set_error(mutable_context, "no bundle is open");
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

        const unityasset::ArchiveStorageCreator creator(*context->bundle);
        if (mode == UA_WRITE_PRESERVE) {
            creator.WritePreserved(outputPath);
        } else {
            creator.RepackUncompressed(outputPath);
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

}  // extern "C"
