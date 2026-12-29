#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "workspace.h"

#include <Windows.h>

#include <algorithm>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <utility>

namespace uagui {

namespace {

std::wstring FormatHexValue(uint64_t value, int width) {
    std::wostringstream out;
    out << L"0x" << std::hex << std::nouppercase << std::setw(width) << std::setfill(L'0')
        << value;
    return out.str();
}

std::wstring FormatGuid(const uint8_t guid[16]) {
    static constexpr wchar_t kDigits[] = L"0123456789abcdef";
    std::wstring out;
    out.reserve(32);
    for (int i = 0; i < 16; ++i) {
        out.push_back(kDigits[(guid[i] >> 4) & 0x0F]);
        out.push_back(kDigits[guid[i] & 0x0F]);
    }
    return out;
}

std::wstring FormatBytesHex(const uint8_t* data, size_t size) {
    static constexpr wchar_t kDigits[] = L"0123456789abcdef";
    std::wstring out;
    out.reserve(size * 2);
    for (size_t i = 0; i < size; ++i) {
        out.push_back(kDigits[(data[i] >> 4) & 0x0F]);
        out.push_back(kDigits[data[i] & 0x0F]);
    }
    return out;
}

const wchar_t* CompressionName(uint32_t type) {
    switch (type) {
        case 0:
            return L"none";
        case 1:
            return L"LZMA";
        case 2:
            return L"LZ4";
        case 3:
            return L"LZ4HC";
        default:
            return L"unknown";
    }
}

std::wstring DescribeArchiveFlags(uint32_t flags) {
    const uint32_t compression = flags & 0x3Fu;
    std::wostringstream out;
    out << FormatHexValue(flags, 8) << L" (" << CompressionName(compression);
    if ((flags & 0x40u) != 0) {
        out << L", blocks+directory combined";
    }
    out << ((flags & 0x80u) != 0 ? L", blocks info at end" : L", blocks info at front");
    if ((flags & 0x100u) != 0) {
        out << L", old-web-plugin compat";
    }
    if ((flags & 0x200u) != 0) {
        out << L", align data to 16";
    }
    const uint32_t unknown = flags & ~0x3FFu;
    if (unknown != 0) {
        out << L", unknown bits " << FormatHexValue(unknown, 8);
    }
    out << L")";
    return out.str();
}

std::wstring DescribeBlockFlags(uint16_t flags) {
    const uint32_t compression = flags & 0x3Fu;
    std::wostringstream out;
    out << FormatHexValue(flags, 4) << L" (" << CompressionName(compression);
    if ((flags & 0x40u) != 0) {
        out << L", streamed";
    }
    const uint32_t unknown = flags & ~0x7Fu;
    if (unknown != 0) {
        out << L", unknown bits " << FormatHexValue(unknown, 4);
    }
    out << L")";
    return out.str();
}

std::wstring ApiError(ua_context* context, ua_status status) {
    if (context != nullptr) {
        const char* error = ua_context_last_error(context);
        if (error != nullptr && *error != '\0') {
            return Utf8ToWide(error);
        }
    }
    return Utf8ToWide(ua_status_message(status));
}

std::wstring BaseNameOfPath(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring NormalizePath(const std::wstring& path) {
    if (path.empty()) {
        return std::wstring();
    }
    const DWORD needed = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (needed == 0) {
        return path;
    }
    std::wstring result(static_cast<size_t>(needed), L'\0');
    const DWORD written = GetFullPathNameW(path.c_str(), needed, result.data(), nullptr);
    if (written == 0 || written >= needed) {
        return path;
    }
    result.resize(static_cast<size_t>(written));
    return result;
}

bool EqualPathIgnoreCase(const std::wstring& left, const std::wstring& right) {
    return CompareStringOrdinal(left.c_str(), static_cast<int>(left.size()), right.c_str(),
                                static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
}

std::wstring FormatHexDump(const uint8_t* data, size_t size, size_t maxBytes) {
    const size_t shown = std::min(size, maxBytes);
    std::wostringstream out;
    for (size_t offset = 0; offset < shown; offset += 16) {
        out << std::hex << std::nouppercase << std::setw(8) << std::setfill(L'0') << offset
            << L"  ";
        const size_t row = std::min<size_t>(16, shown - offset);
        for (size_t i = 0; i < 16; ++i) {
            if (i < row) {
                out << std::setw(2) << std::setfill(L'0') << static_cast<unsigned>(data[offset + i])
                    << L' ';
            } else {
                out << L"   ";
            }
            if (i == 7) {
                out << L' ';
            }
        }
        out << L" |";
        for (size_t i = 0; i < row; ++i) {
            const unsigned char c = data[offset + i];
            out << (c >= 0x20 && c < 0x7F ? static_cast<wchar_t>(c) : L'.');
        }
        out << L"|\n";
    }
    if (shown < size) {
        out << L"... (" << std::dec << (size - shown) << L" more bytes not shown; total "
            << size << L" bytes)\n";
    }
    return out.str();
}

std::wstring FormatTypeLine(ua_context* context, uint32_t fileIndex, uint32_t typeIndex,
                            ua_status& outStatus) {
    ua_type_info info = {};
    outStatus = ua_serialized_file_get_type(context, fileIndex, typeIndex, &info);
    if (outStatus != UA_STATUS_OK) {
        return L"[type " + std::to_wstring(typeIndex) + L"] <error>";
    }
    std::wostringstream line;
    line << L"[" << typeIndex << L"] " << (info.class_name != nullptr ? Utf8ToWide(info.class_name) : L"?")
         << L"  classID=" << info.class_id << L" stripped=" << info.is_stripped
         << L" scriptTypeIndex=" << info.script_type_index << L" nodes=" << info.node_count
         << L" oldTypeHash=" << FormatBytesHex(info.old_type_hash, 16);
    return line.str();
}

}  // namespace

std::wstring Utf8ToWide(const char* utf8) {
    if (utf8 == nullptr || *utf8 == '\0') {
        return std::wstring();
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, nullptr, 0);
    if (size <= 0) {
        return std::wstring();
    }
    std::wstring wide(static_cast<size_t>(size), L'\0');
    if (MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide.data(), size) <= 0) {
        return std::wstring();
    }
    wide.pop_back();
    return wide;
}

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) {
        return std::string();
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        return std::string();
    }
    std::string result(static_cast<size_t>(size), '\0');
    if (WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, result.data(), size, nullptr, nullptr) <= 0) {
        return std::string();
    }
    result.pop_back();
    return result;
}

