# UnityAssetBundle

A from-scratch C++20 reader and writer for Unity AssetBundles, built from
evidence recovered from the Unity Editor binaries.

- **Current branch:** `unity/2022.3.74f1`
- **Target editor:** Unity 2022.3.74f1 (Windows x64)
- **Primary deliverable:** `UnityAssetBundle.dll`
- **Test/driver deliverable:** `unityasset-cli.exe`
- **Library version:** `0.3.0-dev`

The workflow is **read in, edit objects, write back**: open a bundle, inspect
or extract its nodes, list SerializedFiles and objects, read or edit object
fields, and write the archive again in place or to a new file.

## Status

### UnityFS container (implemented)

- `UnityFS` header, block table and directory table parsing for version 8.
- Blocks info and data block compression: none, LZ4, LZ4HC and LZMA.
- Streamed LZMA blocks (full-block decode).
- Blocks info at the front or end, including 16-byte data padding.
- Node extraction.
- Preserved write-back (`rewrite`): byte-identical on tested bundles.
- Repacked write-back (`repack`): uncompressed blocks/blocks info.

### `AssetBundle` / `SerializedFile` / objects (implemented for v22 + TypeTree)

- Top-level `AssetBundle` class owning `ArchiveStorageReader*` and parsed
  `SerializedFile` nodes.
- SerializedFile v22 header, metadata, type table, object table
  (`SerializedFile::ObjectInfo`), scripts, externals, reference types and user
  info parsing.
- TypeTree parsing with the editor's 2022.3.74f1 shared string buffer
  (`CommonStringTable`, 112 strings) and local string buffers.
- Generic TypeTree value decoding/encoding for primitives, strings, arrays,
  maps, pairs, structs, PPtrs and TypelessData.
- Class names come from the TypeTree root (for example `AssetBundle`,
  `AudioClip`, `Sprite`, `Texture2D`, `MonoBehaviour`, `Shader`).
- 102 sampled real bundles / 6,491 objects decoded with zero failures and zero
  undecoded objects.
- Direct scalar/string field edits on decoded objects:
  `m_Name`, `m_Container[0].first`, `m_Container[0].second.preloadSize`,
  `m_Frequency`, `m_Length`, etc.
- Edited write-back: dirty objects are re-encoded, the SerializedFile is
  rebuilt (8-byte object alignment, updated `ObjectInfo` and header), and the
  archive is repacked with modified SerializedFile nodes. Resource nodes stay
  byte-identical.

Naming rule: the loaded bundle class is `AssetBundle` (fixed); serialized
Unity class names are strings on objects. Internal class names follow Unity
Editor names (`ArchiveStorageHeader`, `ArchiveStorageReader`,
`ArchiveStorageCreator`, `SerializedFile`, `TypeTreeNode`, `Lz4Decompressor`,
`LzmaDecompressor`). Raw pointers only; no smart pointers.

Byte buffers follow Unity's convention: owned storage uses
`unityasset::Buffer` (raw pointer, size, capacity; no `std::vector<uint8_t>`),
and non-owning parameters use raw pointer + length
(`const uint8_t* data, size_t size`, `void* dst, uint64_t size`, etc.).

Not yet implemented: array resizing/object add/remove, stripped-TypeTree
class schemas, compressed edited output (output is uncompressed), recomputing
the blocks-info hash, legacy `UnityWeb`/`UnityRaw`/`UnityArchive` containers,
and Unity-load verification of edited bundles.

## Repository layout

| Path | Purpose |
|---|---|
| `include/unityasset/unityasset.h` | Public C ABI exposed by the DLL |
| `src/UnityAssetBundle/` | DLL: archive header/reader/creator, `Buffer`, `AssetBundle`, `SerializedFile`, generic TypeTree values, compression, version data |
| `src/UnityAssetBundle.Cli/` | Console driver linked against the DLL import library |
| `tests/` | Smoke, real-bundle round-trip and object edit/write-back tests |
| `third_party/lzma/` | Public-domain LZMA decoder from the LZMA SDK |
| `tools/extract_common_strings.py` | Regenerates the editor's shared TypeTree string buffer include from the local IDA bridge |
| `docs/` | Architecture, roadmap, format specs, RE method, evidence and ADRs |

## Build

Requirements:

- Visual Studio 2022 with the **Desktop development with C++** workload
- Windows 10/11 SDK
- x64 configuration

Open `UnityAssetBundle.sln` and build `Debug|x64` or `Release|x64`, or run:

```powershell
& "C:\Program Files\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" `
  UnityAssetBundle.sln /m /p:Configuration=Debug /p:Platform=x64
```

Outputs:

```text
build\x64\<Configuration>\UnityAssetBundle.dll
build\x64\<Configuration>\UnityAssetBundle.lib
build\x64\<Configuration>\unityasset-cli.exe
```

## CLI

```text
unityasset-cli version
unityasset-cli inspect <bundle>
unityasset-cli extract <bundle> <output-dir>
unityasset-cli rewrite <bundle> <output>
unityasset-cli repack <bundle> <output>
unityasset-cli files <bundle>
unityasset-cli objects <bundle> [file-index]
unityasset-cli get <bundle> <file-index> <path-id> <field-path>
unityasset-cli dump <bundle> <file-index> <path-id> [max-array-items]
unityasset-cli set <bundle> <file-index> <path-id> <field-path> <value> <output>
```

Examples:

```powershell
unityasset-cli files bundle.unity3d
unityasset-cli objects bundle.unity3d
unityasset-cli get bundle.unity3d 0 1 m_Name
unityasset-cli get bundle.unity3d 0 1 "m_Container[0].first"
unityasset-cli dump bundle.unity3d 0 1 8
unityasset-cli set bundle.unity3d 0 1 m_Name "edited/bundle.unity3d" edited.unity3d
```

`set` edits one primitive or string field and writes the bundle with
uncompressed repack; the output path may equal the input for in-place editing.
Resource nodes (`.resS`, `.resource`, `.assets`) are kept byte-identical.

## Tests

```powershell
powershell -ExecutionPolicy Bypass -File tests\smoke.ps1 -Configuration Debug
powershell -ExecutionPolicy Bypass -File tests\roundtrip.ps1 -Configuration Release
powershell -ExecutionPolicy Bypass -File tests\object-edit.ps1 -Configuration Release
```

All three scripts read real bundles from
`D:\work\DDSJ_IL2CPP_NeiWang2\斗道世界_Data\StreamingAssets\res` as read-only
input (override with `-SourceRoot`). Every generated file goes under
`artifacts\` inside the workspace and is gitignored.

`tests\object-edit.ps1` covers:

- `battle_shoujinv.unity3d`: field listing/reading, chained string/number
  edits on the `AssetBundle` object, reload checks, untouched `AudioClip`
  fields, untouched resource node.
- `audio_sence_dongtaicheng.unity3d`: int/float edits and in-place writeback.
- `m_29_attack.unity3d`: 74 objects decoded, `Sprite.m_Name` edit, 64 MiB
  `.resS` preserved.

## Branch policy

Each Unity version is developed on its own branch. This branch is allowed to
depend on the exact layouts, class IDs and serialization rules of Unity
2022.3.74f1 (including its shared TypeTree string table). A new Unity version
gets a new branch and re-verified evidence/data.

## Documentation

- [Architecture](docs/architecture.md)
- [Roadmap](docs/roadmap.md)
- [Reverse-engineering method](docs/reverse-engineering.md)
- [Testing strategy](docs/testing.md)
- [UnityFS format notes](docs/formats/unityfs.md)
- [SerializedFile and object format notes](docs/formats/serialized-file.md)
- [Evidence log](docs/evidence/2022.3.74f1/README.md)
- [ADR 0001: C++ DLL with C ABI and console driver](docs/decisions/0001-cpp-dll-and-cli.md)
- [ADR 0002: Unity Editor naming](docs/decisions/0002-unity-editor-naming.md)
- [ADR 0003: Raw pointers and explicit ownership](docs/decisions/0003-raw-pointers.md)
- [ADR 0004: Read-only game assets and workspace-local temp files](docs/decisions/0004-workspace-temp-and-readonly-assets.md)
- [ADR 0005: AssetBundle session, object model and edited write-back](docs/decisions/0005-serialized-object-edit-writeback.md)
- [ADR 0006: Byte buffer conventions (Buffer + raw pointer/length)](docs/decisions/0006-buffer-conventions.md)
