#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "unityasset/unityasset.h"

#include <Windows.h>

#include <charconv>
#include <cstdint>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>

namespace {

namespace fs = std::filesystem;

constexpr int kExitOk = 0;
constexpr int kExitInternal = 1;
constexpr int kExitUsage = 2;
constexpr int kExitIoError = 3;
constexpr int kExitNotImplemented = 4;
constexpr int kExitFormatError = 5;

void print_usage(std::ostream& out) {
    out << "Usage:\n"
           "  unityasset-cli version\n"
           "  unityasset-cli inspect <bundle>\n"
           "  unityasset-cli extract <bundle> <output-dir>\n"
           "  unityasset-cli rewrite <bundle> <output>\n"
           "  unityasset-cli repack <bundle> <output>\n"
           "  unityasset-cli files <bundle>\n"
           "  unityasset-cli objects <bundle> [file-index]\n"
           "  unityasset-cli externals <bundle> [file-index]\n"
           "  unityasset-cli get <bundle> <file-index> <path-id> <field-path>\n"
           "  unityasset-cli dump <bundle> <file-index> <path-id> [max-array-items]\n"
           "  unityasset-cli set <bundle> <file-index> <path-id> <field-path> <value> <output>\n"
           "  unityasset-cli help\n"
           "\n"
           "Commands:\n"
           "  version   Print the UnityAssetBundle library version.\n"
           "  inspect   Print UnityFS header, block table and directory nodes.\n"
           "  extract   Decompress every directory node into <output-dir>.\n"
           "  rewrite   Write the bundle back using the preserved layout.\n"
           "  repack    Write the bundle back with uncompressed blocks; object\n"
           "            edits (if any) are rebuilt into the output.\n"
           "  files     List SerializedFile nodes and their type/object counts.\n"
           "  objects   List SerializedFile::ObjectInfo entries.\n"
           "  externals List SerializedFile::externals_ FileIdentifier entries.\n"
           "  get       Read one field from a decoded object.\n"
           "  dump      Print a decoded object value tree.\n"
           "  set       Edit one primitive/string field and write the bundle to\n"
           "            <output> (uses repack write-back).\n"
           "  help      Show this help text.\n";
}

std::string wide_to_utf8(const wchar_t* text) {
    if (text == nullptr) {
        return std::string();
    }

    const int size =
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        return std::string();
    }

    std::string result(static_cast<std::size_t>(size), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, result.data(), size, nullptr,
                            nullptr) <= 0) {
        return std::string();
    }

    result.pop_back();
    return result;
}

