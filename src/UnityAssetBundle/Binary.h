#pragma once

#include "ArchiveError.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace unityasset {

class ByteReader {
public:
    ByteReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    [[nodiscard]] size_t Remaining() const noexcept { return size_ - pos_; }
    [[nodiscard]] size_t Position() const noexcept { return pos_; }

    uint8_t U8() {
        Require(1);
        return data_[pos_++];
    }

    uint16_t U16BE() {
        Require(2);
        const uint16_t value =
            static_cast<uint16_t>((static_cast<uint16_t>(data_[pos_]) << 8) |
                                  static_cast<uint16_t>(data_[pos_ + 1]));
        pos_ += 2;
        return value;
    }

    uint32_t U32BE() {
        Require(4);
        const uint32_t value =
            (static_cast<uint32_t>(data_[pos_]) << 24) |
            (static_cast<uint32_t>(data_[pos_ + 1]) << 16) |
            (static_cast<uint32_t>(data_[pos_ + 2]) << 8) |
            static_cast<uint32_t>(data_[pos_ + 3]);
        pos_ += 4;
        return value;
    }

    uint64_t U64BE() {
        const uint64_t high = U32BE();
        const uint64_t low = U32BE();
        return (high << 32) | low;
    }

    void ReadBytes(void* destination, size_t size) {
        Require(size);
        if (size != 0) {
            std::memcpy(destination, data_ + pos_, size);
            pos_ += size;
        }
    }

    std::vector<uint8_t> ReadBytes(size_t size) {
        Require(size);
        std::vector<uint8_t> result(data_ + pos_, data_ + pos_ + size);
        pos_ += size;
        return result;
    }

    std::string ReadCString(size_t maxLength) {
        std::string result;
        result.reserve(std::min<size_t>(maxLength, Remaining()));
        while (pos_ < size_) {
            const uint8_t value = data_[pos_++];
            if (value == 0) {
                return result;
            }
            if (result.size() >= maxLength) {
                ThrowFormatError("NUL-terminated string exceeds the allowed length of " +
                                 std::to_string(maxLength) + " bytes");
            }
            result.push_back(static_cast<char>(value));
        }
        ThrowFormatError("unterminated string in archive metadata");
    }

private:
    void Require(size_t count) const {
        if (count > size_ - pos_) {
            ThrowFormatError("unexpected end of archive metadata");
        }
    }

    const uint8_t* data_;
    size_t size_;
    size_t pos_ = 0;
};

inline void AppendU16BE(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>(value >> 8));
    out.push_back(static_cast<uint8_t>(value));
}

inline void AppendU32BE(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>(value >> 24));
    out.push_back(static_cast<uint8_t>(value >> 16));
    out.push_back(static_cast<uint8_t>(value >> 8));
    out.push_back(static_cast<uint8_t>(value));
}

inline void AppendU64BE(std::vector<uint8_t>& out, uint64_t value) {
    AppendU32BE(out, static_cast<uint32_t>(value >> 32));
    AppendU32BE(out, static_cast<uint32_t>(value));
}

inline void AppendCString(std::vector<uint8_t>& out, const std::string& value) {
    out.insert(out.end(), value.begin(), value.end());
    out.push_back(0);
}

}  // namespace unityasset
