# UnityFS bundle container

- **Target:** Unity 2022.3.74f1
- **Status:** Confirmed for `UnityFS` header, blocks info, directory, chunked
  and streamed data block decoding; legacy signatures not implemented
- **Owning classes:** `ArchiveStorageHeader`, `ArchiveStorageReader`,
  `ArchiveStorageCreator`, `Lz4Decompressor`, `LzmaDecompressor`
- **Evidence:** [Evidence log F-001..F-007](../evidence/2022.3.74f1/README.md)

All multi-byte integers in this format are **big-endian** unless stated
otherwise. Strings are NUL-terminated byte sequences with no length prefix.
"Byte-identical" below was checked by SHA-256; decompressed nodes were
checked by SHA-256 after extraction.

## 1. Header

`ArchiveStorageReader::ReadHeader` @ `0x141015d50` accepts four signatures:
`UnityFS`, `UnityArchive`, `UnityRaw` and `UnityWeb`. Only `UnityFS` is in
scope for this implementation.

| Field | Encoding | Notes |
|---|---|---|
| `signature` | C string | `"UnityFS"` |
| `version` | `u32` | `version > 8` is rejected by Unity's reader |
| `unityVersion` | C string | Observed as `5.x.x` even for 2022.3.74f1 bundles |
| `unityRevision` | C string | Observed as `2022.3.74f1` |
| `size` | `u64` | Declared total archive size; used to locate blocks info at EOF |
| `compressedBlocksInfoSize` | `u32` | Stored blocks-info size; must be `<= uncompressedBlocksInfoSize` |
| `uncompressedBlocksInfoSize` | `u32` | Decompressed blocks-info size |
| `flags` | `u32` | Archive flags, see below |

### Header size

`ArchiveStorageHeader::GetHeaderSize` @ `0x1410126c0`:

```text
raw = signature.size + unityVersion.size + unityRevision.size + 27
if flags & 0x100:                 # legacy old-web-plugin compatibility
    raw = unityVersion.size + unityRevision.size + 36
headerSize = align16(raw) if version >= 7 else raw
```

For a normal `UnityFS` header, `raw` is 27 bytes plus the three string lengths.
The bytes between `raw` and `headerSize` are alignment padding. The preserved
writer copies the original padding bytes.

### Archive flags

| Bit | Meaning | Evidence |
|---|---|---|
| `0x0000003F` | Blocks-info compression type | `flags & 0x3F` passed to `CreateDecompressor` |
| `0x00000040` | Blocks table and directory are combined in blocks info | `ReadBlocksAndDirectory` only reads directory if set; `StoreDirectory` always sets it |
| `0x00000080` | Blocks info is stored at the end of the file | `GetBlocksInfoOffset` uses `size - compressedBlocksInfoSize` |
| `0x00000100` | Old web-plugin compatibility | Set by `ReadHeaderSignature` for the `UnityWeb` v6 case; not produced for standard `UnityFS` |
| `0x00000200` | Pad data start to 16 bytes when blocks info is at the front | `GetDataOffset` aligns `compressedBlocksInfoSize`; `StoreDirectory` writes zero padding |

Observed real bundles all have `flags = 0x00000243`: LZ4HC blocks info,
combined blocks/directory, blocks info at the front, and data start aligned
to 16 bytes.

## 2. Locating blocks info and data

`ArchiveStorageHeader::GetBlocksInfoOffset` @ `0x141012410`,
`GetDataOffset` @ `0x1410124d0`, and `GetHeaderSize` @ `0x1410126c0`:

```text
if flags & 0x80:                        # blocks info at end
    blocksInfoOffset = header.size - compressedBlocksInfoSize
else:                                   # blocks info at front
    blocksInfoOffset = headerSize

if flags & 0x80:                        # data precedes blocks info
    dataOffset = headerSize
elif flags & 0x200:
    dataOffset = headerSize + align16(compressedBlocksInfoSize)
else:
    dataOffset = headerSize + compressedBlocksInfoSize
```

The reader additionally requires:

- `blocksInfoOffset + compressedBlocksInfoSize <= fileSize`
- At-end layout: data blocks fit between `dataOffset` and `blocksInfoOffset`.
- At-front layout: `blocksInfoOffset + compressedBlocksInfoSize <= dataOffset`
  and data blocks fit within the actual file.
- `header.size` is treated as a declared value; data blocks must fit both the
  file and the blocks-info boundary as applicable.

## 3. Blocks info

### 3.1 Decompression

The low six bits of `header.flags` select blocks-info compression:

| Value | Method | Decoder |
|---|---|---|
| 0 | None | Stored bytes are raw; stored and uncompressed sizes must match |
| 1 | LZMA | 5 property bytes followed by an LZMA1 stream; decoded with `LzmaDecode`, `finishMode = LZMA_FINISH_ANY (0)` |
| 2 | LZ4 | Raw LZ4 block (`UNITY_LZ4_decompress_safe`) |
| 3 | LZ4HC | Same decoder as LZ4; HC only affects compression |