std::string path_to_utf8(const fs::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

fs::path path_from_utf8_bytes(const std::string& value) {
    const std::u8string text(reinterpret_cast<const char8_t*>(value.data()), value.size());
    return fs::path(text);
}

int status_to_exit_code(ua_status status) {
    switch (status) {
        case UA_STATUS_OK:
            return kExitOk;
        case UA_STATUS_INVALID_ARGUMENT:
            return kExitUsage;
        case UA_STATUS_IO_ERROR:
            return kExitIoError;
        case UA_STATUS_NOT_IMPLEMENTED:
            return kExitNotImplemented;
        case UA_STATUS_FORMAT_ERROR:
            return kExitFormatError;
        default:
            return kExitInternal;
    }
}

std::string hex_value(uint64_t value, int width) {
    std::ostringstream out;
    out << "0x" << std::hex << std::nouppercase << std::setw(width) << std::setfill('0') << value;
    return out.str();
}

const char* compression_type_name(uint32_t type) {
    switch (type) {
        case 0:
            return "none";
        case 1:
            return "LZMA";
        case 2:
            return "LZ4";
        case 3:
            return "LZ4HC";
        default:
            return "unknown";
    }
}

std::string describe_archive_flags(uint32_t flags) {
    const uint32_t compression = flags & 0x3Fu;
    std::ostringstream out;
    out << hex_value(flags, 8) << " (" << compression_type_name(compression);
    if ((flags & 0x40u) != 0) {
        out << ", blocks+directory combined";
    }
    if ((flags & 0x80u) != 0) {
        out << ", blocks info at end";
    } else {
        out << ", blocks info at front";
    }
    if ((flags & 0x100u) != 0) {
        out << ", old-web-plugin compat";
    }
    if ((flags & 0x200u) != 0) {
        out << ", align data to 16";
    }
    const uint32_t unknown = flags & ~0x3FFu;
    if (unknown != 0) {
        out << ", unknown bits " << hex_value(unknown, 8);
    }
    out << ")";
    return out.str();
}

std::string describe_block_flags(uint16_t flags) {
    const uint32_t compression = flags & 0x3Fu;
    std::ostringstream out;
    out << hex_value(flags, 4) << " (" << compression_type_name(compression);
    if ((flags & 0x40u) != 0) {
        out << ", streamed";
    }
    const uint32_t unknown = flags & ~0x7Fu;
    if (unknown != 0) {
        out << ", unknown bits " << hex_value(unknown, 4);
    }
    out << ")";
    return out.str();
}

bool open_bundle(ua_context* context, const std::string& path, const char* command,
                 ua_status& out_status) {
    out_status = ua_bundle_open(context, path.c_str());
    if (out_status == UA_STATUS_OK) {
        return true;
    }
    const char* error = ua_context_last_error(context);
    std::cerr << command << ": "
              << (error != nullptr && *error != '\0' ? error : ua_status_message(out_status))
              << '\n';
    return false;
}

int report_failure(ua_context* context, const char* command, ua_status status) {
    const char* error = ua_context_last_error(context);
    if (error != nullptr && *error != '\0') {
        std::cerr << command << ": " << error << '\n';
    } else {
        std::cerr << command << ": " << ua_status_message(status) << '\n';
    }
    return status_to_exit_code(status);
}

int run_version() {
    std::cout << "UnityAssetBundle " << ua_version() << '\n';
    return kExitOk;
}

int run_inspect(int argc, wchar_t** argv) {
    if (argc != 3) {
        std::cerr << "inspect: expected exactly one bundle path\n";
        print_usage(std::cerr);
        return kExitUsage;
    }

    const std::string path = wide_to_utf8(argv[2]);
    if (path.empty()) {
        std::cerr << "inspect: bundle path is not valid Unicode\n";
        return kExitUsage;
    }

    ua_context* context = nullptr;
    ua_status status = ua_context_create(&context);
    if (status != UA_STATUS_OK) {
        std::cerr << "inspect: " << ua_status_message(status) << '\n';
        return status_to_exit_code(status);
    }

    int exitCode = kExitOk;
    ua_status openStatus = UA_STATUS_INTERNAL_ERROR;
    if (!open_bundle(context, path, "inspect", openStatus)) {
        exitCode = status_to_exit_code(openStatus);
    } else {
        ua_bundle_info info = {};
        status = ua_bundle_get_info(context, &info);
        if (status != UA_STATUS_OK) {
            exitCode = report_failure(context, "inspect", status);
        } else {
            std::cout << "Bundle: " << path << '\n'
                      << "  signature: " << info.signature << '\n'
                      << "  archive version: " << info.version << '\n'
                      << "  unity version string: " << info.unity_version << '\n'
                      << "  unity revision string: " << info.unity_revision << '\n'
                      << "  declared size: " << info.declared_size
                      << " (file size: " << info.file_size << ")\n"
                      << "  flags: " << describe_archive_flags(info.flags) << '\n'
                      << "  header size: " << info.header_size << '\n'
                      << "  blocks info: offset=" << info.blocks_info_offset
                      << ", stored=" << info.compressed_blocks_info_size
                      << ", uncompressed=" << info.uncompressed_blocks_info_size
                      << ", compression=" << compression_type_name(info.compression_type) << '\n'
                      << "  data offset: " << info.data_offset << '\n'
                      << "  blocks: " << info.block_count << " (uncompressed total="
                      << info.total_uncompressed_size
                      << ", stored total=" << info.total_compressed_size << ")\n";

            for (uint32_t i = 0; i < info.block_count && exitCode == kExitOk; ++i) {
                ua_block_info block = {};
                status = ua_bundle_get_block(context, i, &block);
                if (status != UA_STATUS_OK) {
                    exitCode = report_failure(context, "inspect", status);
                    break;
                }
                std::cout << "    [" << i << "] uncompressed=" << block.uncompressed_size
                          << " stored=" << block.compressed_size << " flags="
                          << describe_block_flags(block.flags) << '\n';
            }

            std::cout << "  nodes: " << info.node_count << '\n';
            for (uint32_t i = 0; i < info.node_count && exitCode == kExitOk; ++i) {
                ua_node_info node = {};
                status = ua_bundle_get_node(context, i, &node);
                if (status != UA_STATUS_OK) {
                    exitCode = report_failure(context, "inspect", status);
                    break;
                }
                std::cout << "    [" << i << "] offset=" << node.offset << " size=" << node.size
                          << " flags=" << hex_value(node.flags, 8) << " path=" << node.path
                          << '\n';
            }
        }
    }

    ua_context_destroy(context);
    return exitCode;
}

char upper_ascii(char value) {
    return (value >= 'a' && value <= 'z') ? static_cast<char>(value - 'a' + 'A') : value;
}

bool is_reserved_device_name(const std::string& component) {
    std::string base;
    base.reserve(component.size());
    for (const char value : component) {
        if (value == '.') {
            break;
        }
        base.push_back(upper_ascii(value));
    }
    if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL") {
        return true;
    }
    if (base.size() == 4 && (base.rfind("COM", 0) == 0 || base.rfind("LPT", 0) == 0) &&
        base[3] >= '1' && base[3] <= '9') {
        return true;
    }
    return false;
}

