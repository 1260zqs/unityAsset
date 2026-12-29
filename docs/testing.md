# Testing strategy

## Current automated tests

### `tests/smoke.ps1`

Builds Debug or Release (unless `-NoBuild`), then checks:

- DLL and CLI exist in `build\x64\<Configuration>`.
- `version` prints `UnityAssetBundle 0.3.0-dev`.
- `help` describes the commands.
- `inspect` on a missing file exits 3 (I/O error).
- `inspect` on a malformed 8-byte file exits 5 (format error).

```powershell
powershell -ExecutionPolicy Bypass -File tests\smoke.ps1 -Configuration Debug
```

### `tests/roundtrip.ps1`

Verifies the container layer end to end on three real bundles (all outputs
under `artifacts\roundtrip-test\`):

- `battle_shoujinv.unity3d`: small LZ4HC bundle (2 nodes, 1 chunk block).
- `m_29_attack.unity3d`: large streamed-LZMA bundle (2 nodes, one 64 MiB
  streamed block).
- `audio_sence_dongtaicheng.unity3d`: 9-block chunked bundle mixing LZ4HC and
  uncompressed blocks.

Checks per bundle: `inspect`, `extract`, preserved `rewrite` byte-identical
(SHA-256), `repack` reload/extract identical nodes, in-place `rewrite` and
`repack`, no leftover `.tmp`, source asset unchanged.

### `tests/object-edit.ps1`

Verifies SerializedFile/TypeTree decode, field access, edits and edited
write-back on the same corpus (outputs under `artifacts\object-edit-test\`):

- **`battle_shoujinv`**
  - `files`: version 22, 2 types, 2 objects.
  - `objects`: `AssetBundle` (classID 142) and `AudioClip` (classID 83), both
    `decoded=yes`.
  - `get`: `m_Name`, `m_Container[0].first`,
    `m_Container[0].second.preloadSize`, `AudioClip.m_Frequency`,
    `AudioClip.m_Name`; `dump` contains expected AssetBundle fields.
  - Chained `set` edits: `m_Name`, `m_Container[0].first`,
    `m_Container[0].second.preloadSize` on the `AssetBundle` object
    (`pathID=1`), each writing a new bundle and reloading it.
  - After reload: all edited fields have new values; `AssetBundle.m_Name`
    edit persists through later edits; `PPtr` path ID and untouched
    `AudioClip` fields are unchanged.
  - Resource node `.resource` is byte-identical; SerializedFile node changed.
  - Invalid numeric edit (`m_Frequency=not-a-number`) exits 2, prints a parse
    error and creates no output.
- **`audio_sence_dongtaicheng`**
  - In-place edits on a workspace copy: `AudioClip.m_Frequency` 44100 -> 48000
    and `m_Length` 120.11243 -> 3.5; reload confirms both; bundle object name
    unchanged; `.resource` node byte-identical.
- **`m_29_attack`**
  - 74 objects decoded; classes include `Sprite`, `AssetBundle`,
    `Texture2D`; no `decoded=no`.
  - Reads Texture2D `m_Name`, `m_Width=4096`, `m_StreamData.size=67108864`,
    `m_StreamData.path`; reads Sprite `m_Name`.
  - Edits `Sprite.m_Name` to a longer string; output reloads with the new
    name, Texture2D fields unchanged, and `.resS` node (64 MiB) hash
    unchanged.

```powershell
powershell -ExecutionPolicy Bypass -File tests\object-edit.ps1 -Configuration Release
```

## Results (2026-12-29)

- `tests/roundtrip.ps1` passes for Debug and Release on the three bundles.
- `tests/object-edit.ps1` passes on the three bundles.
- **Corpus scan:** 102 bundles sampled by size across the 9,824 `.unity3d`
  files; 6,491 objects decoded; **zero parse failures and zero undecoded
  objects**. Classes observed: `Sprite` 4,230; `MonoBehaviour` 523;
  `GameObject` 519; `RectTransform` 519; `CanvasRenderer` 405; `AssetBundle`
  102; `Texture2D` 94; `MonoScript` 69; `AudioClip` 17; `Material` 4;
  `Shader` 4; `VideoClip` 2; `TextAsset` 2; `CanvasGroup` 1.
- Hand-checked samples: 78 objects across `battle_shoujinv`,
  `audio_sence_dongtaicheng`, `m_29_attack` re-encode byte-for-byte with the
  generic TypeTree encoder; all three SerializedFiles reconstruct
  byte-for-byte from the writer layout before edits.
- Manual malformed-input checks: truncated UnityFS bundle and corrupted LZ4HC
  block fail with exit 5 and no partial node output.

## Temporary files and real asset inputs

- Real assets: `D:\work\DDSJ_IL2CPP_NeiWang2\斗道世界_Data\StreamingAssets\res`
  is strictly read-only.
- All generated files and temporary work stay in the workspace under
  `artifacts/` (or `.tmp/` / `scratch/`), all ignored by Git (ADR 0004).

## Not yet tested / future work

- Loading an edited/repacked bundle in a Unity Editor/runtime process.
- Compressed output after edits (currently uncompressed repack only).
- Bundles with stripped TypeTrees (`decoded=no` path) and class schemas.
- Array/struct structural edits, object add/remove, new object references.
- Blocks-info hash recomputation/validation.
- Bundles with blocks info at the end (`flags & 0x80`).
- Corrupt-input/fuzz tests for SerializedFile metadata and TypeTree parsers
  beyond basic bounds checks.
- Expected values for typed asset exports and paired TypeTree/stripped
  fixtures once those features land.