Other values are rejected. `compressedBlocksInfoSize > uncompressedBlocksInfoSize`
is rejected before any decompression. The decompressed byte count must equal
`uncompressedBlocksInfoSize`.

`CreateDecompressor` @ `0x14100e7e0` maps 1 to `LzmaDecompressor` and 2/3 to
`Lz4Decompressor`. `Lz4Decompressor::DecompressMemory` @ `0x14100e960` calls
`UNITY_LZ4_decompress_safe` and treats its result as the produced size.
`LzmaDecompressor::DecompressMemory` @ `0x14100e9e0` checks `sourceSize - 5`
and calls `LzmaDecode(dest, &destLen, src+5, &srcLen, src, 5, 0, &status, alloc)`.

### 3.2 Blocks and directory layout

`ArchiveStorageReader::ReadBlocksAndDirectory` @ `0x141015000`,
`ReadDirectoryInfo` @ `0x141015550`, `WriteBlocksInfo` @ `0x141017740`,
`WriteDirectoryInfo` @ `0x141017900`.

```text
BlocksInfo (16 + 4 + 10*N bytes):
    hash[16]                      # copied verbatim; validation semantics unconfirmed
    blockCount      u32
    repeat blockCount times:
        uncompressedSize u32
        compressedSize   u32
        flags            u16      # low 6 bits compression, bit 0x40 streamed

DirectoryInfo (only if header.flags & 0x40; 4 + sum(21 + pathLen) bytes):
    nodeCount       u32
    repeat nodeCount times:
        offset      u64
        size        u64
        flags       u32
        path        C string
```

`ArchiveStorageHeader::GetBlocksInfoSize` @ `0x141012490` returns
`10 * (blockCount + 2) = 20 + 10 * blockCount`, which matches the 10-byte
serialized block entry (the in-memory C++ struct is 12 bytes due to padding).
`GetDirectoryInfoSize` @ `0x141012680` returns
`4 + sum(21 + pathLen)`.

Notes:

- The 16-byte `hash` is stored/read but **not validated** by
  `ReadBlocksAndDirectory`. Its exact derivation is not yet confirmed.
  Preserved and repacked writers currently copy the original 16 bytes.
- If `header.flags & 0x40` is clear, no directory is present and the node list
  is empty. Standard `UnityFS` bundles set `0x40`.
- Our reader allows trailing bytes at the end of the decompressed blocks-info
  buffer; the writer emits no trailing bytes.

## 4. Data blocks and node addressing

Blocks are stored in order starting at `dataOffset`. Prefix sums of stored
sizes locate each block on disk; prefix sums of uncompressed sizes locate each
block in the logical uncompressed stream. Nodes address bytes in the
concatenated **uncompressed** block stream: `[offset, offset + size)`.

### 4.1 Block flags and decoding

For each block, `type = flags & 0x3F`; `flags & 0x40` marks a streamed block.

Chunk (non-streamed) path, `FillChunkCachedBlock` @ `0x141011aa0` and
`ReadBlock` @ `0x141014d40`:

- `type == 0`: bytes are stored raw; sizes must match.
- `type != 0` and `compressedSize != uncompressedSize`: read
  `compressedSize` bytes and decompress to exactly `uncompressedSize` bytes
  using the same type mapping as blocks info.
- `type != 0` and `compressedSize == uncompressedSize`: Unity reads the stored
  bytes directly without running the decompressor.

Streamed path, `FillStreamCachedBlock` @ `0x141011c60`:

- Unity's `LzmaDecompressor` implements the streaming vtable slots
  (`DecompressStreamInit` @ `0x14100ec10`, `DecompressStream` @ `0x14100ea80`,
  `DecompressStreamDeinit` @ `0x14100ebc0`); `Lz4Decompressor` has no streaming
  implementation.
- A streamed LZMA block is a single LZMA stream: 5 property bytes followed by
  the compressed stream, producing `uncompressedSize` bytes.
- This implementation decodes a streamed block in one call with the same
  `LzmaDecompressor::DecompressMemory` used for chunk blocks and validates the
  exact output size. This was verified on a real 67,523,380-byte block
  (`m_29_attack.unity3d`, compressed to 14,251,142 bytes).
- Streamed blocks with LZ4/LZ4HC are rejected as unsupported by this
  implementation. Unity's streaming decompression path has no LZ4
  implementation; a valid producer should not emit such blocks.

### 4.2 Region validation

- Data block ranges must lie before `blocksInfoOffset` when blocks info is at
  the end; otherwise they must lie within the actual file.
- Nodes must satisfy `offset + size <= totalUncompressedSize`.
- Zero-length nodes are allowed; a zero-length node at the end of the stream
  is valid.
- Our safety limits (implementation limits, not Unity limits):
  - decompressed blocks info: 128 MiB
  - one decompressed data block: 512 MiB
  - blocks: 1,000,000; nodes: 1,000,000
  - node path: 65,535 bytes

## 5. Writer behavior

### 5.1 Unity's writer path