bool sanitize_node_path(const std::string& raw, fs::path& relativePath, std::string& reason) {
    if (raw.empty()) {
        reason = "empty node path";
        return false;
    }

    std::string normalized = raw;
    for (char& value : normalized) {
        if (value == '\\') {
            value = '/';
        }
    }
    if (normalized.front() == '/') {
        reason = "absolute path";
        return false;
    }

    fs::path result;
    std::size_t start = 0;
    for (;;) {
        const std::size_t slash = normalized.find('/', start);
        const std::size_t end = slash == std::string::npos ? normalized.size() : slash;
        if (end == start) {
            reason = "empty path component";
            return false;
        }

        const std::string component = normalized.substr(start, end - start);
        if (component == "." || component == "..") {
            reason = "relative path component";
            return false;
        }
        if (component.find(':') != std::string::npos) {
            reason = "colon in path component";
            return false;
        }
        if (component.back() == '.' || component.back() == ' ') {
            reason = "component ends with a dot or space";
            return false;
        }
        for (const char value : component) {
            if (static_cast<unsigned char>(value) < 0x20) {
                reason = "control character in path component";
                return false;
            }
        }
        if (is_reserved_device_name(component)) {
            reason = "reserved Windows device name";
            return false;
        }

        result /= path_from_utf8_bytes(component);
        if (slash == std::string::npos) {
            break;
        }
        start = slash + 1;
        if (start == normalized.size()) {
            reason = "trailing slash";
            return false;
        }
    }

    relativePath = result;
    return true;
}

