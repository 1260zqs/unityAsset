#include "Compression.h"

#include "ArchiveError.h"
#include "LzmaDec.h"

#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>

namespace unityasset {

namespace {

constexpr uint64_t kLz4LegacyLimit = 0x7FFFFFFFull;

void* LzmaAlloc(ISzAllocPtr allocator, size_t size) {
    (void)allocator;
    return std::malloc(size);
}

void LzmaFree(ISzAllocPtr allocator, void* address) {
    (void)allocator;
    std::free(address);
}

const ISzAlloc kLzmaAllocator = {&LzmaAlloc, &LzmaFree};

bool Lz4DecompressBlock(const uint8_t* source, size_t sourceSize, uint8_t* destination,
                        size_t destinationCapacity, size_t& produced) {
    size_t inputPos = 0;
    size_t outputPos = 0;

    if (sourceSize == 0) {
        return false;
    }

    while (inputPos < sourceSize) {
        const uint8_t token = source[inputPos++];

        size_t literalLength = static_cast<size_t>(token >> 4);
        if (literalLength == 15) {
            uint8_t extension = 0;
            do {
                if (inputPos >= sourceSize) {
                    return false;
                }
                extension = source[inputPos++];
                if (literalLength > destinationCapacity - outputPos ||
                    static_cast<size_t>(extension) > destinationCapacity - outputPos - literalLength) {
                    return false;
                }
                literalLength += static_cast<size_t>(extension);
            } while (extension == 255);
        }

        if (literalLength > destinationCapacity - outputPos ||
            literalLength > sourceSize - inputPos) {
            return false;
        }
        if (literalLength != 0) {
            std::memcpy(destination + outputPos, source + inputPos, literalLength);
            inputPos += literalLength;
            outputPos += literalLength;
        }

        if (inputPos == sourceSize) {
            break;
        }

        if (sourceSize - inputPos < 2) {
            return false;
        }
        const size_t matchOffset =
            static_cast<size_t>(source[inputPos]) |
            (static_cast<size_t>(source[inputPos + 1]) << 8);
        inputPos += 2;
        if (matchOffset == 0 || matchOffset > outputPos) {
            return false;
        }

        size_t matchLength = static_cast<size_t>(token & 0x0F) + 4;
        if ((token & 0x0F) == 15) {
            uint8_t extension = 0;
            do {
                if (inputPos >= sourceSize) {
                    return false;
                }
                extension = source[inputPos++];
                if (matchLength > destinationCapacity - outputPos ||
                    static_cast<size_t>(extension) > destinationCapacity - outputPos - matchLength) {
                    return false;
                }
                matchLength += static_cast<size_t>(extension);
            } while (extension == 255);
        }

        if (matchLength > destinationCapacity - outputPos) {
            return false;
        }

        size_t copyFrom = outputPos - matchOffset;
        for (size_t i = 0; i < matchLength; ++i) {
            destination[outputPos + i] = destination[copyFrom + i];
        }
        outputPos += matchLength;
    }

    produced = outputPos;
    return true;
}

}  // namespace

bool Lz4Decompressor::DecompressMemory(const void* source, uint64_t& sourceSize,
                                       void* destination, uint64_t& destinationSize) {
    if (sourceSize >= kLz4LegacyLimit || destinationSize >= kLz4LegacyLimit) {
        return false;
    }
    if ((source == nullptr && sourceSize != 0) || (destination == nullptr && destinationSize != 0)) {
        return false;
    }

    size_t produced = 0;
    const bool ok = Lz4DecompressBlock(
        static_cast<const uint8_t*>(source), static_cast<size_t>(sourceSize),
        static_cast<uint8_t*>(destination), static_cast<size_t>(destinationSize), produced);
    destinationSize = static_cast<uint64_t>(produced);
    return ok;
}

bool LzmaDecompressor::DecompressMemory(const void* source, uint64_t& sourceSize,
                                        void* destination, uint64_t& destinationSize) {
    if (source == nullptr || destination == nullptr || sourceSize < LZMA_PROPS_SIZE) {
        return false;
    }

    const Byte* input = static_cast<const Byte*>(source);
    SizeT inputLength = static_cast<SizeT>(sourceSize - LZMA_PROPS_SIZE);
    SizeT outputLength = static_cast<SizeT>(destinationSize);
    ELzmaStatus status = LZMA_STATUS_NOT_SPECIFIED;

    // Mirrors LzmaDecompressor::DecompressMemory @ 0x14100e9e0: the first five
    // bytes are the LZMA properties; the stream is decoded in one call with
    // finishMode = LZMA_FINISH_ANY (0). Callers validate the output length.
    const SRes result = LzmaDecode(
        static_cast<Byte*>(destination), &outputLength, input + LZMA_PROPS_SIZE, &inputLength,
        input, LZMA_PROPS_SIZE, LZMA_FINISH_ANY, &status, &kLzmaAllocator);
    if (result != SZ_OK) {
        return false;
    }

    sourceSize = static_cast<uint64_t>(inputLength) + LZMA_PROPS_SIZE;
    destinationSize = static_cast<uint64_t>(outputLength);
    return true;
}

void DecompressArchiveData(CompressionType type, const uint8_t* source, uint64_t sourceSize,
                           void* destination, uint64_t destinationSize, const char* what) {
    const std::string label = what != nullptr ? what : "archive data";

    if (type == CompressionType::None) {
        if (sourceSize != destinationSize) {
            ThrowFormatError(label + ": uncompressed size mismatch (" +
                             std::to_string(sourceSize) + " stored, " +
                             std::to_string(destinationSize) + " declared)");
        }
        if (destinationSize != 0) {
            if (source == nullptr || destination == nullptr) {
                ThrowFormatError(label + ": null buffer passed for uncompressed data");
            }
            std::memcpy(destination, source, static_cast<size_t>(destinationSize));
        }
        return;
    }

    if (destinationSize >= kLz4LegacyLimit) {
        ThrowFormatError(label + ": uncompressed size " + std::to_string(destinationSize) +
                         " is too large for the decompressor");
    }
    if ((source == nullptr && sourceSize != 0) ||
        (destination == nullptr && destinationSize != 0)) {
        ThrowFormatError(label + ": null buffer passed to decompressor");
    }

    uint64_t inSize = sourceSize;
    uint64_t outSize = destinationSize;
    bool ok = false;

    switch (type) {
        case CompressionType::Lzma:
            ok = LzmaDecompressor::DecompressMemory(source, inSize, destination, outSize);
            break;
        case CompressionType::Lz4:
        case CompressionType::Lz4Hc:
            ok = Lz4Decompressor::DecompressMemory(source, inSize, destination, outSize);
            break;
        default:
            ThrowUnsupportedError(label + ": unsupported compression type " +
                                  std::to_string(static_cast<uint32_t>(type)));
    }

    if (!ok) {
        ThrowFormatError(label + ": " + CompressionTypeName(type) + " decompression failed");
    }
    if (outSize != destinationSize) {
        ThrowFormatError(label + ": decompressed " + std::to_string(outSize) +
                         " bytes, expected " + std::to_string(destinationSize));
    }
}

}  // namespace unityasset
