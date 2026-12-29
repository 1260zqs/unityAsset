# UnityAssetBundle

A from-scratch C++20 reader and writer for Unity AssetBundles, built from
evidence recovered from the Unity Editor binaries.

- **Current branch:** `unity/2022.3.74f1`
- **Target editor:** Unity 2022.3.74f1 (Windows x64)
- **Primary deliverable:** `UnityAssetBundle.dll`
- **Test/driver deliverable:** `unityasset-cli.exe`

The intended workflow is **read in, write back**: open a bundle, inspect or
extract its contents, optionally modify them, and write a valid bundle again.
The project is at the scaffold stage; no bundle format parsing is implemented
yet.

## Repository layout

| Path | Purpose |
|---|---|
| `include/unityasset/` | Public C ABI header exposed by the DLL |
| `src/UnityAssetBundle/` | DLL implementation |
| `src/UnityAssetBundle.Cli/` | Console driver linked against the DLL import library |
| `tests/` | Smoke tests and (later) fixtures and round-trip tests |
| `docs/` | Architecture, roadmap, format notes, RE method and evidence |
| `UnityAssetBundle.sln` | Visual Studio 2022 solution |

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
build\x64\Debug\UnityAssetBundle.dll
build\x64\Debug\UnityAssetBundle.lib
build\x64\Debug\unityasset-cli.exe
```

Run the smoke test:

```powershell
powershell -ExecutionPolicy Bypass -File tests\smoke.ps1 -Configuration Debug
```

## CLI status

```text
unityasset-cli version
unityasset-cli inspect <bundle>
```

`version` works. `inspect` currently validates that the file can be opened and
then reports `not implemented`; parsing arrives with Milestone 1.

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
- [Format notes](docs/formats/README.md)
- [Evidence log](docs/evidence/2022.3.74f1/README.md)
- [ADR 0001: C++ DLL with C ABI and console driver](docs/decisions/0001-cpp-dll-and-cli.md)