Workspace::~Workspace() {
    CloseAll();
}

void Workspace::CloseAll() {
    for (LoadedBundle* bundle : bundles_) {
        if (bundle->context != nullptr) {
            ua_context_destroy(bundle->context);
        }
        delete bundle;
    }
    bundles_.clear();
    externals_.clear();
    nextBundleId_ = 1;
}

void Workspace::CloseBundle(uint32_t bundleId) {
    for (size_t i = 0; i < bundles_.size(); ++i) {
        if (bundles_[i]->id != bundleId) {
            continue;
        }
        LoadedBundle* bundle = bundles_[i];
        if (bundle->context != nullptr) {
            ua_context_destroy(bundle->context);
        }
        delete bundle;
        bundles_.erase(bundles_.begin() + static_cast<std::ptrdiff_t>(i));
        break;
    }
    externals_.erase(std::remove_if(externals_.begin(), externals_.end(),
                                    [bundleId](const ExternalRef& ref) {
                                        return ref.bundleId == bundleId;
                                    }),
                     externals_.end());
    ResolveAll();
}

const LoadedBundle* Workspace::FindBundle(uint32_t bundleId) const noexcept {
    for (const LoadedBundle* bundle : bundles_) {
        if (bundle->id == bundleId) {
            return bundle;
        }
    }
    return nullptr;
}

ua_context* Workspace::ContextFor(uint32_t bundleId) const noexcept {
    const LoadedBundle* bundle = FindBundle(bundleId);
    return bundle != nullptr ? bundle->context : nullptr;
}

const ExternalRef* Workspace::FindExternal(uint32_t bundleId, uint32_t fileIndex,
                                           uint32_t externalIndex) const noexcept {
    for (const ExternalRef& ref : externals_) {
        if (ref.bundleId == bundleId && ref.fileIndex == fileIndex &&
            ref.externalIndex == externalIndex) {
            return &ref;
        }
    }
    return nullptr;
}

uint32_t Workspace::UnresolvedExternalCount() const noexcept {
    uint32_t count = 0;
    for (const ExternalRef& ref : externals_) {
        if (!ref.resolved) {
            ++count;
        }
    }
    return count;
}

uint32_t Workspace::CountExternalRefsForFile(uint32_t bundleId, uint32_t fileIndex) const noexcept {
    uint32_t count = 0;
    for (const ExternalRef& ref : externals_) {
        if (ref.bundleId == bundleId && ref.fileIndex == fileIndex) {
            ++count;
        }
    }
    return count;
}

void Workspace::ResolveAll() {
    struct Target {
        std::string nodePath;
        uint32_t bundleId = 0;
        uint32_t fileIndex = 0;
    };
    std::vector<Target> targets;
    for (LoadedBundle* bundle : bundles_) {
        for (uint32_t fileIndex = 0; fileIndex < bundle->serializedFileCount; ++fileIndex) {
            ua_serialized_file_info info = {};
            if (ua_bundle_get_serialized_file(bundle->context, fileIndex, &info) == UA_STATUS_OK &&
                info.node_path != nullptr) {
                Target target;
                target.nodePath = info.node_path;
                target.bundleId = bundle->id;
                target.fileIndex = fileIndex;
                targets.push_back(std::move(target));
            }
        }
    }

    for (ExternalRef& ref : externals_) {
        ref.resolved = false;
        ref.resolvedBundleId = 0;
        ref.resolvedFileIndex = 0;
        if (ref.path.empty()) {
            continue;
        }
        std::string normalized = ref.path;
        for (char& c : normalized) {
            if (c == '\\') {
                c = '/';
            }
        }
        const size_t slash = normalized.find_last_of('/');
        const std::string base =
            slash == std::string::npos ? normalized : normalized.substr(slash + 1);
        if (base.empty()) {
            continue;
        }
        for (const Target& target : targets) {
            if (target.nodePath == base || target.nodePath == normalized) {
                ref.resolved = true;
                ref.resolvedBundleId = target.bundleId;
                ref.resolvedFileIndex = target.fileIndex;
                break;
            }
        }
    }
}

