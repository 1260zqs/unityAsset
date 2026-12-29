# Evidence log — Unity 2022.3.74f1

## Target snapshot

Recorded 2026-12-29:

| Item | Observed value |
|---|---|
| `Unity.exe` | `D:\Program Files\Unity\2022.3.74f1\Editor\Unity.exe` |
| `Unity.exe` size | 76,665,256 bytes |
| `Unity.exe` SHA-256 | `2D530E8068500BB936B1401FACDF7CC97E67C1B536EF7BDDF5BEB5FC3A39C5A4` |
| `Unity.exe` last write (UTC) | `2026-06-09T02:09:53.7283550Z` |
| IDA input | same path as above |
| IDB | `D:\Program Files\Unity\2022.3.74f1\Editor\Unity.exe.i64` |
| IDA image base | `0x140000000` |
| Functions in IDA status | 151,601 |
| Segments in IDA status | 7 |
| Hex-Rays available | `true` |
| Bridge `/status` input string | `D:\Program Files\Unity\2022.3.74f1\Editor\Unity.exe` |

The hash and size pin the addresses in this evidence log to the recorded
`Unity.exe`. If either differs, re-check the evidence before using these
anchors.

## Findings

### F-001: UnityFS header fields and header size

- **Question:** How does 2022.3.74f1 read a `UnityFS` header, and which
  signature/version values are accepted?
- **Anchors:**
  - `ArchiveStorageReader::ReadHeader` @ `0x141015d50`
  - `ArchiveStorageHeader::ReadHeaderSignature` @ `0x141016980`
  - `ArchiveStorageHeader::GetHeaderSize` @ `0x1410126c0`
  - `ArchiveStorageHeader::WriteHeader` @ `0x141017aa0`
  - `ReadString` helper @ `0x14100f610` (reads bytes until NUL in 64-byte chunks)
  - Signature pointers: `kSignature` at `0x1443a6c88` -> `0x143a525b8`
    (`"UnityFS"`); `0x1443a6c90` -> `"UnityWeb"`; `0x1443a6c98` ->
    `"UnityRaw"`; `0x1443a6ca0` -> `"UnityArchive"`.
- **Observation:** The header is a C string signature, big-endian `u32`
  version (rejected if `> 8`), two C strings (`unityVersion`,
  `unityRevision`), `u64 size`, `u32 compressedBlocksInfoSize`, `u32
  uncompressedBlocksInfoSize`, and `u32 flags`. Compressed blocks-info size
  must not exceed uncompressed size. Header size is
  `sigLen + versionLen + revisionLen + 27` (or strings + 36 when legacy flag
  `0x100` is set), rounded up to 16 when version `>= 7`. `WriteHeader` writes
  the same fields in the same order.
- **Confidence:** Confirmed by decompilation and real bundle headers.
- **Test:** `inspect` on real bundles reports version 8, header size 64,
  declared size equal to file size; `rewrite` emits byte-identical output.

### F-002: Blocks-info offset, data offset and archive flag bits

- **Question:** How are blocks info and block data located for each flag
  combination?
- **Anchors:**
  - `ArchiveStorageHeader::GetBlocksInfoOffset` @ `0x141012410`
  - `ArchiveStorageHeader::GetDataOffset` @ `0x1410124d0`
  - `ArchiveStorageReader::ReadHeader` @ `0x141015d50`
  - `ArchiveStorageCreator::StoreDirectory` @ `0x14101f7c0`
  - `ArchiveStorageCreator::Finalize` @ `0x14101bee0`
- **Observation:**
  - Flag `0x80`: blocks info offset is `header.size -
    compressedBlocksInfoSize` (invalid when `header.size == 0`); data offset
    is `headerSize`.
  - Flag `0x80` clear: blocks info offset is `headerSize`; data offset is
    `headerSize + compressedBlocksInfoSize`, or `headerSize +
    align16(compressedBlocksInfoSize)` when flag `0x200` is set.
  - Low six flag bits select blocks-info compression.
  - `0x40` controls whether the directory table follows the block table.
  - `StoreDirectory` always sets `0x40`, pads up to 16 bytes after blocks
    info when `0x200` is set, and `Finalize` checks total size =
    `headerSize + storedBlocksInfoSize (+ padding) + dataSize`.