int run_extract(int argc, wchar_t** argv) {
    if (argc != 4) {
        std::cerr << "extract: expected <bundle> <output-dir>\n";
        print_usage(std::cerr);
        return kExitUsage;
    }

    const std::string bundlePath = wide_to_utf8(argv[2]);
    if (bundlePath.empty()) {
        std::cerr << "extract: bundle path is not valid Unicode\n";
        return kExitUsage;
    }
    const fs::path outputDir(argv[3]);

    ua_context* context = nullptr;
    ua_status status = ua_context_create(&context);
    if (status != UA_STATUS_OK) {
        std::cerr << "extract: " << ua_status_message(status) << '\n';
        return status_to_exit_code(status);
    }

    int exitCode = kExitOk;
    ua_status openStatus = UA_STATUS_INTERNAL_ERROR;
    if (!open_bundle(context, bundlePath, "extract", openStatus)) {
        exitCode = status_to_exit_code(openStatus);
    } else {
        ua_bundle_info info = {};
        status = ua_bundle_get_info(context, &info);
        if (status != UA_STATUS_OK) {
            exitCode = report_failure(context, "extract", status);
        } else {
            std::error_code ec;
            fs::create_directories(outputDir, ec);
            if (ec || !fs::is_directory(outputDir, ec)) {
                std::cerr << "extract: cannot create output directory '"
                          << path_to_utf8(outputDir) << "'"
                          << (ec ? ": " + ec.message() : std::string()) << '\n';
                exitCode = kExitIoError;
            }

            for (uint32_t i = 0; i < info.node_count && exitCode == kExitOk; ++i) {
                ua_node_info node = {};
                status = ua_bundle_get_node(context, i, &node);
                if (status != UA_STATUS_OK) {
                    exitCode = report_failure(context, "extract", status);
                    break;
                }

                fs::path relativePath;
                std::string reason;
                if (!sanitize_node_path(node.path, relativePath, reason)) {
                    std::cerr << "extract: unsafe node path at index " << i << " ('" << node.path
                              << "'): " << reason << '\n';
                    exitCode = kExitFormatError;
                    break;
                }

                const fs::path target = outputDir / relativePath;
                const fs::path parent = target.parent_path();
                if (!parent.empty()) {
                    ec.clear();
                    fs::create_directories(parent, ec);
                    if (ec) {
                        std::cerr << "extract: cannot create directory '"
                                  << path_to_utf8(parent) << "': " << ec.message() << '\n';
                        exitCode = kExitIoError;
                        break;
                    }
                }

                const std::string targetUtf8 = path_to_utf8(target);
                status = ua_bundle_extract_node(context, i, targetUtf8.c_str());
                if (status != UA_STATUS_OK) {
                    exitCode = report_failure(context, "extract", status);
                    break;
                }
            }

            if (exitCode == kExitOk) {
                std::cout << "extracted " << info.node_count << " node(s) from " << bundlePath
                          << " to " << path_to_utf8(outputDir) << '\n';
            }
        }
    }

    ua_context_destroy(context);
    return exitCode;
}

int run_write(int argc, wchar_t** argv, bool repack) {
    const char* command = repack ? "repack" : "rewrite";
    if (argc != 4) {
        std::cerr << command << ": expected <bundle> <output>\n";
        print_usage(std::cerr);
        return kExitUsage;
    }

    const std::string bundlePath = wide_to_utf8(argv[2]);
    const std::string outputPath = wide_to_utf8(argv[3]);
    if (bundlePath.empty() || outputPath.empty()) {
        std::cerr << command << ": path is not valid Unicode\n";
        return kExitUsage;
    }

    ua_context* context = nullptr;
    ua_status status = ua_context_create(&context);
    if (status != UA_STATUS_OK) {
        std::cerr << command << ": " << ua_status_message(status) << '\n';
        return status_to_exit_code(status);
    }

    int exitCode = kExitOk;
    ua_status openStatus = UA_STATUS_INTERNAL_ERROR;
    if (!open_bundle(context, bundlePath, command, openStatus)) {
        exitCode = status_to_exit_code(openStatus);
    } else {
        status = ua_bundle_write(context, outputPath.c_str(),
                                 repack ? UA_WRITE_REPACK : UA_WRITE_PRESERVE);
        if (status != UA_STATUS_OK) {
            exitCode = report_failure(context, command, status);
        } else {
            std::error_code ec;
            const uint64_t outputSize = fs::file_size(fs::path(argv[3]), ec);
            std::cout << (repack ? "repacked " : "rewrote ") << bundlePath << " -> "
                      << outputPath << " (" << (repack ? "uncompressed" : "preserved");
            if (!ec) {
                std::cout << ", " << outputSize << " bytes";
            }
            std::cout << ")\n";
        }
    }

    ua_context_destroy(context);
    return exitCode;
}

bool parse_u32_arg(const std::string& text, uint32_t& value) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc() && result.ptr == text.data() + text.size();
}

