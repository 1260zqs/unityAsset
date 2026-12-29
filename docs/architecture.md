# Architecture

## Goals

1. Read AssetBundles produced for the branch's Unity version (initially
   Unity 2022.3.74f1).
2. Write bundles back: first losslessly, then after controlled edits.
3. Keep every format decision traceable to Unity Editor code or a test.
4. Ship the parser as a self-contained Windows x64 DLL with a stable C ABI.
5. Exercise the DLL through a separate console executable.

## Non-goals for this branch

- Reading bundles from arbitrary other Unity versions.
- Supporting game-specific encryption or modified bundle formats unless they
  are explicitly brought into scope.
- Depending on AssetStudio, AssetsTools.NET, UnityPy or similar AssetBundle
  parsers.

## Layering

```text
+--------------------------------------------------------------+
| CLI (unityasset-cli.exe)                                     |
+------------------------------+-------------------------------+
| C API (include/unityasset/unityasset.h)                      |
+------------------------------+-------------------------------+
| Session / diagnostics (ua_context)                           |
|   ArchiveStorageReader  <->  ArchiveStorageCreator           |
|     |  ArchiveStorageHeader (Header/BlocksInfo/Node)         |
|     |  Compression (Lz4Decompressor / LzmaDecompressor)     |
|     v                                                        |
|   SerializedFile (planned) -> TypeSystem -> Assets           |
+--------------------------------------------------------------+
| File / memory sources                                        |
+--------------------------------------------------------------+
```

### Bundle layer (implemented)

- `ArchiveStorageHeader` owns the recovered structures (`Header`,
  `BlocksInfo`, `StorageBlock`, `DirectoryInfo`, `Node`) and the pure sizing
  helpers (`GetHeaderSize`, `GetBlocksInfoOffset`, `GetDataOffset`,
  `GetBlocksInfoSize`, `GetDirectoryInfoSize`) plus serializers for the
  fields.
- `ArchiveStorageReader` opens the source file, parses header/blocks/directory,
  validates ranges, and provides `ReadBlock` and `ReadNode`.
- `ArchiveStorageCreator` writes a parsed archive back:
  - `WritePreserved`: original header, stored blocks info, data bytes and
    inter-region bytes in original order.
  - `RepackUncompressed`: rebuilt uncompressed blocks info and raw blocks.
- `Compression` provides `Lz4Decompressor::DecompressMemory` (own raw LZ4
  block decoder) and `LzmaDecompressor::DecompressMemory` (public-domain LZMA
  SDK decoder in `third_party/lzma/`).

### SerializedFile layer (planned)

Owns the serialized-file metadata: header, type table, object table,
externals, reference types, user information and AssetBundle metadata, plus
type-tree blobs where present. It exposes object ranges without interpreting
class layouts. Extracted nodes from the current corpus show serialized-file
metadata is present in the non-resource nodes.

### TypeSystem layer (planned)

Turns type-tree metadata into field layouts and reads serialized values with
alignment rules. For bundles with stripped type trees, version-specific class
schemas provide the layout.

### Assets layer (planned)

Maps typed objects to useful models (`TextAsset`, `Texture2D`, `Mesh`, etc.).
Raw object bytes always remain available so an unsupported class can still be
inspected, copied or retained unchanged.

### VFS layer (planned)

Presents archive nodes and external files as one path space. Serialized files
reference streamed resource data (`.resS`, `.resource`) by path and range.

## DLL boundary and ownership

- Language: C++20, compiled as `UnityAssetBundle.dll`.
- Public surface: `extern "C"` functions in
  `include/unityasset/unityasset.h`.
- No STL types, exceptions or C++ objects cross the DLL boundary.
- Paths are UTF-8 at the API boundary and converted to `std::filesystem::path`
  (UTF-16 on Windows) internally.
- All entry points catch exceptions and convert them to `ua_status` values.
- **No smart pointers** (ADR 0003). `struct ua_context` owns a raw
  `ArchiveStorageReader* bundle`, created with `new` and released with
  `delete` in open/close/destroy paths. Buffers and models use value types.
- Internal names follow Unity Editor names when they map directly (ADR 0002):
  `ArchiveStorageHeader`, `ArchiveStorageReader`, `ArchiveStorageCreator`,
  `BlocksInfo`, `DirectoryInfo`, `StorageBlock`, `Node`, `Lz4Decompressor`,
  `LzmaDecompressor`.

## Read pipeline

```text
file -> ArchiveStorageReader
          ReadHeader (header fields, blocks-info decompression)
          ReadBlocksAndDirectory (block table, node table, validation)
          ReadBlock (none / LZ4 / LZ4HC / LZMA; streamed LZMA as full block)
          ReadNode (slice uncompressed block stream)
```

Validation is strict and happens before allocation where possible: count and
size safety limits, compressed data bounds, node ranges, and exact decompressed
sizes.

## Write-back pipeline

Write-back has three levels, each with its own test bar:

1. **Byte-preserving write** — `WritePreserved` reparses the header, copies
   original padding and stored regions. On tested bundles the output SHA-256
   equals the source.
2. **Unchanged repack** — `RepackUncompressed` rebuilds blocks info and writes
   raw blocks. Re-reading the output yields byte-identical nodes.
3. **Edited rewrite** — later: modify a parsed object or node, re-serialize
   changed objects, rebuild affected nodes/blocks, and load in Unity to
   verify.

Both current writers produce `<output>.tmp` and replace the destination. When
input and output are the same file, the reader closes its input handle after
the temporary file is complete and reopens it after replacement.

## Source layout

```text
include/unityasset/unityasset.h              public C ABI
src/UnityAssetBundle/
  ArchiveError.h                             error kinds -> status mapping
  Binary.h                                   big-endian reader/writer helpers
  ArchiveStorageHeader.{h,cpp}               structures + sizing/serialization
  ArchiveStorageReader.{h,cpp}               parse/decompress/extract
  ArchiveStorageCreator.{h,cpp}              preserved + repacked writers
  Compression.{h,cpp}                        LZ4 + LZMA decompressor wrappers
  dllmain.cpp
  unityasset.cpp                             C ABI facade
src/UnityAssetBundle.Cli/main.cpp            console driver
third_party/lzma/                            LZMA SDK decoder (public domain)
tests/                                       smoke + real-bundle round-trip scripts
docs/                                        architecture, roadmap, formats, evidence
```