- **Confidence:** Confirmed by decompilation; front layout and `0x200` tested
  with real bundles; end layout (`0x80`) not yet exercised by a real sample.
- **Test:** real bundle `battle_shoujinv.unity3d`: header 64, blocks-info
  offset 64, stored size 91, data offset `64 + align16(91) = 160`.

### F-003: Compression type mapping and block-info decompression

- **Question:** Which compression types exist and how is blocks info decoded?
- **Anchors:**
  - `CreateDecompressor` @ `0x14100e7e0`
  - `Lz4Decompressor::DecompressMemory` @ `0x14100e960`
  - `LzmaDecompressor::DecompressMemory` @ `0x14100e9e0`
  - `UNITY_LZ4_decompress_safe` @ `0x143026440`
  - `LzmaDecode` path inside `LzmaDecompressor::DecompressMemory`
- **Observation:** Type 0 is no decompressor. Type 1 constructs
  `LzmaDecompressor`; types 2 and 3 construct `Lz4Decompressor`; other values
  log an unsupported-format error and return null. `Lz4Decompressor` calls
  `UNITY_LZ4_decompress_safe` on the raw block. `LzmaDecompressor` treats the
  first five bytes as LZMA properties, calls `LzmaDecode` on the remaining
  bytes with `finishMode = 0` (`LZMA_FINISH_ANY`), and advances input size by
  `5 + consumed`. In `ReadHeader`, type 0 requires stored size == uncompressed
  size; other types read stored bytes, decompress, and require exact output
  size.
- **Confidence:** Confirmed by decompilation and real bundles.
- **Test:** blocks info (type 3, 91 -> 157 bytes) and data block (type 3,
  2542 -> 4848 bytes) decoded on `battle_shoujinv.unity3d`; total data output
  matched `inspect` sizes.

### F-004: Blocks table and directory serialization

- **Question:** What is the exact binary layout of blocks info and nodes in
  UnityFS?
- **Anchors:**
  - `ArchiveStorageReader::ReadBlocksAndDirectory` @ `0x141015000`
  - `ArchiveStorageHeader::ReadDirectoryInfo` @ `0x141015550`
  - `ArchiveStorageHeader::GetBlocksInfoSize` @ `0x141012490`
  - `ArchiveStorageHeader::GetDirectoryInfoSize` @ `0x141012680`
  - `ArchiveStorageHeader::WriteBlocksInfo` @ `0x141017740`
  - `ArchiveStorageHeader::WriteDirectoryInfo` @ `0x141017900`
- **Observation:**
  - Blocks info = 16-byte hash, big-endian `u32` block count, then 10 bytes
    per block (`u32 uncompressedSize`, `u32 compressedSize`, `u16 flags`).
    `GetBlocksInfoSize` returns `10 * (blockCount + 2)`.
  - If `header.flags & 0x40`, node count (`u32`) and nodes follow immediately:
    `u64 offset`, `u64 size`, `u32 flags`, C-string path. `GetDirectoryInfoSize`
    returns `4 + sum(21 + pathLen)`.
  - At-end / front / padding layout follows F-002.
  - The hash is copied verbatim by `WriteBlocksInfo` and is not validated by
    `ReadBlocksAndDirectory` in the recovery path.
- **Confidence:** Confirmed by decompilation and writer functions.
- **Test:** real bundle node tables produce offsets/sizes matching the
  uncompressed total (e.g. 3,728 + 1,120 = 4,848) and extracted node files
  have exactly those sizes.

### F-005: Chunked and streamed data block decoding

- **Question:** How are data blocks decoded, and what does streamed flag
  `0x40` change?