bool parse_i64_arg(const std::string& text, int64_t& value) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc() && result.ptr == text.data() + text.size();
}

int run_files(int argc, wchar_t** argv) {
    if (argc != 3) {
        std::cerr << "files: expected <bundle>\n";
        return kExitUsage;
    }
    const std::string bundlePath = wide_to_utf8(argv[2]);
    if (bundlePath.empty()) {
        std::cerr << "files: bundle path is not valid Unicode\n";
        return kExitUsage;
    }

    ua_context* context = nullptr;
    ua_status status = ua_context_create(&context);
    if (status != UA_STATUS_OK) {
        std::cerr << "files: " << ua_status_message(status) << '\n';
        return status_to_exit_code(status);
    }

    int exitCode = kExitOk;
    ua_status openStatus = UA_STATUS_INTERNAL_ERROR;
    if (!open_bundle(context, bundlePath, "files", openStatus)) {
        exitCode = status_to_exit_code(openStatus);
    } else {
        uint32_t count = 0;
        status = ua_bundle_get_serialized_file_count(context, &count);
        if (status != UA_STATUS_OK) {
            exitCode = report_failure(context, "files", status);
        } else {
            std::cout << "Serialized files: " << count << '\n';
            for (uint32_t i = 0; i < count && exitCode == kExitOk; ++i) {
                ua_serialized_file_info info = {};
                status = ua_bundle_get_serialized_file(context, i, &info);
                if (status != UA_STATUS_OK) {
                    exitCode = report_failure(context, "files", status);
                    break;
                }
                std::cout << "  [" << i << "] node=" << info.node_path
                          << " version=" << info.version
                          << " unityVersion=" << info.unity_version
                          << " types=" << info.type_count
                          << " objects=" << info.object_count
                          << " dataOffset=" << info.data_offset
                          << " fileSize=" << info.file_size << '\n';
            }
        }
    }

    ua_context_destroy(context);
    return exitCode;
}

int run_objects(int argc, wchar_t** argv) {
    if (argc != 3 && argc != 4) {
        std::cerr << "objects: expected <bundle> [file-index]\n";
        return kExitUsage;
    }
    const std::string bundlePath = wide_to_utf8(argv[2]);
    if (bundlePath.empty()) {
        std::cerr << "objects: bundle path is not valid Unicode\n";
        return kExitUsage;
    }
    bool onlyOneFile = false;
    uint32_t requestedFile = 0;
    if (argc == 4) {
        const std::string fileText = wide_to_utf8(argv[3]);
        if (!parse_u32_arg(fileText, requestedFile)) {
            std::cerr << "objects: invalid file index '" << fileText << "'\n";
            return kExitUsage;
        }
        onlyOneFile = true;
    }

    ua_context* context = nullptr;
    ua_status status = ua_context_create(&context);
    if (status != UA_STATUS_OK) {
        std::cerr << "objects: " << ua_status_message(status) << '\n';
        return status_to_exit_code(status);
    }

    int exitCode = kExitOk;
    ua_status openStatus = UA_STATUS_INTERNAL_ERROR;
    if (!open_bundle(context, bundlePath, "objects", openStatus)) {
        exitCode = status_to_exit_code(openStatus);
    } else {
        uint32_t fileCount = 0;
        status = ua_bundle_get_serialized_file_count(context, &fileCount);
        if (status != UA_STATUS_OK) {
            exitCode = report_failure(context, "objects", status);
        } else if (fileCount == 0) {
            std::cout << "no SerializedFile nodes\n";
        } else if (onlyOneFile && requestedFile >= fileCount) {
            std::cerr << "objects: file index " << requestedFile << " is out of range (count "
                      << fileCount << ")\n";
            exitCode = kExitUsage;
        } else {
            const uint32_t first = onlyOneFile ? requestedFile : 0;
            const uint32_t last = onlyOneFile ? requestedFile + 1 : fileCount;
            for (uint32_t fileIndex = first; fileIndex < last && exitCode == kExitOk; ++fileIndex) {
                ua_serialized_file_info fileInfo = {};
                status = ua_bundle_get_serialized_file(context, fileIndex, &fileInfo);
                if (status != UA_STATUS_OK) {
                    exitCode = report_failure(context, "objects", status);
                    break;
                }
                std::cout << "SerializedFile [" << fileIndex << "] " << fileInfo.node_path
                          << " (objects=" << fileInfo.object_count << ")\n";
                uint32_t objectCount = 0;
                status = ua_serialized_file_get_object_count(context, fileIndex, &objectCount);
                if (status != UA_STATUS_OK) {
                    exitCode = report_failure(context, "objects", status);
                    break;
                }
                for (uint32_t i = 0; i < objectCount && exitCode == kExitOk; ++i) {
                    ua_object_info object = {};
                    status = ua_serialized_file_get_object(context, fileIndex, i, &object);
                    if (status != UA_STATUS_OK) {
                        exitCode = report_failure(context, "objects", status);
                        break;
                    }
                    std::cout << "  [" << i << "] pathID=" << object.path_id
                              << " classID=" << object.class_id << " class=" << object.class_name
                              << " typeIndex=" << object.type_index
                              << " byteStart=" << object.byte_start
                              << " byteSize=" << object.byte_size
                              << " modified=" << (object.modified != 0 ? "yes" : "no")
                              << " decoded=" << (object.decoded != 0 ? "yes" : "no") << '\n';
                }
            }
        }
    }

    ua_context_destroy(context);
    return exitCode;
}