uint32_t Workspace::LoadBundle(const std::wstring& rawPath, std::wstring& errorOut) {
    errorOut.clear();
    const std::wstring path = NormalizePath(rawPath);
    if (path.empty()) {
        errorOut = L"bundle path is empty";
        return 0;
    }

    // Replace an already loaded bundle from the same path.
    for (size_t i = 0; i < bundles_.size();) {
        if (EqualPathIgnoreCase(bundles_[i]->path, path)) {
            CloseBundle(bundles_[i]->id);
        } else {
            ++i;
        }
    }

    const std::string utf8 = WideToUtf8(path);
    if (utf8.empty()) {
        errorOut = L"bundle path is not valid Unicode";
        return 0;
    }

    ua_context* context = nullptr;
    ua_status status = ua_context_create(&context);
    if (status != UA_STATUS_OK) {
        errorOut = Utf8ToWide(ua_status_message(status));
        return 0;
    }
    status = ua_bundle_open(context, utf8.c_str());
    if (status != UA_STATUS_OK) {
        errorOut = ApiError(context, status);
        ua_context_destroy(context);
        return 0;
    }

    LoadedBundle* bundle = new LoadedBundle();
    bundle->id = nextBundleId_++;
    bundle->path = path;
    bundle->utf8Path = utf8;
    bundle->context = context;

    uint32_t fileCount = 0;
    status = ua_bundle_get_serialized_file_count(context, &fileCount);
    if (status != UA_STATUS_OK) {
        errorOut = ApiError(context, status);
        ua_context_destroy(context);
        delete bundle;
        return 0;
    }
    bundle->serializedFileCount = fileCount;

    std::vector<ExternalRef> newExternals;
    for (uint32_t fileIndex = 0; fileIndex < fileCount; ++fileIndex) {
        ua_serialized_file_info info = {};
        status = ua_bundle_get_serialized_file(context, fileIndex, &info);
        if (status != UA_STATUS_OK) {
            errorOut = ApiError(context, status);
            ua_context_destroy(context);
            delete bundle;
            return 0;
        }
        bundle->objectCount += info.object_count;
        bundle->externalCount += info.external_count;
        for (uint32_t externalIndex = 0; externalIndex < info.external_count; ++externalIndex) {
            ua_external_info external = {};
            status = ua_serialized_file_get_external(context, fileIndex, externalIndex, &external);
            if (status != UA_STATUS_OK) {
                errorOut = ApiError(context, status);
                ua_context_destroy(context);
                delete bundle;
                return 0;
            }
            ExternalRef ref;
            ref.bundleId = bundle->id;
            ref.fileIndex = fileIndex;
            ref.externalIndex = externalIndex;
            ref.path = external.path != nullptr ? external.path : "";
            ref.tempEmpty = external.temp_empty != nullptr ? external.temp_empty : "";
            std::copy(std::begin(external.guid), std::end(external.guid), ref.guid.begin());
            ref.type = external.type;
            newExternals.push_back(std::move(ref));
        }
    }

    bundles_.push_back(bundle);
    for (ExternalRef& ref : newExternals) {
        externals_.push_back(std::move(ref));
    }
    ResolveAll();
    return bundle->id;
}

uint32_t Workspace::ReloadAll(std::wstring& errorsOut) {
    errorsOut.clear();
    std::vector<std::wstring> paths;
    paths.reserve(bundles_.size());
    for (const LoadedBundle* bundle : bundles_) {
        paths.push_back(bundle->path);
    }
    CloseAll();
    uint32_t lastId = 0;
    for (const std::wstring& path : paths) {
        std::wstring error;
        const uint32_t id = LoadBundle(path, error);
        if (id != 0) {
            lastId = id;
        } else {
            if (!errorsOut.empty()) {
                errorsOut += L"\n";
            }
            errorsOut += path + L": " + error;
        }
    }
    return lastId;
}

std::wstring Workspace::FormatWorkspaceSummary() const {
    uint32_t serializedFiles = 0;
    uint32_t objects = 0;
    uint32_t externals = 0;
    for (const LoadedBundle* bundle : bundles_) {
        serializedFiles += bundle->serializedFileCount;
        objects += bundle->objectCount;
        externals += bundle->externalCount;
    }

    std::wostringstream out;
    out << L"Workspace\n"
        << L"  bundles          : " << bundles_.size() << L"\n"
        << L"  serialized files : " << serializedFiles << L"\n"
        << L"  objects          : " << objects << L"\n"
        << L"  externals        : " << externals << L" (" << UnresolvedExternalCount()
        << L" unresolved)\n\n"
        << L"Loaded Bundles\n";
    if (bundles_.empty()) {
        out << L"  (none)\n";
    } else {
        for (const LoadedBundle* bundle : bundles_) {
            uint32_t unresolved = 0;
            for (const ExternalRef& ref : externals_) {
                if (ref.bundleId == bundle->id && !ref.resolved) {
                    ++unresolved;
                }
            }
            out << L"  [" << bundle->id << L"] " << bundle->path << L"\n"
                << L"      serializedFiles=" << bundle->serializedFileCount
                << L"  objects=" << bundle->objectCount
                << L"  externals=" << bundle->externalCount << L" (unresolved=" << unresolved
                << L")\n";
        }
    }
    out << L"\nNavigation\n"
        << L"  Bundle -> SerializedFiles -> [i] CAB-... -> Externals / Types / Objects\n"
        << L"  Externals entries with 'resolved' jump to the target SerializedFile on double-click.\n"
        << L"  Unresolved externals open a file dialog to locate and add the target bundle.\n"
        << L"  Selecting an Object fills Details / Fields / TypeTree / Hex tabs.\n";
    return out.str();
}

