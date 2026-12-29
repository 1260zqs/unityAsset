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

## Writer limits and open items

- The 16-byte blocks-info hash is preserved, not recomputed; its derivation
  and whether Unity validates it on load remain to be checked.
- Repacked archives have not yet been loaded by a Unity Editor/runtime
  process; current verification is our independent reader and the Editor's
  reader code paths.
- Legacy signatures and streamed LZ4 blocks are out of scope for the current
  implementation.
