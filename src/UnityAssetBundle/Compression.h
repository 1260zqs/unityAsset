#pragma once

#include "ArchiveStorageHeader.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace unityasset {

// Mirrors the IDecompressor implementations in
// Runtime/Utilities/Compression. Methods are static because no heap object
// or smart pointer is needed to run the fixed algorithms.
class Lz4Decompressor {
public:
    // Lz4Decompressor::DecompressMemory @ 0x14100e960.
    // Source and destination sizes are in/out values; destinationSize becomes
    // the produced byte count.
    static bool DecompressMemory(const void* source, uint64_t& sourceSize,
                                 void* destination, uint64_t& destinationSize);
};

class LzmaDecompressor {
public:
    // LzmaDecompressor::DecompressMemory @ 0x14100e9e0.
    // The block starts with five LZMA property bytes followed by the raw
    // LZMA stream; sourceSize is advanced by five on success.
    static bool DecompressMemory(const void* source, uint64_t& sourceSize,
                                 void* destination, uint64_t& destinationSize);
};

// Decompresses archive data according to Unity's CompressionType values.
// Throws ArchiveError on malformed or unsupported input.
std::vector<uint8_t> DecompressArchiveData(CompressionType type, const uint8_t* source,
                                           size_t sourceSize, uint64_t uncompressedSize,
                                           const char* what);

}  // namespace unityasset