std::wstring Workspace::FormatBundle(uint32_t bundleId) const {
    const LoadedBundle* bundle = FindBundle(bundleId);
    if (bundle == nullptr) {
        return L"Bundle is no longer loaded.";
    }
    ua_bundle_info info = {};
    const ua_status status = ua_bundle_get_info(bundle->context, &info);
    if (status != UA_STATUS_OK) {
        return L"ua_bundle_get_info failed: " + ApiError(bundle->context, status);
    }

    uint32_t unresolved = 0;
    for (const ExternalRef& ref : externals_) {
        if (ref.bundleId == bundleId && !ref.resolved) {
            ++unresolved;
        }
    }

    std::wostringstream out;
    out << L"Bundle [" << bundleId << L"] " << bundle->path << L"\n"
        << L"  signature              : " << Utf8ToWide(info.signature) << L"\n"
        << L"  archive version        : " << info.version << L"\n"
        << L"  unityVersion           : " << Utf8ToWide(info.unity_version) << L"\n"
        << L"  unityRevision          : " << Utf8ToWide(info.unity_revision) << L"\n"
        << L"  file size              : " << info.file_size << L" bytes\n"
        << L"  declared size          : " << info.declared_size
        << (info.declared_size == info.file_size ? L" (matches)" : L" (mismatch)") << L"\n"
        << L"  flags                  : " << DescribeArchiveFlags(info.flags) << L"\n"
        << L"  header size            : " << info.header_size << L"\n"
        << L"  blocks info            : offset=" << info.blocks_info_offset
        << L" stored=" << info.compressed_blocks_info_size
        << L" uncompressed=" << info.uncompressed_blocks_info_size
        << L" compression=" << CompressionName(info.compression_type) << L"\n"
        << L"  data offset            : " << info.data_offset << L"\n"
        << L"  blocks                 : " << info.block_count
        << L" (uncompressed total=" << info.total_uncompressed_size
        << L", stored total=" << info.total_compressed_size << L")\n"
        << L"  directory nodes        : " << info.node_count << L"\n"
        << L"  serialized files       : " << bundle->serializedFileCount << L"\n"
        << L"  objects                : " << bundle->objectCount << L"\n"
        << L"  externals              : " << bundle->externalCount << L" (unresolved=" << unresolved
        << L")\n\n";

    out << L"SerializedFiles\n";
    for (uint32_t i = 0; i < bundle->serializedFileCount; ++i) {
        ua_serialized_file_info sf = {};
        if (ua_bundle_get_serialized_file(bundle->context, i, &sf) != UA_STATUS_OK) {
            out << L"  [" << i << L"] <error>\n";
            continue;
        }
        uint32_t fileUnresolved = 0;
        for (const ExternalRef& ref : externals_) {
            if (ref.bundleId == bundleId && ref.fileIndex == i && !ref.resolved) {
                ++fileUnresolved;
            }
        }
        out << L"  [" << i << L"] " << Utf8ToWide(sf.node_path)
            << L"  types=" << sf.type_count << L" objects=" << sf.object_count
            << L" externals=" << sf.external_count << L" (unresolved=" << fileUnresolved
            << L")\n";
    }

    out << L"\nDirectoryNodes\n";
    for (uint32_t i = 0; i < info.node_count; ++i) {
        ua_node_info node = {};
        if (ua_bundle_get_node(bundle->context, i, &node) != UA_STATUS_OK) {
            out << L"  [" << i << L"] <error>\n";
            continue;
        }
        out << L"  [" << i << L"] offset=" << node.offset << L" size=" << node.size
            << L" flags=" << FormatHexValue(node.flags, 8) << L" path="
            << Utf8ToWide(node.path) << L"\n";
    }

    out << L"\nBlocks\n";
    for (uint32_t i = 0; i < info.block_count; ++i) {
        ua_block_info block = {};
        if (ua_bundle_get_block(bundle->context, i, &block) != UA_STATUS_OK) {
            out << L"  [" << i << L"] <error>\n";
            continue;
        }
        out << L"  [" << i << L"] uncompressed=" << block.uncompressed_size
            << L" stored=" << block.compressed_size << L" flags="
            << DescribeBlockFlags(block.flags) << L"\n";
    }
    return out.str();
}

