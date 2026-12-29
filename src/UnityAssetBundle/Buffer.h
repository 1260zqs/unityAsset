#pragma once

#include <cstddef>
#include <cstdint>

namespace unityasset {

// Owns a resizable byte buffer with explicit storage management:
//   uint8_t* data_, size_t size_, size_t capacity_.
// This mirrors the role Unity gives its internal growable byte container
// (observed as core::vector<char, 0> in the decompilation). It is not used as
// a cross-function memory view; callers pass uint8_t* / const uint8_t* plus a
// length for non-owning parameters.
class Buffer {
public:
    Buffer() noexcept = default;
    explicit Buffer(size_t size);
    Buffer(const uint8_t* data, size_t size);

    Buffer(const Buffer& other);
    Buffer& operator=(const Buffer& other);
    Buffer(Buffer&& other) noexcept;
    Buffer& operator=(Buffer&& other) noexcept;
    ~Buffer();

    [[nodiscard]] const uint8_t* Data() const noexcept { return data_; }
    [[nodiscard]] uint8_t* Data() noexcept { return data_; }
    [[nodiscard]] size_t Size() const noexcept { return size_; }
    [[nodiscard]] size_t Capacity() const noexcept { return capacity_; }
    [[nodiscard]] bool Empty() const noexcept { return size_ == 0; }

    void Clear() noexcept { size_ = 0; }

    // Resize keeping existing bytes. Newly exposed bytes are uninitialized.
    void Resize(size_t newSize);
    // Resize keeping existing bytes; new bytes are filled with `value`.
    void ResizeZeroed(size_t newSize, uint8_t value = 0);
    void Reserve(size_t newCapacity);

    void Assign(const uint8_t* data, size_t size);
    void Append(const void* data, size_t size);
    void Append(const Buffer& other);
    void AppendZeros(size_t count);
    void AppendByte(uint8_t value);
    void Fill(uint8_t value) noexcept;

    uint8_t& operator[](size_t index) noexcept { return data_[index]; }
    const uint8_t& operator[](size_t index) const noexcept { return data_[index]; }

private:
    void Grow(size_t newCapacity);
    void EnsureAdditionalCapacity(size_t additional);
    void Swap(Buffer& other) noexcept;

    uint8_t* data_ = nullptr;
    size_t size_ = 0;
    size_t capacity_ = 0;
};

}  // namespace unityasset