- **Anchors:**
  - `ArchiveStorageReader::ReadBlock` @ `0x141014d40`
  - `ArchiveStorageReader::FillChunkCachedBlock` @ `0x141011aa0`
  - `ArchiveStorageReader::FillStreamCachedBlock` @ `0x141011c60`
  - `LzmaDecompressor::DecompressStreamInit` @ `0x14100ec10`
  - `LzmaDecompressor::DecompressStream` @ `0x14100ea80`
  - `LzmaDecompressor::DecompressStreamDeinit` @ `0x14100ebc0`
  - Vtables: `Lz4Decompressor` @ `0x143a52110`, `LzmaDecompressor` @
    `0x143a52178`.
- **Observation:**
  - For chunk blocks (flag `0x40` clear): type 0 reads stored bytes; nonzero
    type with `compressedSize != uncompressedSize` reads stored bytes and
    calls `DecompressMemory`; nonzero type with equal sizes reads the bytes
    directly without decompression.
  - Flag `0x40` selects `FillStreamCachedBlock`. Only `LzmaDecompressor` has
    real streaming slot implementations (init, deinit, decode); its streaming
    decode consumes five property bytes on first use and calls
    `LzmaDec_DecodeToBuf` repeatedly with `finishMode` true only when both
    input and output reach their final sizes.
  - A full streamed block is therefore one LZMA stream (5 property bytes +
    compressed data) with a known uncompressed size.
  - `ArchiveStorageReader::Read` maps byte offsets through uncompressed block
    prefix sums. Nodes address the concatenated uncompressed block stream.
- **Confidence:** Confirmed by decompilation; full-block decode of streamed
  blocks verified on a real 64 MiB node.
- **Test:** `m_29_attack.unity3d` block 0 (`flags=0x0041`, compressed
  14,251,142, uncompressed 67,523,380) decompresses with our one-call
  `LzmaDecode` wrapper to exactly 67,523,380 bytes; extracted `.resS` is
  67,108,864 bytes and the serialized-file node is 414,516 bytes. Unit
  metadata decompresses as 153 bytes and inspects as LZMA + streamed.

### F-006: Unity writer behavior used as reference for write-back

- **Question:** How does Unity itself lay out archives it creates?
- **Anchors:**
  - `ArchiveStorageCreator::StoreDirectory` @ `0x14101f7c0`
  - `ArchiveStorageCreator::Finalize` @ `0x14101bee0`
  - `ArchiveStorageHeader::WriteHeader` @ `0x141017aa0`
  - `ArchiveStorageHeader::WriteBlocksInfo` @ `0x141017740`
  - `ArchiveStorageHeader::WriteDirectoryInfo` @ `0x141017900`
- **Observation:** `StoreDirectory` serializes blocks info + directory,
  compresses with compressor type 3 (LZ4HC), uses it only if strictly
  smaller, sets low six flag bits to 3 or 0, sets `0x40`, optionally pads for
  `0x200`, and updates compressed/uncompressed blocks-info sizes. `Finalize`
  computes total size and later writes the header at offset 0. `WriteHeader`
  writes signature, version, strings, size, compressed/uncompressed blocks-info
  sizes and flags in that order.
- **Confidence:** Confirmed by decompilation; output layout matches real
  bundles produced by the editor.
- **Test:** Our preserved writer follows the same layout and reproduces real
  inputs byte-for-byte; our repacked writer sets compression None + `0x40` and
  is re-read by our reader with identical extracted nodes.

### F-007: Read-only corpus observation (not IDA evidence)

- **Observation (2026-12-29):** Scanning headers of all 9,824 `.unity3d` files
  under
  `D:\work\DDSJ_IL2CPP_NeiWang2\斗道世界_Data\StreamingAssets\res` (read-only)
  found every file with `UnityFS`, version 8, `unityVersion = "5.x.x"`,
  `unityRevision = "2022.3.74f1"`, and archive flags `0x243` (LZ4HC blocks
  info, combined blocks/directory, blocks info at front, 16-byte data
  alignment).