std::wstring Workspace::FormatSerializedFile(uint32_t bundleId, uint32_t fileIndex) const {
    ua_context* context = ContextFor(bundleId);
    const LoadedBundle* bundle = FindBundle(bundleId);
    if (context == nullptr || bundle == nullptr) {
        return L"Bundle is no longer loaded.";
    }
    ua_serialized_file_info info = {};
    const ua_status status = ua_bundle_get_serialized_file(context, fileIndex, &info);
    if (status != UA_STATUS_OK) {
        return L"ua_bundle_get_serialized_file failed: " + ApiError(context, status);
    }

    uint32_t unresolved = 0;
    for (const ExternalRef& ref : externals_) {
        if (ref.bundleId == bundleId && ref.fileIndex == fileIndex && !ref.resolved) {
            ++unresolved;
        }
    }

    std::wostringstream out;
    out << L"SerializedFile [" << fileIndex << L"] " << Utf8ToWide(info.node_path) << L"\n"
        << L"  bundle                 : " << bundle->path << L"\n"
        << L"  format version         : " << info.version << L"\n"
        << L"  unityVersion           : " << Utf8ToWide(info.unity_version) << L"\n"
        << L"  target platform        : " << info.target_platform << L"\n"
        << L"  enableTypeTree         : " << (info.enable_type_tree != 0 ? L"true" : L"false")
        << L"\n"
        << L"  metadata endianness    : " << (info.metadata_big_endian != 0 ? L"big-endian" : L"little-endian")
        << L"\n"
        << L"  metadataSize           : " << info.metadata_size << L"\n"
        << L"  dataOffset             : " << info.data_offset << L"\n"
        << L"  fileSize               : " << info.file_size << L"\n"
        << L"  types                  : " << info.type_count << L"\n"
        << L"  objects                : " << info.object_count << L"\n"
        << L"  scripts                : " << info.script_count << L"\n"
        << L"  externals              : " << info.external_count << L" (unresolved=" << unresolved
        << L")\n"
        << L"  reference types        : " << info.ref_type_count << L"\n\n";

    out << L"Types\n";
    for (uint32_t i = 0; i < info.type_count; ++i) {
        ua_status typeStatus = UA_STATUS_OK;
        out << L"  " << FormatTypeLine(context, fileIndex, i, typeStatus) << L"\n";
    }
    if (info.external_count != 0) {
        out << L"\nExternals\n";
        for (uint32_t i = 0; i < info.external_count; ++i) {
            ua_external_info external = {};
            if (ua_serialized_file_get_external(context, fileIndex, i, &external) != UA_STATUS_OK) {
                continue;
            }
            const ExternalRef* ref = FindExternal(bundleId, fileIndex, i);
            out << L"  [FileID " << external.file_id << L"] type=" << external.type << L" path="
                << Utf8ToWide(external.path) << L"  -> "
                << (ref != nullptr && ref->resolved ? L"RESOLVED" : L"not loaded") << L"\n";
        }
    }
    return out.str();
}

std::wstring Workspace::FormatExternalsFolder(uint32_t bundleId, uint32_t fileIndex) const {
    ua_context* context = ContextFor(bundleId);
    const LoadedBundle* bundle = FindBundle(bundleId);
    if (context == nullptr || bundle == nullptr) {
        return L"Bundle is no longer loaded.";
    }
    ua_serialized_file_info sf = {};
    if (ua_bundle_get_serialized_file(context, fileIndex, &sf) != UA_STATUS_OK) {
        return L"Cannot read SerializedFile info.";
    }
    std::wostringstream out;
    out << L"Externals of SerializedFile [" << fileIndex << L"] " << Utf8ToWide(sf.node_path)
        << L" (" << sf.external_count << L")\n\n";
    if (sf.external_count == 0) {
        out << L"  (this SerializedFile has no external references)\n";
        return out.str();
    }
    for (uint32_t i = 0; i < sf.external_count; ++i) {
        ua_external_info external = {};
        if (ua_serialized_file_get_external(context, fileIndex, i, &external) != UA_STATUS_OK) {
            out << L"  [" << i << L"] <error>\n";
            continue;
        }
        const ExternalRef* ref = FindExternal(bundleId, fileIndex, i);
        out << L"  [FileID " << external.file_id << L"] type=" << external.type << L"\n"
            << L"      path : " << Utf8ToWide(external.path) << L"\n"
            << L"      guid : " << FormatGuid(external.guid) << L"\n";
        if (ref != nullptr && ref->resolved) {
            const LoadedBundle* targetBundle = FindBundle(ref->resolvedBundleId);
            ua_serialized_file_info targetInfo = {};
            if (targetBundle != nullptr &&
                ua_bundle_get_serialized_file(targetBundle->context, ref->resolvedFileIndex,
                                              &targetInfo) == UA_STATUS_OK) {
                out << L"      status : RESOLVED -> " << targetBundle->path
                    << L" / SerializedFile [" << ref->resolvedFileIndex << L"] "
                    << Utf8ToWide(targetInfo.node_path) << L"\n";
            } else {
                out << L"      status : RESOLVED (target is no longer loaded)\n";
            }
        } else {
            out << L"      status : NOT LOADED (double-click to locate a bundle)\n";
        }
    }
    return out.str();
}

