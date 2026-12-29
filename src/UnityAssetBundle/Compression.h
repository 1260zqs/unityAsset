#pragma once

#include "ArchiveStorageHeader.h"

#include <cstdint>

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

// Decompresses archive data into a caller-provided buffer, following Unity's
// IDecompressor::DecompressMemory convention (raw pointers + lengths).
// Throws ArchiveError on malformed or unsupported input.
void DecompressArchiveData(CompressionType type, const uint8_t* source, uint64_t sourceSize,
                           void* destination, uint64_t destinationSize, const char* what);

}  // namespace unityasset