- **Data block variants observed:**
  - Small bundle `battle_shoujinv.unity3d`: one chunk block, flags `0x0003`
    (LZ4HC).
  - Large bundle `m_29_attack.unity3d`: one block, flags `0x0041` (LZMA +
    streamed), 64 MiB uncompressed.
  - Multi-block bundle `audio_sence_dongtaicheng.unity3d` (1,114,389 bytes):
    9 blocks, first eight `131,072` bytes and last `67,656` bytes
    uncompressed; block 0 flags `0x0003` (LZ4HC), blocks 1–8 flags `0x0000`
    (none). Its resource node is 1,112,480 bytes and spans all nine blocks.
  - A 16-bundle size-spread sample all opened with `inspect`; every sampled
    node table had 2 nodes.
- **Test:** `tests/roundtrip.ps1` exercises all three named bundles end to end.

### F-008: SerializedFile v22 header and object table

- **Question:** What is the header/object-table layout of the serialized
  files inside the 2022.3.74f1 bundles?
- **Anchors:**
  - `SerializedFile::ReadHeader` @ `0x141297c60`
  - `SerializedFile::GetHeaderInfoFromData` @ `0x141293c00`
  - `SerializedFile::GetAllFileIDs` @ `0x1412930b0`
  - `SerializedFile::GetByteStart` @ `0x1412937c0`
  - `SerializedFile::GetByteSize` @ `0x141293730`
  - `SerializedFile::GetType` @ `0x141294070`
  - `SerializedFile::ExtractObjectData` @ `0x141292740`
  - `SerializedFile::ReadObject` @ `0x141298190` / `0x1412981d0`
- **Observation:** The file begins with a 48-byte big-endian header:
  8 preserved bytes, `u32` version at `+0x08` (22 = `0x16`), 4 preserved
  bytes, `u64 metadataSize` at `+0x10`, `u64 fileSize` at `+0x18`,
  `u64 dataOffset` at `+0x20`, and 8 flag bytes at `+0x28` whose low byte is
  the metadata/object endian flag (0 = little-endian). Metadata starts at
  48; `dataOffset = align16(48 + metadataSize)`; object data occupies
  `[dataOffset, fileSize)`. `SerializedFile::ObjectInfo` is stored in a map
  keyed by path ID. In memory `GetByteStart`/`GetByteSize`/`GetType` read
  path-relative fields; `ExtractObjectData` reads at
  `fileBaseOffset + dataOffset + ObjectInfo.byteStart`. On disk each v22
  object-table entry is 24 bytes (align 4): `i64 pathID`, `u64 byteStart`
  (relative to `dataOffset`), `u32 byteSize`, `u32 typeID`.
- **Confidence:** Confirmed by decompilation, three parsed real files, and a
  102-bundle scan.
- **Test:** `battle_shoujinv` CAB node: metadata 3,261 bytes, data offset
  3,312, file size 3,728, 2 objects at byteStart 0 (168 bytes) and 168 (248
  bytes). All parsed metadata ended exactly at `48 + metadataSize`.

### F-009: SerializedFile metadata, TypeTrees and shared strings

- **Question:** How are types, TypeTrees and remaining metadata serialized in
  v22?
- **Anchors:**
  - `SerializedFile::ReadMetadata<0>` @ `0x141289e10`
  - `SerializedFile::SerializedType::ReadType<0,0>` @ `0x14128bd20`
  - `TypeTreeIO::ReadTypeTree` @ `0x14127d820`
  - `TypeTreeShareableData::BlobRead` @ `0x141271d70`
  - `TypeTreeQueries::HashTypeTree` @ `0x1412a5720`
  - `CommonStringTable::StaticInitialize` @ `0x140c223a0`
  - `CommonStringTable::FindCommonString` @ `0x140c22250`