std::wstring Workspace::FormatExternal(uint32_t bundleId, uint32_t fileIndex,
                                       uint32_t externalIndex) const {
    ua_context* context = ContextFor(bundleId);
    const LoadedBundle* bundle = FindBundle(bundleId);
    if (context == nullptr || bundle == nullptr) {
        return L"Bundle is no longer loaded.";
    }
    ua_serialized_file_info sf = {};
    if (ua_bundle_get_serialized_file(context, fileIndex, &sf) != UA_STATUS_OK) {
        return L"Cannot read SerializedFile info.";
    }
    ua_external_info external = {};
    const ua_status status =
        ua_serialized_file_get_external(context, fileIndex, externalIndex, &external);
    if (status != UA_STATUS_OK) {
        return L"ua_serialized_file_get_external failed: " + ApiError(context, status);
    }
    const ExternalRef* ref = FindExternal(bundleId, fileIndex, externalIndex);

    std::wostringstream out;
    out << L"External FileIdentifier\n"
        << L"  owner bundle    : " << bundle->path << L"\n"
        << L"  owner file      : [" << fileIndex << L"] " << Utf8ToWide(sf.node_path) << L"\n"
        << L"  array index     : " << externalIndex << L"\n"
        << L"  PPtr FileID     : " << external.file_id << L"\n"
        << L"  path            : " << Utf8ToWide(external.path) << L"\n"
        << L"  tempEmpty       : " << Utf8ToWide(external.temp_empty) << L"\n"
        << L"  guid            : " << FormatGuid(external.guid) << L"\n"
        << L"  type            : " << external.type << L"\n";
    if (ref != nullptr && ref->resolved) {
        const LoadedBundle* targetBundle = FindBundle(ref->resolvedBundleId);
        ua_serialized_file_info targetInfo = {};
        if (targetBundle != nullptr &&
            ua_bundle_get_serialized_file(targetBundle->context, ref->resolvedFileIndex,
                                          &targetInfo) == UA_STATUS_OK) {
            out << L"  resolution      : RESOLVED\n"
                << L"  target bundle   : " << targetBundle->path << L"\n"
                << L"  target file     : [" << ref->resolvedFileIndex << L"] "
                << Utf8ToWide(targetInfo.node_path) << L"\n"
                << L"  action          : double-click this item in the tree to jump to the target.\n";
        } else {
            out << L"  resolution      : RESOLVED (target is no longer loaded)\n";
        }
    } else {
        out << L"  resolution      : NOT LOADED\n"
            << L"  action          : double-click this item (or press Enter) to locate and open the target bundle.\n";
    }
    return out.str();
}

std::wstring Workspace::FormatExternalTreeLabel(uint32_t bundleId, uint32_t fileIndex,
                                                uint32_t externalIndex) const {
    ua_context* context = ContextFor(bundleId);
    if (context == nullptr) {
        return L"<unloaded external>";
    }
    ua_external_info external = {};
    if (ua_serialized_file_get_external(context, fileIndex, externalIndex, &external) !=
        UA_STATUS_OK) {
        return L"<error>";
    }
    const ExternalRef* ref = FindExternal(bundleId, fileIndex, externalIndex);
    std::wostringstream out;
    out << L"[FileID " << external.file_id << L"] " << Utf8ToWide(external.path);
    if (ref != nullptr && ref->resolved) {
        const LoadedBundle* targetBundle = FindBundle(ref->resolvedBundleId);
        ua_serialized_file_info targetInfo = {};
        if (targetBundle != nullptr &&
            ua_bundle_get_serialized_file(targetBundle->context, ref->resolvedFileIndex,
                                          &targetInfo) == UA_STATUS_OK) {
            out << L"  -> RESOLVED (" << BaseNameOfPath(targetBundle->path) << L" / ["
                << ref->resolvedFileIndex << L"] " << Utf8ToWide(targetInfo.node_path) << L")";
        } else {
            out << L"  -> RESOLVED";
        }
    } else {
        out << L"  -> NOT LOADED";
    }
    return out.str();
}

std::wstring Workspace::FormatTypesFolder(uint32_t bundleId, uint32_t fileIndex) const {
    ua_context* context = ContextFor(bundleId);
    if (context == nullptr) {
        return L"Bundle is no longer loaded.";
    }
    ua_serialized_file_info sf = {};
    if (ua_bundle_get_serialized_file(context, fileIndex, &sf) != UA_STATUS_OK) {
        return L"Cannot read SerializedFile info.";
    }
    std::wostringstream out;
    out << L"Types of SerializedFile [" << fileIndex << L"] " << Utf8ToWide(sf.node_path)
        << L" (" << sf.type_count << L")\n\n";
    for (uint32_t i = 0; i < sf.type_count; ++i) {
        ua_status typeStatus = UA_STATUS_OK;
        out << L"  " << FormatTypeLine(context, fileIndex, i, typeStatus) << L"\n";
    }
    return out.str();
}