std::string guid_to_hex(const uint8_t guid[16]) {
    static constexpr char kHexDigits[] = "0123456789abcdef";
    std::string result;
    result.reserve(32);
    for (int i = 0; i < 16; ++i) {
        result.push_back(kHexDigits[(guid[i] >> 4) & 0x0F]);
        result.push_back(kHexDigits[guid[i] & 0x0F]);
    }
    return result;
}

int run_externals(int argc, wchar_t** argv) {
    if (argc != 3 && argc != 4) {
        std::cerr << "externals: expected <bundle> [file-index]\n";
        return kExitUsage;
    }
    const std::string bundlePath = wide_to_utf8(argv[2]);
    if (bundlePath.empty()) {
        std::cerr << "externals: bundle path is not valid Unicode\n";
        return kExitUsage;
    }
    bool onlyOneFile = false;
    uint32_t requestedFile = 0;
    if (argc == 4) {
        const std::string fileText = wide_to_utf8(argv[3]);
        if (!parse_u32_arg(fileText, requestedFile)) {
            std::cerr << "externals: invalid file index '" << fileText << "'\n";
            return kExitUsage;
        }
        onlyOneFile = true;
    }

    ua_context* context = nullptr;
    ua_status status = ua_context_create(&context);
    if (status != UA_STATUS_OK) {
        std::cerr << "externals: " << ua_status_message(status) << '\n';
        return status_to_exit_code(status);
    }

    int exitCode = kExitOk;
    ua_status openStatus = UA_STATUS_INTERNAL_ERROR;
    if (!open_bundle(context, bundlePath, "externals", openStatus)) {
        exitCode = status_to_exit_code(openStatus);
    } else {
        uint32_t fileCount = 0;
        status = ua_bundle_get_serialized_file_count(context, &fileCount);
        if (status != UA_STATUS_OK) {
            exitCode = report_failure(context, "externals", status);
        } else if (fileCount == 0) {
            std::cout << "no SerializedFile nodes\n";
        } else if (onlyOneFile && requestedFile >= fileCount) {
            std::cerr << "externals: file index " << requestedFile << " is out of range (count "
                      << fileCount << ")\n";
            exitCode = kExitUsage;
        } else {
            const uint32_t first = onlyOneFile ? requestedFile : 0;
            const uint32_t last = onlyOneFile ? requestedFile + 1 : fileCount;
            for (uint32_t fileIndex = first; fileIndex < last && exitCode == kExitOk; ++fileIndex) {
                ua_serialized_file_info fileInfo = {};
                status = ua_bundle_get_serialized_file(context, fileIndex, &fileInfo);
                if (status != UA_STATUS_OK) {
                    exitCode = report_failure(context, "externals", status);
                    break;
                }
                std::cout << "SerializedFile [" << fileIndex << "] " << fileInfo.node_path
                          << " (externals=" << fileInfo.external_count << ")\n";
                if (fileInfo.external_count == 0) {
                    std::cout << "  (none)\n";
                    continue;
                }
                for (uint32_t i = 0; i < fileInfo.external_count && exitCode == kExitOk; ++i) {
                    ua_external_info external = {};
                    status = ua_serialized_file_get_external(context, fileIndex, i, &external);
                    if (status != UA_STATUS_OK) {
                        exitCode = report_failure(context, "externals", status);
                        break;
                    }
                    std::cout << "  [FileID " << external.file_id << "] type=" << external.type
                              << " guid=" << guid_to_hex(external.guid)
                              << " path=" << (external.path != nullptr ? external.path : "")
                              << '\n';
                    if (external.temp_empty != nullptr && *external.temp_empty != '\0') {
                        std::cout << "      tempEmpty=" << external.temp_empty << '\n';
                    }
                }
            }
        }
    }

    ua_context_destroy(context);
    return exitCode;
}

