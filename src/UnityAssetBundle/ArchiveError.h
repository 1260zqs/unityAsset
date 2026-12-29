#pragma once

#include <filesystem>
#include <stdexcept>
#include <string>

namespace unityasset {

enum class ErrorKind {
    Io,
    Format,
    Unsupported,
    InvalidArgument,
    Internal,
};

class ArchiveError final : public std::runtime_error {
public:
    ArchiveError(ErrorKind kind, const std::string& message)
        : std::runtime_error(message), kind_(kind) {}

    [[nodiscard]] ErrorKind kind() const noexcept { return kind_; }

private:
    ErrorKind kind_;
};

[[noreturn]] inline void ThrowIoError(const std::string& message) {
    throw ArchiveError(ErrorKind::Io, message);
}

[[noreturn]] inline void ThrowFormatError(const std::string& message) {
    throw ArchiveError(ErrorKind::Format, message);
}

[[noreturn]] inline void ThrowUnsupportedError(const std::string& message) {
    throw ArchiveError(ErrorKind::Unsupported, message);
}

[[noreturn]] inline void ThrowInvalidArgumentError(const std::string& message) {
    throw ArchiveError(ErrorKind::InvalidArgument, message);
}

inline std::string PathToUtf8(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

}  // namespace unityasset