std::wstring Workspace::FormatType(uint32_t bundleId, uint32_t fileIndex,
                                   uint32_t typeIndex) const {
    ua_context* context = ContextFor(bundleId);
    if (context == nullptr) {
        return L"Bundle is no longer loaded.";
    }
    ua_type_info info = {};
    const ua_status status = ua_serialized_file_get_type(context, fileIndex, typeIndex, &info);
    if (status != UA_STATUS_OK) {
        return L"ua_serialized_file_get_type failed: " + ApiError(context, status);
    }
    std::wostringstream out;
    out << L"Type [" << typeIndex << L"] " << Utf8ToWide(info.class_name) << L"\n"
        << L"  classID          : " << info.class_id << L"\n"
        << L"  className        : " << Utf8ToWide(info.class_name) << L"\n"
        << L"  isStripped       : " << (info.is_stripped != 0 ? L"true" : L"false") << L"\n"
        << L"  scriptTypeIndex  : " << info.script_type_index << L"\n"
        << L"  oldTypeHash      : " << FormatBytesHex(info.old_type_hash, 16) << L"\n"
        << L"  TypeTree nodes   : " << info.node_count << L"\n\n"
        << L"See the TypeTree tab for the flattened node list.\n";
    return out.str();
}

std::wstring Workspace::FormatTypeTree(uint32_t bundleId, uint32_t fileIndex,
                                       uint32_t typeIndex) const {
    ua_context* context = ContextFor(bundleId);
    if (context == nullptr) {
        return L"Bundle is no longer loaded.";
    }
    ua_type_info info = {};
    ua_status status = ua_serialized_file_get_type(context, fileIndex, typeIndex, &info);
    if (status != UA_STATUS_OK) {
        return L"ua_serialized_file_get_type failed: " + ApiError(context, status);
    }
    std::wostringstream out;
    out << L"TypeTree for Type [" << typeIndex << L"] " << Utf8ToWide(info.class_name)
        << L" (classID=" << info.class_id << L", nodes=" << info.node_count << L")\n"
        << L"  #   Lvl  type / name                                          byteSize  flags  meta        ver  idx\n";
    for (uint32_t i = 0; i < info.node_count; ++i) {
        ua_type_node_info node = {};
        status = ua_serialized_file_get_type_node(context, fileIndex, typeIndex, i, &node);
        if (status != UA_STATUS_OK) {
            out << L"  [" << i << L"] <error: " << ApiError(context, status) << L">\n";
            break;
        }
        std::wstring indent(static_cast<size_t>(node.level) * 2, L' ');
        std::wstring typeAndName = indent + Utf8ToWide(node.type_name) + L" " +
                                   Utf8ToWide(node.name);
        out << std::dec << std::setw(4) << std::setfill(L' ') << i << L"  " << std::setw(3)
            << static_cast<unsigned>(node.level) << L"  " << std::left << std::setw(50)
            << typeAndName << std::right << std::setw(10) << static_cast<int32_t>(node.byte_size)
            << L"  " << FormatHexValue(node.type_flags, 2) << L"  "
            << FormatHexValue(node.meta_flag, 8) << L"  " << node.version << L"  " << node.index
            << L"\n";
    }
    return out.str();
}

std::wstring Workspace::FormatObjectsFolder(uint32_t bundleId, uint32_t fileIndex) const {
    ua_context* context = ContextFor(bundleId);
    if (context == nullptr) {
        return L"Bundle is no longer loaded.";
    }
    ua_serialized_file_info sf = {};
    if (ua_bundle_get_serialized_file(context, fileIndex, &sf) != UA_STATUS_OK) {
        return L"Cannot read SerializedFile info.";
    }
    uint32_t unresolved = 0;
    for (const ExternalRef& ref : externals_) {
        if (ref.bundleId == bundleId && ref.fileIndex == fileIndex && !ref.resolved) {
            ++unresolved;
        }
    }

    std::wostringstream out;
    out << L"Objects of SerializedFile [" << fileIndex << L"] " << Utf8ToWide(sf.node_path)
        << L" (" << sf.object_count << L")\n";
    if (unresolved != 0) {
        out << L"\n[WARNING] " << unresolved
            << L" external dependencies are not loaded. Objects remain listed, but PPtr targets "
               L"that use these FileIDs may be unavailable.\n"
            << L"Object-level PPtr usage is not exposed by the current C API, so this warning is "
               L"scoped to the SerializedFile, not individual objects.\n";
    }
    out << L"\n";
    for (uint32_t i = 0; i < sf.object_count; ++i) {
        ua_object_info object = {};
        if (ua_serialized_file_get_object(context, fileIndex, i, &object) != UA_STATUS_OK) {
            out << L"  [" << i << L"] <error>\n";
            continue;
        }
        out << L"  [" << i << L"] pathID=" << object.path_id << L" class="
            << Utf8ToWide(object.class_name) << L" classID=" << object.class_id
            << L" typeIndex=" << object.type_index << L" byteStart=" << object.byte_start
            << L" byteSize=" << object.byte_size
            << L" decoded=" << (object.decoded != 0 ? L"yes" : L"no")
            << L" modified=" << (object.modified != 0 ? L"yes" : L"no") << L"\n";
    }
    return out.str();
}

