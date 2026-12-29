# Testing strategy

## Current tests

- `tests/smoke.ps1` builds or locates the Debug/Release outputs, runs
  `unityasset-cli version`, checks that the CLI started with the DLL beside
  it, and checks `inspect` behavior on a missing file.
- `C:\...\UnityAssetBundle.sln` must compile cleanly with MSBuild in both
  Debug and Release for x64.

Run the smoke test after building:

```powershell
powershell -ExecutionPolicy Bypass -File tests\smoke.ps1 -Configuration Debug
```

## Future layers

### Fixture matrix

Fixtures are generated with Unity 2022.3.74f1 in batch mode from a minimal
project kept in-repo once fixture work begins. The intended matrix:

| Dimension | Values |
|---|---|
| Container compression | uncompressed, LZ4, LZMA (LZ4HC if it produces a distinct layout) |
| Type trees | included, disabled via `DisableWriteTypeTree` |
| Data location | inline in serialized file, streamed resource node |
| Build target | Standalone Windows x64 first; add Android only if brought into scope |
| Object coverage | manifest, TextAsset, Texture2D, Mesh, AudioClip, Shader, MonoBehaviour |
| Failures | truncated header, truncated block data, corrupt counts, bad node offsets |

Generated fixture binaries are build artifacts unless small enough and
deliberately checked in. Tests must be able to regenerate them.

### Paired type-tree tests

The same source assets are built twice: once with type trees and once without.
The type-tree build documents field names, order and sizes; the stripped build
proves that the hand-written version-specific schema reads the same values.
Any mismatch fails the suite.

### Oracle rule

Expected values come from the source assets or from Unity itself (for example
a batch-mode Editor script loading the bundle and recording dimensions, counts
and bytes). Do not generate expected results with another AssetBundle parser;
that would copy its bugs into our tests.

### Round-trip levels

1. **Byte-preserving:** open and write with no edits; output equals input
   byte-for-byte.
2. **Repack:** rebuild container blocks from node bytes; extracted nodes equal
   the originals byte-for-byte.
3. **Edited:** change an object, write, and verify the change by loading the
   result in Unity and through our reader.

### Robustness

- Readers are bounds-checked; declared counts and sizes are validated before
  allocation.
- Corrupt input returns an error status and a useful message; it never reads
  outside a buffer, overflows an offset, or terminates the host process.
- Compression output size must match the declared uncompressed size before
  the block is accepted.
- Fuzz targets will be added for the container header, block table and
  SerializedFile metadata parsers once those parsers exist.