- **Observation:** Metadata order is: C-string `unityVersion`, `u32`
  `targetPlatform`, `u8 enableTypeTree`, `i32 typeCount`, `SerializedType`
  entries, object table, script table, external `FileIdentifier` table,
  reference types (v >= 20), and C-string user information. A `SerializedType`
  for v22 is: `i32 classID`, `u8 isStrippedType`, `i16 scriptTypeIndex`,
  optional 16-byte `scriptID` (when classID is -1 or 114 or scriptTypeIndex
  >= 0), 16-byte `oldTypeHash`, then (when enabled) the TypeTree blob and an
  `i32` reference-hash count plus `4 * count` bytes. The TypeTree blob is
  `i32 nodeCount`; if nonzero, `i32 stringBufferSize`, `nodeCount * 32` node
  records, then the local string buffer. Node records are 32 bytes:
  `u16 version, u8 level, u8 typeFlags, u32 typeStrOffset, u32 nameStrOffset,
  u32 byteSize, u32 index, u32 metaFlag, u32 refTypeHash low/high`.
  String offsets with bit `0x80000000` index the shared `CommonStringTable`
  buffer; other offsets index the local buffer. The editor's shared buffer
  starts at `0x1439FB240` (`"AABB"`), contains 112 NUL-terminated strings and
  1,209 bytes (SHA-256 `8ccbe81c4cb7091944fab427ba7be790149c04cbda941415cc24ff2f0729814b`).
- **Confidence:** Confirmed by decompilation; parser consumes exactly
  `metadataSize` bytes on all three hand-checked samples and on 102 sampled
  bundles.
- **Test:** `docs/formats/serialized-file.md`; generated
  `VersionData_CommonStrings.inc` via `tools/extract_common_strings.py`.
  Sample `battle_shoujinv` has type 83 `AudioClip` (24 nodes) and type 142
  `AssetBundle` (58 nodes); `m_29_attack` has class 213 `Sprite` (167 nodes),
  142 `AssetBundle` (58 nodes) and 28 `Texture2D` (48 nodes).

### F-010: TypeTree-driven object encoding and rebuild behavior

- **Question:** What byte rules serialize object fields, and how does Unity
  write modified objects?
- **Anchors:**
  - `AssetBundle::Transfer<GenerateTypeTreeTransfer>` @ `0x1416ac0d0`
  - `AssetBundle::Transfer<StreamedBinaryRead>` @ `0x1416ae3b0`
  - `SerializedFile::SerializedType::WriteType<...>` @ `0x14128f4d0` and
    related instances
  - `SerializedFile::WriteObject` @ `0x141299a60`
  - `SerializedFile::UpdateObjectDataAndWrite` @ `0x141299080`
  - `SerializedFile::FinishWriting` @ `0x141292d20`
- **Observation:** `GenerateTypeTreeTransfer` calls for `AssetBundle` show
  the field sequence `m_PreloadTable`, `m_Container`, `m_MainAsset`,
  `m_RuntimeCompatibility`, unnamed `ConstantString` (`m_AssetBundleName` in
  the generated tree), `m_Dependencies`, `m_IsStreamedSceneAssetBundle`,
  `m_ExplicitDataLayout`, flags, and a string hash map (`m_SceneHashes`).
  `AssetInfo` is two ints plus a `PPtr<Object>`. Generic value encoding was
  validated against real object bytes: primitives are little/big-endian
  according to the metadata endianness; strings are `i32` byte count + raw
  bytes (text plus NUL); arrays/containers are `i32` count + elements;
  structs are child fields in order; `metaFlag & 0x4000` aligns the stream to
  4 bytes after the node. Array nodes are nodes with `typeFlags & 1`
  (including `TypelessData`) or nodes with a direct `Array` child of that
  flag; `TypelessData` fields inside a struct must not be mistaken for making
  the parent a container. `UpdateObjectDataAndWrite` does not patch in place:
  it regenerates the whole SerializedFile, writing objects in map order with
  8-byte start alignment (unless explicit data layout), updating
  `ObjectInfo.byteStart`/`byteSize`, and calling `FinishWriting`.
- **Confidence:** Confirmed by decompilation and byte-exact re-encoding of
  real objects.
- **Test:** Three hand-checked serialized files (78 objects total) decode and
  re-encode byte-for-byte with equal consumed lengths; 102 sampled bundles
  (6,491 objects, 14 classes including `Sprite`, `MonoBehaviour`,
  `GameObject`, `RectTransform`, `CanvasRenderer`, `AssetBundle`,
  `Texture2D`, `MonoScript`, `AudioClip`, `Material`, `Shader`, `VideoClip`,
  `TextAsset`, `CanvasGroup`) decoded with zero failures and zero undecoded
  objects. Edited bundles reload with expected values.