int run_get(int argc, wchar_t** argv) {
    if (argc != 6) {
        std::cerr << "get: expected <bundle> <file-index> <path-id> <field-path>\n";
        return kExitUsage;
    }
    const std::string bundlePath = wide_to_utf8(argv[2]);
    const std::string fileText = wide_to_utf8(argv[3]);
    const std::string pathText = wide_to_utf8(argv[4]);
    const std::string fieldPath = wide_to_utf8(argv[5]);
    uint32_t fileIndex = 0;
    int64_t pathID = 0;
    if (bundlePath.empty() || !parse_u32_arg(fileText, fileIndex) ||
        !parse_i64_arg(pathText, pathID) || fieldPath.empty()) {
        std::cerr << "get: invalid arguments\n";
        return kExitUsage;
    }

    ua_context* context = nullptr;
    ua_status status = ua_context_create(&context);
    if (status != UA_STATUS_OK) {
        std::cerr << "get: " << ua_status_message(status) << '\n';
        return status_to_exit_code(status);
    }

    int exitCode = kExitOk;
    ua_status openStatus = UA_STATUS_INTERNAL_ERROR;
    if (!open_bundle(context, bundlePath, "get", openStatus)) {
        exitCode = status_to_exit_code(openStatus);
    } else {
        char* value = nullptr;
        status = ua_object_get_field(context, fileIndex, pathID, fieldPath.c_str(), &value);
        if (status != UA_STATUS_OK) {
            exitCode = report_failure(context, "get", status);
        } else {
            std::cout << (value != nullptr ? value : "") << '\n';
            ua_free(value);
        }
    }

    ua_context_destroy(context);
    return exitCode;
}

int run_dump(int argc, wchar_t** argv) {
    if (argc != 5 && argc != 6) {
        std::cerr << "dump: expected <bundle> <file-index> <path-id> [max-array-items]\n";
        return kExitUsage;
    }
    const std::string bundlePath = wide_to_utf8(argv[2]);
    const std::string fileText = wide_to_utf8(argv[3]);
    const std::string pathText = wide_to_utf8(argv[4]);
    uint32_t fileIndex = 0;
    int64_t pathID = 0;
    uint32_t maxArrayItems = 16;
    if (bundlePath.empty() || !parse_u32_arg(fileText, fileIndex) ||
        !parse_i64_arg(pathText, pathID)) {
        std::cerr << "dump: invalid arguments\n";
        return kExitUsage;
    }
    if (argc == 6) {
        const std::string limitText = wide_to_utf8(argv[5]);
        if (!parse_u32_arg(limitText, maxArrayItems)) {
            std::cerr << "dump: invalid max-array-items '" << limitText << "'\n";
            return kExitUsage;
        }
    }

    ua_context* context = nullptr;
    ua_status status = ua_context_create(&context);
    if (status != UA_STATUS_OK) {
        std::cerr << "dump: " << ua_status_message(status) << '\n';
        return status_to_exit_code(status);
    }

    int exitCode = kExitOk;
    ua_status openStatus = UA_STATUS_INTERNAL_ERROR;
    if (!open_bundle(context, bundlePath, "dump", openStatus)) {
        exitCode = status_to_exit_code(openStatus);
    } else {
        char* text = nullptr;
        status = ua_object_dump(context, fileIndex, pathID, maxArrayItems, &text);
        if (status != UA_STATUS_OK) {
            exitCode = report_failure(context, "dump", status);
        } else {
            std::cout << (text != nullptr ? text : "") << '\n';
            ua_free(text);
        }
    }

    ua_context_destroy(context);
    return exitCode;
}

