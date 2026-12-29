#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "unityasset/unityasset.h"

#include <Windows.h>

#include <new>
#include <string>
#include <system_error>
#include <utility>

struct ua_context {
    std::string last_error;
    bool bundle_open = false;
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

    const int size = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, nullptr, 0);
    if (size <= 0) {
        return std::wstring();
    }

    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    if (MultiByteToWideChar(
            CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, wide.data(), size) <= 0) {
        return std::wstring();
    }

    // MultiByteToWideChar includes the terminating NUL in the count.
    wide.pop_back();
    return wide;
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

    try {
        context->bundle_open = false;
        clear_error(context);

        const std::wstring wide_path = utf8_to_wide(utf8_path);
        if (wide_path.empty()) {
            set_error(context, "bundle path is not valid UTF-8");
            return UA_STATUS_INVALID_ARGUMENT;
        }

        const DWORD attributes = GetFileAttributesW(wide_path.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            const DWORD error = GetLastError();
            set_error(
                context,
                std::string("cannot open bundle '") + utf8_path + "': " +
                    std::system_category().message(static_cast<int>(error)));
            return UA_STATUS_IO_ERROR;
        }
        if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            set_error(
                context,
                std::string("cannot open bundle '") + utf8_path +
                    "': path is a directory");
            return UA_STATUS_IO_ERROR;
        }

        set_error(
            context,
            "bundle parsing is not implemented yet (container reader is "
            "scheduled for Milestone 1)");
        return UA_STATUS_NOT_IMPLEMENTED;
    } catch (const std::bad_alloc&) {
        set_error(context, "out of memory while opening bundle");
        return UA_STATUS_OUT_OF_MEMORY;
    } catch (...) {
        set_error(context, "unexpected error while opening bundle");
        return UA_STATUS_INTERNAL_ERROR;
    }
}

UA_API void ua_bundle_close(ua_context* context) {
    if (context == nullptr) {
        return;
    }
    context->bundle_open = false;
    clear_error(context);
}

}  // extern "C"
