# Testing strategy

## Current automated tests

### `tests/smoke.ps1`

Builds Debug or Release (unless `-NoBuild`), then checks:

- DLL and CLI exist in `build\x64\<Configuration>`.
- `version` prints `UnityAssetBundle 0.2.0-dev`.
- `help` describes the commands.
- `inspect` on a missing file exits 3 (I/O error).
- `inspect` on a malformed 8-byte file exits 5 (format error).

```powershell
powershell -ExecutionPolicy Bypass -File tests\smoke.ps1 -Configuration Debug
```

### `tests/roundtrip.ps1`

Reads two real bundles from the game asset directory (read-only) and writes
all outputs under `artifacts\roundtrip-test\` (gitignored):

- `battle_shoujinv.unity3d`: small LZ4HC bundle (2 nodes, 1 chunk block).
- `m_29_attack.unity3d`: large streamed-LZMA bundle (2 nodes, one 64 MiB
  streamed block).
- `audio_sence_dongtaicheng.unity3d`: 9-block chunked bundle mixing one
  LZ4HC block with eight uncompressed blocks; its 1,112,480-byte resource
  node spans all nine blocks.

For each bundle the script checks:

1. `inspect` succeeds.
2. `extract` succeeds and writes nodes matching the node table sizes.
3. `rewrite` succeeds and the output SHA-256 equals the source.
4. `repack` output can be inspected and extracted; every extracted node
   SHA-256 equals the original extraction.
5. In-place `rewrite` reproduces the original SHA-256.
6. In-place `repack` and extraction produce identical nodes.
7. No `.tmp` file is left behind.
8. The source asset hash is unchanged (read-only guarantee).

```powershell
powershell -ExecutionPolicy Bypass -File tests\roundtrip.ps1 -Configuration Release
```

Pass `-SourceRoot <path>` to test another corpus directory; `-NoBuild` skips
MSBuild.

## Temporary files and real asset inputs

- Real assets: `D:\work\DDSJ_IL2CPP_NeiWang2\斗道世界_Data\StreamingAssets\res`
  is strictly read-only.
- All generated files and temporary work stay in the workspace under
  `artifacts/` (or `.tmp/` / `scratch/`), all ignored by Git. See ADR 0004.

## Results against the real corpus (2026-12-29)

- Header scan (read-only, first 64 bytes): 9,824 of 9,824 `.unity3d` files are
  `UnityFS` version 8 with `unityRevision = "2022.3.74f1"` and flags `0x243`
  (LZ4HC blocks info, combined blocks/directory, blocks info at front,
  16-byte data alignment).
- `battle_shoujinv.unity3d`: blocks info 91 -> 157 bytes (LZ4HC), data block
  2,542 -> 4,848 bytes (LZ4HC); both nodes extract at exact declared sizes;
  preserved rewrite is byte-identical; repacked nodes are byte-identical;
  in-place rewrite/repack pass.
- `m_29_attack.unity3d`: blocks info 85 -> 153 bytes (LZ4HC); data
  block 14,251,142 -> 67,523,380 bytes decoded in full (flags `0x0041`, LZMA +
  streamed); nodes of 414,516 and 67,108,864 bytes extract; preserved rewrite
  is byte-identical; repacked nodes are byte-identical; in-place passes.
- `audio_sence_dongtaicheng.unity3d`: 9 blocks (`uncompressed=131072` for the
  first eight, `67656` for the last; block flags `0x0003` for block 0 and
  `0x0000` for blocks 1–8); both nodes extract, the 1,112,480-byte node spans
  all blocks; preserved rewrite is byte-identical; repacked/in-place nodes are
  byte-identical.
- A spread of 16 bundles sampled by size across the corpus all passed
  `inspect`; observed block layouts included single LZ4HC blocks, single
  streamed-LZMA blocks, and the 9-block mixed bundle.
- Manual malformed-input checks (outputs under `artifacts/malformed/`): a
  real bundle truncated to 200 bytes fails `inspect` with exit 5
  ("data blocks ... extend past the file"); a bundle with corrupted LZ4HC
  data fails `extract` with exit 5 ("LZ4HC decompression failed") and writes
  no partially extracted node.

## Not yet tested

- Loading a repacked bundle in a Unity Editor/runtime process.
- Bundles with blocks info at the end (`flags & 0x80`) — supported from
  decompilation evidence, no real sample seen yet.
- Legacy `UnityWeb` / `UnityRaw` / `UnityArchive` containers.
- Streamed non-LZMA blocks (unsupported; Unity has no streaming LZ4
  implementation).
- Corrupt-input fuzzing of the C++ reader and LZMA path (safety limits and
  bounds checks exist, dedicated fuzz tests are pending).

## Future layers

### SerializedFile and object tests

- Parse metadata of extracted serialized-file nodes; verify type/object
  tables and external references.
- Generic type-tree reader tests with hand-crafted trees and real extracted
  nodes.
- Paired type-tree / stripped-type-tree assets once fixture generation is in
  scope.

### Oracle rule

Expected values come from the source assets or from Unity itself. Do not
generate expected results with another AssetBundle parser.

### Robustness

- Readers are bounds-checked; declared counts and sizes are validated before
  allocation.
- Corrupt input returns an error status and a useful message; it never reads
  outside a buffer, overflows an offset, or terminates the host process.
- Compression output size must match the declared uncompressed size before
  the block is accepted.
- Fuzz targets for the header, block table, directory and SerializedFile
  metadata parsers are planned.