`ArchiveStorageCreator::StoreDirectory` @ `0x14101f7c0` and
`Finalize` @ `0x14101bee0`:

- Serializes blocks info and directory into one buffer.
- Compresses that buffer with `CreateCompressor(3)` (LZ4HC). If the compressed
  result is strictly smaller, it writes the compressed bytes and sets
  `flags = (flags & ~0x3F) | 3`; otherwise it writes the original buffer and
  sets compression type 0.
- Always sets `0x40` (blocks table and directory combined).
- If `flags & 0x200`, pads after the stored blocks info up to 16-byte
  alignment before data starts.
- `Finalize` computes total size as
  `headerSize + storedBlocksInfoSize (+ alignment padding) + dataSize`.

### 5.2 This implementation

`ArchiveStorageCreator` has these modes:

1. `WritePreserved` (`rewrite`)
   - Re-serializes the header fields and copies original header padding.
   - Copies the original stored blocks info, data blocks and all bytes between
     regions in their original order (front or end layout).
   - On all tested real bundles the result is byte-identical to the source.
2. `RepackUncompressed(output)` (original block-preserving repack)
   - Keeps header strings, version, node table, block boundaries and node
     offsets.
   - Sets block `compressedSize = uncompressedSize` and block `flags = 0`.
3. `RepackUncompressed(output, overrides)` (used by `repack` and edited
   write-back through `AssetBundle::WriteRepacked`)
   - Packs directory nodes in directory order. A node with an override uses
     the replacement bytes (rebuilt `SerializedFile`); other nodes use their
     original extracted bytes.
   - Recomputes every node offset and size; splits the resulting data stream
     into uncompressed blocks of at most 64 MiB (`flags = 0`, stored size =
     uncompressed size). For unedited bundles this can change block
     boundaries, but extracted nodes stay byte-identical.
4. All repack modes share:
   - Archive flags become `(flags & ~0x3F) | 0x40` (observed output
     `0x00000240`; at-end and padding bits are preserved).
   - Blocks info is written uncompressed with
     `compressedBlocksInfoSize == uncompressedBlocksInfoSize` and compression
     type 0.
   - `header.size`, blocks-info offsets and `0x200` data padding are
     recomputed; the original 16-byte blocks-info hash is copied.
   - On tested unedited bundles, every extracted node is byte-identical to the
     source extraction. Edited bundles keep resource nodes byte-identical and
     replace only rebuilt SerializedFile nodes.

Both modes write `<output>.tmp` and then replace the output. If the output is
the source file, the reader closes its input handle after the temporary file is
complete, replaces the file, and reopens it. Tested for small and large bundles.

Not yet implemented: writing LZMA/LZ4-compressed blocks or blocks info,
computing the blocks-info hash, streamed output blocks.

## 6. Observed real corpus

Read-only scan of
`D:\work\DDSJ_IL2CPP_NeiWang2\斗道世界_Data\StreamingAssets\res`:

- 9,824 `.unity3d` files; all start with `UnityFS`, version 8,
  `unityVersion = "5.x.x"`, `unityRevision = "2022.3.74f1"`, header flags
  `0x243` (blocks info at front, LZ4HC, combined, data aligned to 16).
- Example small bundle `ui/audio/sfx/scene/battle_shoujinv.unity3d`
  (2,702 bytes): blocks info 91 bytes stored / 157 uncompressed; 1 block
  `uncompressed=4848 stored=2542 flags=0x0003` (LZ4HC); 2 nodes
  (`CAB-ae7ca663fa2cfbd62d7ecd119d587a46` 3,728 bytes, `.resource` 1,120 bytes).
- Example large bundle `game/atlas/monster/m_29/m_29_attack.unity3d`
  (14,251,302 bytes): blocks info 85 / 153; 1 block
  `uncompressed=67523380 stored=14251142 flags=0x0041` (LZMA + streamed);
  2 nodes (`CAB-c027f781c5d713fcbfc663079b623c17` 414,516 bytes, `.resS`
  67,108,864 bytes).
- Multi-block example `ui/audio/bgm/audio_sence_dongtaicheng.unity3d`
  (1,114,389 bytes): blocks info 107 / 237; 9 blocks; block 0 flags `0x0003`
  (LZ4HC, 131,072 bytes), blocks 1–8 flags `0x0000` (none; 131,072 bytes each
  except last 67,656); total uncompressed 1,116,232 bytes; 2 nodes with the
  resource node (1,112,480 bytes) spanning all blocks.

## 7. Open questions

- Meaning and validation of the 16-byte `hash` in blocks info when Unity
  loads a local bundle, and whether repacked bundles with the stale hash load
  in Unity. (Reader/writer currently copy it.)
- At-end (`0x80`) layout is confirmed from decompilation but no real sample
  with `0x80` has been tested yet.
- Legacy `UnityWeb`/`UnityRaw`/`UnityArchive` formats are not implemented.
- A repacked bundle has not yet been loaded by a Unity runtime/editor process;
  validation so far is this independent reader plus code-path comparison with
  the Editor's reader.
