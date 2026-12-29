# UnityAssetBundle

A from-scratch C++20 reader and writer for Unity AssetBundles, built from
evidence recovered from the Unity Editor binaries.

- **Current branch:** `unity/2022.3.74f1`
- **Target editor:** Unity 2022.3.74f1 (Windows x64)
- **Primary deliverable:** `UnityAssetBundle.dll`
- **Test/driver deliverable:** `unityasset-cli.exe`

The workflow is **read in, write back**: open a bundle, inspect or extract its
nodes, and write the archive again in place or to a new file.

## Status

Milestone 1 (UnityFS container layer) is implemented and tested against real
bundles produced for Unity 2022.3.74f1:

- `UnityFS` header, block table and directory table parsing.
- Blocks info and data block compression: none, LZ4, LZ4HC and LZMA.
- Streamed LZMA data blocks (full-block decode).
- Blocks info at the front or end of the file, including 16-byte data padding.
- Node extraction.
- Preserved write-back (byte-identical on tested bundles).
- Repacked write-back with uncompressed blocks and blocks info.
- In-place write-back through a temporary file.

SerializedFile metadata and object decoding are the next milestone. Legacy
`UnityWeb`, `UnityRaw` and `UnityArchive` containers are not implemented.
See [Roadmap](docs/roadmap.md) and [Format notes](docs/formats/unityfs.md).

## Repository layout

| Path | Purpose |
|---|---|
| `include/unityasset/unityasset.h` | Public C ABI exposed by the DLL |
| `src/UnityAssetBundle/` | DLL implementation: `ArchiveStorageHeader`, `ArchiveStorageReader`, `ArchiveStorageCreator`, `Compression` |
| `src/UnityAssetBundle.Cli/` | Console driver linked against the DLL import library |
| `tests/` | Smoke and real-bundle round-trip test scripts |
| `third_party/lzma/` | Public-domain LZMA decoder from the LZMA SDK |
| `docs/` | Architecture, roadmap, format specs, RE method and evidence |
| `UnityAssetBundle.sln` | Visual Studio 2022 solution |

Internal class and method names follow the corresponding Unity Editor names
where they map one-to-one. The project uses raw pointers and explicit
ownership; no smart pointers.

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
```

- `inspect` prints the UnityFS header, archive flags, block table and nodes.
- `extract` decompresses every node into `<output-dir>` after path
  sanitization.
- `rewrite` writes the preserved layout (byte-identical on tested bundles).
- `repack` rebuilds the container with uncompressed blocks and blocks info;
  node bytes are unchanged.
- `rewrite` and `repack` accept the input path as the output path.

## Tests

```powershell
powershell -ExecutionPolicy Bypass -File tests\smoke.ps1 -Configuration Debug
powershell -ExecutionPolicy Bypass -File tests\roundtrip.ps1 -Configuration Release
```

`tests\roundtrip.ps1` reads real bundles from
`D:\work\DDSJ_IL2CPP_NeiWang2\斗道世界_Data\StreamingAssets\res` as read-only
input (override with `-SourceRoot`). All generated files go under
`artifacts\roundtrip-test\` inside the workspace and are gitignored.

## Branch policy

Each Unity version is developed on its own branch. This branch is allowed to
depend on the exact layouts, class IDs and serialization rules of Unity
2022.3.74f1. Do not add silent multi-version fallbacks here; a new Unity
version gets a new branch and re-verified evidence.

## Documentation

- [Architecture](docs/architecture.md)
- [Roadmap](docs/roadmap.md)
- [Reverse-engineering method](docs/reverse-engineering.md)
- [Testing strategy](docs/testing.md)
- [UnityFS format notes](docs/formats/unityfs.md)
- [Evidence log](docs/evidence/2022.3.74f1/README.md)
- [ADR 0001: C++ DLL with C ABI and console driver](docs/decisions/0001-cpp-dll-and-cli.md)
- [ADR 0002: Unity Editor naming](docs/decisions/0002-unity-editor-naming.md)
- [ADR 0003: Raw pointers and explicit ownership](docs/decisions/0003-raw-pointers.md)
- [ADR 0004: Read-only game assets and workspace-local temp files](docs/decisions/0004-workspace-temp-and-readonly-assets.md)
