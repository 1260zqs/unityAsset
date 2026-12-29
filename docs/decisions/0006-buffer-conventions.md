# ADR 0006: Byte buffers follow Unity's pointer + length convention

- **Status:** Accepted
- **Date:** 2026-12-29

## Context

The first implementation stored and passed owned byte data with
`std::vector<uint8_t>`. The project owner rejected using
`std::vector<uint8_t>` as a buffer. Inspection of the Unity 2022.3.74f1
decompilation shows that Unity separates ownership from parameter passing:

- Non-owning memory parameters are raw pointers plus lengths:
  - `FileAccessor::Read(UInt64 size, void* dst, UInt64* bytesRead, FileReadFlags)`
    @ `0x141026660`
  - `ArchiveStorageReader::Read(FileSize from, UInt64 size, void* dst,
    UInt64* read, FileReadFlags)` @ `0x141013d00`
  - `SerializedFile::GetHeaderInfoFromData(UInt8* data, UInt64 size, ...)`
    @ `0x141293c00`
  - `SerializedFile::ReadMetadata(..., const UInt8* metadata,
    UInt64 metadataSize, UInt64 fileSize)` @ `0x141289e10`
  - `Lz4Decompressor::DecompressMemory` / `LzmaDecompressor::DecompressMemory`
    take `const void*` + `UInt64*` input size and `void*` + `UInt64*` output
    size
  - `CachedWriter::Write(const void* data, UInt64 size)` @ `0x140ed2040`
  - `MemoryFile::CreateFileSystemEntry(..., void* data, UInt64 size, ...)`
- Owned growable byte storage uses Unity's own `core::vector<char, 0>`
  (for example the `SerializedFile::ObjectData` buffer at offset +8 in
  `SerializedFile::ExtractObjectData` @ `0x141292740`, and the metadata
  buffer in `SerializedFile::ReadHeader` @ `0x141297c60`).
- Serialization writers (`ArchiveStorageHeader::WriteHeader`,
  `WriteBlocksInfo`, `WriteDirectoryInfo`) write into a `FileAccessor`
  instead of building a byte vector.

## Decision

1. Introduce `unityasset::Buffer` (`Buffer.h/.cpp`) as the only owned
   growable byte buffer:
   - Fields: `uint8_t* data_`, `size_t size_`, `size_t capacity_`.
   - `new[]` / `delete[]`; no smart pointers.
   - Deep-copy copy constructor/assignment, `noexcept` move
     constructor/assignment, explicit `Clear`, `Resize`, `ResizeZeroed`,
     `Reserve`, `Assign`, `Append`, `AppendZeros`, `AppendByte`, `Fill`.
2. Do not use `std::vector<uint8_t>` anywhere in `src/` or `include/`.
   `std::vector` remains only for collections of objects (nodes, blocks,
   SerializedFiles, ObjectValue children, type nodes, path steps, ...).
3. Non-owning parameters use raw pointer + length, matching Unity:
   - `DecompressArchiveData(type, const uint8_t* source, uint64_t sourceSize,
     void* destination, uint64_t destinationSize, what)`.
   - `SerializedFile::Parse(const uint8_t* data, size_t size, ...)`.
   - `NodeOverride { uint32_t nodeIndex; const uint8_t* data; uint64_t size; }`.
   - Low-level readers fill caller-owned `Buffer::Data()` via `Data()/Size()`.
4. Functions that create and return owned data return `Buffer` by value
   (`ReadNode`, `ReadBlock` reference to cache, `Serialize`,
   `EncodeObject`, `ReadFileRange`). Fields that own raw byte data use
   `Buffer` (`ObjectData::bytes`, `ObjectValue::primitiveBytes/stringBytes`,
   metadata prefix/suffix/padding, header padding, block cache, blobs).
5. Serialization helpers append into `Buffer&` or raw stream/output helpers;
   they never take `std::vector<uint8_t>`.
6. The C ABI continues to use raw pointers and lengths; no STL type crosses
   the DLL boundary.

## Consequences

- The DLL contains no `std::vector<uint8_t>`; `rg "std::vector<uint8_t>" src
  include` returns nothing.
- Callers must keep raw-pointer inputs alive across the call. Where
  `NodeOverride` stores pointers into a `std::vector<Buffer>` of rebuilt
  files, all buffers are built before pointers are taken and the vector is
  reserved up front so it does not reallocate.
- `Buffer::Data()` is invalidated only by operations that grow or destroy
  the buffer.
- All existing behaviour is unchanged: Debug/Release builds and the smoke,
  round-trip and object-edit test scripts pass.