### F-011: Edited object write-back checks (functional evidence)

- **Question:** Can an edited object be written back into a bundle and read
  again?
- **Anchors:** F-010 writer anchors; `ArchiveStorageCreator` writer anchors
  from F-006.
- **Observation:** A rebuilt SerializedFile uses the preserved metadata
  prefix/suffix around a regenerated object table; data objects are laid out
  at 8-byte alignment; metadata size stays unchanged for scalar/string field
  edits because each object entry remains 24 bytes. `AssetBundle::WriteRepacked`
  replaces modified `SerializedFile` nodes and repacks archive nodes in
  directory order with uncompressed 64 MiB blocks.
- **Test:** `tests/object-edit.ps1`:
  - `battle_shoujinv`: edit `AssetBundle.m_Name`,
    `m_Container[0].first`, and `m_Container[0].second.preloadSize` across
    chained write-backs; reload shows all edits, untouched `AudioClip` fields
    remain, `.resource` node hash unchanged, serialized node changed; invalid
    numeric input exits with invalid-argument and creates no output.
  - `audio_sence_dongtaicheng`: in-place edits of `AudioClip.m_Frequency`
    (int) and `m_Length` (float); reload shows 48000 and 3.5; `.resource`
    node unchanged.
  - `m_29_attack`: edit `Sprite.m_Name` on the 74-object file; reload shows
    edited name, Texture2D fields unchanged; 64 MiB `.resS` hash unchanged.

### F-012: Unity buffer parameter conventions (used for ADR 0006)

- **Question:** How does Unity pass and own byte buffers in the archive and
  SerializedFile paths?
- **Anchors:**
  - `FileAccessor::Read` @ `0x141026660`
  - `ArchiveStorageReader::Read` @ `0x141013d00`
  - `SerializedFile::GetHeaderInfoFromData` @ `0x141293c00`
  - `SerializedFile::ReadMetadata<0>` @ `0x141289e10`
  - `Lz4Decompressor::DecompressMemory` @ `0x14100e960`
  - `LzmaDecompressor::DecompressMemory` @ `0x14100e9e0`
  - `CachedWriter::Write` @ `0x140ed2040`
  - `SerializedFile::ExtractObjectData` @ `0x141292740`
  - `SerializedFile::ReadHeader` @ `0x141297c60`
  - `ArchiveStorageHeader::WriteHeader` / `WriteBlocksInfo` /
    `WriteDirectoryInfo` (writer path, F-006)
- **Observation:** Non-owning buffers are passed as raw pointer + length:
  `FileAccessor::Read(UInt64, void*, UInt64*, FileReadFlags)`; archive
  `Read(FileSize, UInt64, void*, UInt64*, FileReadFlags)`; metadata readers
  take `const UInt8*` + `UInt64`; decompressors take `const void*` + input
  size pointer and `void*` + output size pointer. Writers take
  `const void*` + `UInt64` (`CachedWriter::Write`), and header writers write
  directly through a `FileAccessor`. Owned growable byte storage in the
  examined paths is Unity's `core::vector<char, 0>` (e.g.
  `SerializedFile::ObjectData` buffer resized via
  `core::vector<char,0>::resize_buffer_nocheck` and metadata buffer in
  `SerializedFile::ReadHeader`), not `std::vector<uint8_t>`.
- **Confidence:** Confirmed by decompilation.
- **Test:** Project sources implement `unityasset::Buffer` for owned bytes
  and raw pointer + length for non-owning parameters; `rg
  "std::vector<uint8_t>" src include` returns zero matches, and all existing
  tests pass unchanged.

## Writer limits and open items

- The 16-byte blocks-info hash is preserved, not recomputed; its derivation
  and whether Unity validates it on load remain to be checked.
- Edited/repacked archives have not yet been loaded by a Unity Editor/runtime
  process; verification so far is this independent implementation and the
  Editor's reader/writer code paths.
- Legacy signatures and streamed LZ4 blocks are out of scope for the current
  implementation.
- Only primitive/string field edits are supported; object add/remove, array
  resize and stripped-TypeTree fallback schemas are not yet implemented.