int run_set(int argc, wchar_t** argv) {
    if (argc != 8) {
        std::cerr << "set: expected <bundle> <file-index> <path-id> <field-path> <value> <output>\n";
        return kExitUsage;
    }
    const std::string bundlePath = wide_to_utf8(argv[2]);
    const std::string fileText = wide_to_utf8(argv[3]);
    const std::string pathText = wide_to_utf8(argv[4]);
    const std::string fieldPath = wide_to_utf8(argv[5]);
    const std::string valueText = wide_to_utf8(argv[6]);
    const std::string outputPath = wide_to_utf8(argv[7]);
    uint32_t fileIndex = 0;
    int64_t pathID = 0;
    if (bundlePath.empty() || !parse_u32_arg(fileText, fileIndex) ||
        !parse_i64_arg(pathText, pathID) || fieldPath.empty() || outputPath.empty()) {
        std::cerr << "set: invalid arguments\n";
        return kExitUsage;
    }

    ua_context* context = nullptr;
    ua_status status = ua_context_create(&context);
    if (status != UA_STATUS_OK) {
        std::cerr << "set: " << ua_status_message(status) << '\n';
        return status_to_exit_code(status);
    }

    int exitCode = kExitOk;
    ua_status openStatus = UA_STATUS_INTERNAL_ERROR;
    if (!open_bundle(context, bundlePath, "set", openStatus)) {
        exitCode = status_to_exit_code(openStatus);
    } else {
        status = ua_object_set_field(context, fileIndex, pathID, fieldPath.c_str(), valueText.c_str());
        if (status != UA_STATUS_OK) {
            exitCode = report_failure(context, "set", status);
        } else {
            status = ua_bundle_write(context, outputPath.c_str(), UA_WRITE_REPACK);
            if (status != UA_STATUS_OK) {
                exitCode = report_failure(context, "set", status);
            } else {
                std::cout << "edited [file " << fileIndex << ", pathID " << pathID << "] "
                          << fieldPath << " = " << valueText << " -> " << outputPath << '\n';
            }
        }
    }

    ua_context_destroy(context);
    return exitCode;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    if (argc < 2) {
        print_usage(std::cerr);
        return kExitUsage;
    }

    const std::wstring_view command(argv[1]);
    if (command == L"help" || command == L"--help" || command == L"-h") {
        print_usage(std::cout);
        return kExitOk;
    }
    if (command == L"version" || command == L"--version") {
        if (argc != 2) {
            std::cerr << "version: unexpected argument\n";
            return kExitUsage;
        }
        return run_version();
    }
    if (command == L"inspect") {
        return run_inspect(argc, argv);
    }
    if (command == L"extract") {
        return run_extract(argc, argv);
    }
    if (command == L"rewrite") {
        return run_write(argc, argv, false);
    }
    if (command == L"repack") {
        return run_write(argc, argv, true);
    }
    if (command == L"files") {
        return run_files(argc, argv);
    }
    if (command == L"objects") {
        return run_objects(argc, argv);
    }
    if (command == L"externals") {
        return run_externals(argc, argv);
    }
    if (command == L"get") {
        return run_get(argc, argv);
    }
    if (command == L"dump") {
        return run_dump(argc, argv);
    }
    if (command == L"set") {
        return run_set(argc, argv);
    }

    std::cerr << "unknown command\n";
    print_usage(std::cerr);
    return kExitUsage;
}