std::wstring Workspace::FormatObject(uint32_t bundleId, uint32_t fileIndex,
                                     uint32_t objectIndex) const {
    ua_context* context = ContextFor(bundleId);
    if (context == nullptr) {
        return L"Bundle is no longer loaded.";
    }
    ua_serialized_file_info sf = {};
    if (ua_bundle_get_serialized_file(context, fileIndex, &sf) != UA_STATUS_OK) {
        return L"Cannot read SerializedFile info.";
    }
    ua_object_info object = {};
    const ua_status status = ua_serialized_file_get_object(context, fileIndex, objectIndex, &object);
    if (status != UA_STATUS_OK) {
        return L"ua_serialized_file_get_object failed: " + ApiError(context, status);
    }
    uint32_t unresolved = 0;
    for (const ExternalRef& ref : externals_) {
        if (ref.bundleId == bundleId && ref.fileIndex == fileIndex && !ref.resolved) {
            ++unresolved;
        }
    }

    std::wostringstream out;
    out << L"Object [" << objectIndex << L"] in SerializedFile [" << fileIndex << L"] "
        << Utf8ToWide(sf.node_path) << L"\n";
    if (unresolved != 0) {
        out << L"  dependency warning: " << unresolved
            << L" external dependencies are not loaded; PPtr targets using those FileIDs may be "
               L"unavailable. This is a SerializedFile-level warning, not a confirmed reference "
               L"from this object.\n";
    }
    out << L"  pathID         : " << object.path_id << L"\n"
        << L"  className      : " << Utf8ToWide(object.class_name) << L"\n"
        << L"  classID        : " << object.class_id << L"\n"
        << L"  typeIndex      : " << object.type_index << L"\n"
        << L"  byteStart      : " << object.byte_start << L" (relative to dataOffset "
        << sf.data_offset << L")\n"
        << L"  byteSize       : " << object.byte_size << L"\n"
        << L"  modified       : " << (object.modified != 0 ? L"yes" : L"no") << L"\n"
        << L"  decoded        : " << (object.decoded != 0 ? L"yes" : L"no") << L"\n\n";
    if (object.decoded == 0) {
        out << L"The object could not be decoded; see the Fields tab for the error text.\n";
    } else {
        out << L"Use the Fields tab for the decoded TypeTree value dump, the TypeTree tab for the "
               L"field layout, and the Hex tab for raw bytes.\n";
    }
    return out.str();
}


std::wstring Workspace::FormatObjectFields(uint32_t bundleId, uint32_t fileIndex,
                                           uint32_t objectIndex) const {
    ua_context* context = ContextFor(bundleId);
    if (context == nullptr) {
        return L"Bundle is no longer loaded.";
    }
    ua_object_info object = {};
    const ua_status objectStatus =
        ua_serialized_file_get_object(context, fileIndex, objectIndex, &object);
    if (objectStatus != UA_STATUS_OK) {
        return L"ua_serialized_file_get_object failed: " + ApiError(context, objectStatus);
    }
    if (object.decoded == 0) {
        return L"This object has no decoded TypeTree value. Raw bytes remain available in the Hex tab.";
    }
    char* dump = nullptr;
    const ua_status status = ua_object_dump(context, fileIndex, object.path_id, 256, &dump);
    if (status != UA_STATUS_OK) {
        return L"ua_object_dump failed: " + ApiError(context, status);
    }
    const std::wstring result = Utf8ToWide(dump != nullptr ? dump : "");
    if (dump != nullptr) {
        ua_free(dump);
    }
    return result.empty() ? L"(decoded object contains no printable fields)" : result;
}

std::wstring Workspace::FormatObjectHex(uint32_t bundleId, uint32_t fileIndex,
                                        uint32_t objectIndex, size_t maxBytes) const {
    ua_context* context = ContextFor(bundleId);
    if (context == nullptr) {
        return L"Bundle is no longer loaded.";
    }
    ua_object_info object = {};
    const ua_status objectStatus =
        ua_serialized_file_get_object(context, fileIndex, objectIndex, &object);
    if (objectStatus != UA_STATUS_OK) {
        return L"ua_serialized_file_get_object failed: " + ApiError(context, objectStatus);
    }
    void* data = nullptr;
    size_t size = 0;
    const ua_status status =
        ua_object_read_raw(context, fileIndex, object.path_id, &data, &size);
    if (status != UA_STATUS_OK) {
        return L"ua_object_read_raw failed: " + ApiError(context, status);
    }
    std::wostringstream out;
    out << L"Object [" << objectIndex << L"] pathID=" << object.path_id << L" class="
        << Utf8ToWide(object.class_name) << L"\n"
        << L"Raw bytes: " << size << L" bytes";
    if (size > maxBytes) {
        out << L" (showing first " << maxBytes << L" bytes)";
    }
    out << L"\n\n" << FormatHexDump(static_cast<const uint8_t*>(data), size, maxBytes);
    if (data != nullptr) {
        ua_free(data);
    }
    return out.str();
}

std::wstring Workspace::FormatObjectTypeTree(uint32_t bundleId, uint32_t fileIndex,
                                             uint32_t objectIndex) const {
    ua_context* context = ContextFor(bundleId);
    if (context == nullptr) {
        return L"Bundle is no longer loaded.";
    }
    ua_object_info object = {};
    const ua_status status = ua_serialized_file_get_object(context, fileIndex, objectIndex, &object);
    if (status != UA_STATUS_OK) {
        return L"ua_serialized_file_get_object failed: " + ApiError(context, status);
    }
    return FormatTypeTree(bundleId, fileIndex, object.type_index);
}

}  // namespace uagui
