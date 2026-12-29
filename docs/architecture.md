# Architecture

## Goals

1. Read AssetBundles produced for the branch's Unity version (initially
   Unity 2022.3.74f1).
2. Store object info, decode objects, edit fields directly and write the
   bundle back.
3. Keep every format decision traceable to Unity Editor code or a test.
4. Ship as a Windows x64 DLL with a C ABI, exercised by a console executable.

## Non-goals for this branch

- Reading bundles from arbitrary other Unity versions.
- Game-specific encryption or modified formats unless brought into scope.
- Depending on AssetStudio, AssetsTools.NET, UnityPy or similar AssetBundle
  parsers.

## Layering

```text
+--------------------------------------------------------------------+
| CLI (unityasset-cli.exe)   files/objects/get/dump/set/...          |
+----------------------------------+---------------------------------+
| C API (include/unityasset/unityasset.h)                            |
+----------------------------------+---------------------------------+
| ua_context -> AssetBundle (top-level loaded bundle, fixed name)    |
|   ArchiveStorageReader / ArchiveStorageCreator (UnityFS container) |
|   SerializedFile[]                                                 |
|     ObjectInfo (pathID, byteStart, byteSize, typeID)               |
|     ObjectData (raw bytes + decoded ObjectValue tree + dirty)      |
|     SerializedType[] -> TypeTreeNode trees                         |
|   ObjectValue + TypeTree generic reader/writer + field paths       |
|   version data: 2022.3.74f1 CommonStringTable buffer               |
+--------------------------------------------------------------------+
| File sources + compression (LZ4, LZMA)                             |
+--------------------------------------------------------------------+
```

### `AssetBundle` (implemented)

The top-level class is named `AssetBundle` by project decision and is not
renamed. It owns:

- `ArchiveStorageReader* archive_` (raw pointer created with `new` in `Load`,
  deleted in the destructor and on load failure)
- `std::vector<SerializedFile> serializedFiles_`

Serialized Unity class names (`"AssetBundle"`, `"AudioClip"`, `"Sprite"`, ...)
are strings on objects, taken from the TypeTree root node. There is no second
C++ class named `AssetBundle`.

`AssetBundle::Load` opens the archive, skips resource nodes (`.resS`,
`.resource`, `.assets`), extracts other nodes and parses them with
`SerializedFile::Parse`.

`AssetBundle::WriteRepacked` applies pending edits (see below).
`AssetBundle::WritePreserved` writes the original archive and refuses when
edits are pending.

### Archive layer (implemented)

- `ArchiveStorageHeader`: `Header`, `BlocksInfo`, `StorageBlock`,
  `DirectoryInfo`, `Node`; header/blocks-info/directory sizing and
  serialization.
- `ArchiveStorageReader`: header parse, blocks-info decompression, block/node
  reads, validation and safety limits.
- `ArchiveStorageCreator`: preserved writer; uncompressed repack with optional
  node replacements (`NodeOverride`).
- `Compression`: own raw LZ4 block decoder and the public-domain LZMA SDK
  decoder wrapped as `Lz4Decompressor` / `LzmaDecompressor`.

### SerializedFile layer (implemented for v22)

- `SerializedFile` holds header fields, metadata prefix/suffix raw slices,
  `SerializedType` list (own and reference types), scripts, external
  `FileIdentifier` list, user info, and `ObjectData` list.
- `SerializedFile::ObjectInfo` stores path ID, byteStart relative to the data
  offset, byteSize and type index.
- `SerializedFile::Parse` verifies layout, extracts object bytes, and decodes
  each object through its TypeTree. Decode failure is recorded per object
  (`decoded=false`, `decodeError`) without losing raw bytes.
- `SerializedFile::Serialize` regenerates the data section and object table
  (see write-back below).

### TypeSystem layer (implemented)

- `TypeTreeNode` mirrors the 32-byte serialized node (version, level,
  typeFlags, string offsets, byteSize, index, metaFlag, refTypeHash) plus
  resolved `type`/`name` strings and children.
- String offsets with bit `0x80000000` resolve against the embedded
  2022.3.74f1 `CommonStringTable` buffer; others resolve in the local TypeTree
  string buffer.
- `ObjectValue` is a generic tree (`Primitive`, `String`, `Array`, `Struct`)
  with original raw bytes kept for primitives and strings.
- Generic encode/decode handles primitives, strings, array-like nodes
  (`typeFlags & 1`), containers with an `Array` child (`vector`, `map`, ...),
  structs, PPtrs and `TypelessData`, including 4-byte alignment from
  `metaFlag & 0x4000`.
