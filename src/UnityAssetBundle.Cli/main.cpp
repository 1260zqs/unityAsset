#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "unityasset/unityasset.h"

#include <Windows.h>

#include <iostream>
#include <string>
#include <string_view>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitInternal = 1;
constexpr int kExitUsage = 2;
constexpr int kExitIoError = 3;
constexpr int kExitNotImplemented = 4;
constexpr int kExitFormatError = 5;

void print_usage(std::ostream& out) {
    out << "Usage:\n"
           "  unityasset-cli version\n"
           "  unityasset-cli inspect <bundle-path>\n"
           "  unityasset-cli help\n"
           "\n"
           "Commands:\n"
           "  version   Print the UnityAssetBundle library version.\n"
           "  inspect   Validate that a bundle can be opened. Format parsing is\n"
           "            not implemented yet; existing files report not implemented.\n"
           "  help      Show this help text.\n";
}

std::string wide_to_utf8(const wchar_t* text) {
    if (text == nullptr) {
        return std::string();
    }

    const int size = WideCharToMultiByte(
        CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        return std::string();
    }

    std::string result(static_cast<std::size_t>(size), '\0');
    if (WideCharToMultiByte(
            CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, result.data(), size,
            nullptr, nullptr) <= 0) {
        return std::string();
    }

    result.pop_back();
    return result;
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
    const ua_status create_status = ua_context_create(&context);
    if (create_status != UA_STATUS_OK) {
        std::cerr << "inspect: " << ua_status_message(create_status) << '\n';
        return status_to_exit_code(create_status);
    }

    const ua_status open_status = ua_bundle_open(context, path.c_str());
    int exit_code = kExitOk;
    if (open_status != UA_STATUS_OK) {
        const char* error = ua_context_last_error(context);
        std::cerr << "inspect: "
                  << (error != nullptr && *error != '\0'
                          ? error
                          : ua_status_message(open_status))
                  << '\n';
        exit_code = status_to_exit_code(open_status);
    } else {
        std::cout << "opened bundle: " << path << '\n';
        ua_bundle_close(context);
    }

    ua_context_destroy(context);
    return exit_code;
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

    std::cerr << "unknown command\n";
    print_usage(std::cerr);
    return kExitUsage;
}
