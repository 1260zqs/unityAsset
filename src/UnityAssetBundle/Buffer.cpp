#include "Buffer.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>

namespace unityasset {

namespace {

uint8_t* AllocateBytes(size_t count) {
    if (count == 0) {
        return nullptr;
    }
    if (count > std::numeric_limits<size_t>::max() / sizeof(uint8_t)) {
        throw std::bad_array_new_length();
    }
    return new uint8_t[count];
}

}  // namespace

Buffer::Buffer(size_t size) {
    if (size != 0) {
        data_ = AllocateBytes(size);
        size_ = size;
        capacity_ = size;
    }
}

Buffer::Buffer(const uint8_t* data, size_t size) {
    Assign(data, size);
}

Buffer::Buffer(const Buffer& other) {
    if (other.size_ != 0) {
        data_ = AllocateBytes(other.size_);
        size_ = other.size_;
        capacity_ = other.size_;
        std::memcpy(data_, other.data_, other.size_);
    }
}

Buffer& Buffer::operator=(const Buffer& other) {
    if (this != &other) {
        Buffer copy(other);
        Swap(copy);
    }
    return *this;
}

Buffer::Buffer(Buffer&& other) noexcept
    : data_(other.data_), size_(other.size_), capacity_(other.capacity_) {
    other.data_ = nullptr;
    other.size_ = 0;
    other.capacity_ = 0;
}

Buffer& Buffer::operator=(Buffer&& other) noexcept {
    if (this != &other) {
        delete[] data_;
        data_ = other.data_;
        size_ = other.size_;
        capacity_ = other.capacity_;
        other.data_ = nullptr;
        other.size_ = 0;
        other.capacity_ = 0;
    }
    return *this;
}

Buffer::~Buffer() {
    delete[] data_;
}

void Buffer::Grow(size_t newCapacity) {
    if (newCapacity <= capacity_) {
        return;
    }
    uint8_t* newData = AllocateBytes(newCapacity);
    if (size_ != 0) {
        std::memcpy(newData, data_, size_);
    }
    delete[] data_;
    data_ = newData;
    capacity_ = newCapacity;
}

void Buffer::EnsureAdditionalCapacity(size_t additional) {
    if (additional > std::numeric_limits<size_t>::max() - size_) {
        throw std::length_error("Buffer size overflow");
    }
    const size_t required = size_ + additional;
    if (required <= capacity_) {
        return;
    }
    size_t newCapacity = capacity_ == 0 ? 64 : capacity_;
    while (newCapacity < required) {
        if (newCapacity > std::numeric_limits<size_t>::max() / 2) {
            newCapacity = required;
            break;
        }
        newCapacity *= 2;
    }
    Grow(newCapacity);
}

void Buffer::Swap(Buffer& other) noexcept {
    std::swap(data_, other.data_);
    std::swap(size_, other.size_);
    std::swap(capacity_, other.capacity_);
}

void Buffer::Resize(size_t newSize) {
    if (newSize > capacity_) {
        Grow(newSize);
    }
    size_ = newSize;
}

void Buffer::ResizeZeroed(size_t newSize, uint8_t value) {
    const size_t oldSize = size_;
    Resize(newSize);
    if (newSize > oldSize) {
        std::memset(data_ + oldSize, value, newSize - oldSize);
    }
}

void Buffer::Reserve(size_t newCapacity) {
    if (newCapacity > capacity_) {
        Grow(newCapacity);
    }
}

void Buffer::Assign(const uint8_t* data, size_t size) {
    if (size == 0) {
        size_ = 0;
        return;
    }
    if (data == nullptr) {
        throw std::invalid_argument("Buffer::Assign with null data and non-zero size");
    }

    bool isSelfRange = false;
    size_t selfOffset = 0;
    if (data_ != nullptr && data >= data_ && data < data_ + size_) {
        selfOffset = static_cast<size_t>(data - data_);
        if (size > size_ - selfOffset) {
            throw std::out_of_range("Buffer::Assign self range exceeds current size");
        }
        isSelfRange = true;
    }

    if (size > capacity_) {
        Grow(size);
    }
    if (isSelfRange) {
        data = data_ + selfOffset;
    }
    std::memmove(data_, data, size);
    size_ = size;
}

void Buffer::Append(const void* data, size_t size) {
    if (size == 0) {
        return;
    }
    if (data == nullptr) {
        throw std::invalid_argument("Buffer::Append with null data and non-zero size");
    }

    const auto* bytes = static_cast<const uint8_t*>(data);
    bool isSelfRange = false;
    size_t selfOffset = 0;
    if (data_ != nullptr && bytes >= data_ && bytes < data_ + size_) {
        selfOffset = static_cast<size_t>(bytes - data_);
        if (size > size_ - selfOffset) {
            throw std::out_of_range("Buffer::Append self range exceeds current size");
        }
        isSelfRange = true;
    }

    EnsureAdditionalCapacity(size);
    if (isSelfRange) {
        bytes = data_ + selfOffset;
    }
    std::memcpy(data_ + size_, bytes, size);
    size_ += size;
}

void Buffer::Append(const Buffer& other) {
    Append(other.data_, other.size_);
}

void Buffer::AppendZeros(size_t count) {
    if (count == 0) {
        return;
    }
    EnsureAdditionalCapacity(count);
    std::memset(data_ + size_, 0, count);
    size_ += count;
}

void Buffer::AppendByte(uint8_t value) {
    EnsureAdditionalCapacity(1);
    data_[size_++] = value;
}

void Buffer::Fill(uint8_t value) noexcept {
    if (data_ != nullptr && size_ != 0) {
        std::memset(data_, value, size_);
    }
}

}  // namespace unityasset