- Field paths (`m_Name`, `m_Container[0].first`, ...) resolve against the
  TypeTree and value tree. Primitive and string leaves can be read, formatted
  and edited. Arrays/structs can be traversed but not resized.

### VFS / typed asset exports (planned)

Resource nodes are preserved in the archive but not yet decoded.
`StreamedResource`/`StreamData` fields are visible as string + offset + size;
typed texture/audio/mesh exports and stream resolution are future work.

## Ownership and naming rules

- No smart pointers (ADR 0003). `ua_context` owns `AssetBundle*` with raw
  pointer `new`/`delete`; `AssetBundle` owns `ArchiveStorageReader*` with raw
  pointer `new`/`delete`. All other ownership is by value (`Buffer`,
  `std::vector` for element lists, `std::string`, structs).
- Byte buffers follow Unity's pointer + length convention (ADR 0006):
  - Owned growable bytes live in `unityasset::Buffer` (`uint8_t* data_`,
    `size_t size_`, `size_t capacity_`; `new[]`/`delete[]`; no
    `std::vector<uint8_t>`).
  - Non-owning memory parameters are raw pointer + length (for example
    `DecompressArchiveData(type, const uint8_t* src, uint64_t srcSize,
    void* dst, uint64_t dstSize, ...)`,
    `SerializedFile::Parse(const uint8_t* data, size_t size, ...)`,
    `NodeOverride { nodeIndex, const uint8_t* data, uint64_t size }`).
  - Serialization helpers append to `Buffer&` or stream via an output helper;
    no `std::vector<uint8_t>` is used anywhere in `src/` or `include/`.
- Internal names follow Unity Editor names when they map directly (ADR 0002).
- Strings returned through the C ABI are allocated with `malloc`, owned by the
  caller, and released with `ua_free`.
- No STL types or exceptions cross the C ABI boundary.

## Read pipeline

```text
AssetBundle::Load
  -> ArchiveStorageReader::Initialize -> ReadHeader / ReadBlocksAndDirectory
  -> for each non-resource node:
       ReadNode -> SerializedFile::Parse
         -> metadata parse -> SerializedType/TypeTree, ObjectInfo table
         -> extract object bytes
         -> DecodeAllObjects -> ObjectValue trees
```

## Write-back pipeline

```text
SetField(pathID, field, value)
  -> resolve field via TypeTree + ObjectValue
  -> update primitive bytes or mark string dirty
  -> mark object dirty

AssetBundle::WriteRepacked(output)
  -> for each dirty SerializedFile:
       SerializedFile::Serialize
         -> encode dirty objects, keep raw bytes for others
         -> data section: objects in map order, align8 before each
         -> update ObjectInfo.byteStart/byteSize
         -> metadata = prefix + object table + suffix
         -> dataOffset = align16(48 + metadataSize); update header
  -> ArchiveStorageCreator::RepackUncompressed(output, overrides)
       -> pack nodes in directory order (replacements or original bytes)
       -> rebuild directory offsets/sizes, uncompressed blocks (<= 64 MiB)
       -> write <output>.tmp and replace destination (input == output allowed)
```

`UA_WRITE_PRESERVE` (`rewrite`) remains a byte-preserving copy and is rejected
while edits are pending. `UA_WRITE_REPACK` applies edits and writes an
uncompressed container.

## Source layout

```text
include/unityasset/unityasset.h              public C ABI
src/UnityAssetBundle/
  ArchiveError.h                             error kinds -> status mapping
  Buffer.{h,cpp}                             owned byte buffer (raw ptr/size/capacity)
  Binary.h                                   big-endian container helpers
  ArchiveStorageHeader.{h,cpp}               UnityFS structures + serializers
  ArchiveStorageReader.{h,cpp}               UnityFS parse/decompress/extract
  ArchiveStorageCreator.{h,cpp}              preserved + repack (+overrides)
  Compression.{h,cpp}                        LZ4 + LZMA decompressor wrappers
  SerializedFile.{h,cpp}                     v22 metadata, TypeTrees, objects,
                                             generic values, field edit/serialize
  AssetBundle.{h,cpp}                        top-level AssetBundle class
  VersionData.h/.cpp, VersionData_CommonStrings.inc   common string table
  dllmain.cpp
  unityasset.cpp                             C ABI facade
src/UnityAssetBundle.Cli/main.cpp            console driver
third_party/lzma/                            LZMA SDK decoder (public domain)
tools/extract_common_strings.py              regenerates version data from IDA
tests/                                       smoke, round-trip, object-edit
docs/                                        architecture, roadmap, formats, evidence
```
