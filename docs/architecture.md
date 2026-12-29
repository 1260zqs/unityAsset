# Architecture

## Goals

1. Read AssetBundles produced for the branch's Unity version (initially
   Unity 2022.3.74f1).
2. Write bundles back: first losslessly, then after controlled edits.
3. Keep every format decision traceable to Unity Editor code or a test.
4. Ship the parser as a self-contained Windows x64 DLL with a stable C ABI.
5. Exercise the DLL through a separate console executable.

## Non-goals for this branch

- Reading bundles from arbitrary other Unity versions.
- Supporting game-specific encryption or modified bundle formats unless they
  are explicitly brought into scope.
- Depending on AssetStudio, AssetsTools.NET, UnityPy or similar parsers.

## Layering

Each layer has a small model and does not reach through to lower layers for
format logic.

```text
+--------------------------------------------------------------+
| CLI (unityasset-cli.exe)                                     |
+------------------------------+-------------------------------+
| C API (include/unityasset/unityasset.h)                      |
+------------------------------+-------------------------------+
| Session / diagnostics                                        |
|   Bundle  ->  SerializedFile  ->  TypeSystem  ->  Assets     |
|      \             |                  |              |       |
|       +------------+-------- VFS ----+--------------+       |
|                              |                               |
|                         IO + compression                     |
+--------------------------------------------------------------+
| File / memory sources                                        |
+--------------------------------------------------------------+
```

### Bundle layer

Owns the container format (starting with the `UnityFS` family). Reads the
header, block information, block table and node table, and exposes node
contents as streams. When writing, it can copy unchanged blocks verbatim or
rebuild the container from node data.

### SerializedFile layer

Owns the serialized-file metadata: header, type table, object table,
externals, reference types, user information and AssetBundle metadata, plus
type-tree blobs where present. It exposes object ranges without interpreting
class layouts.

### TypeSystem layer

Turns type-tree metadata (embedded or referenced) into field layouts and reads
serialized values with alignment rules. For bundles with stripped type trees,
version-specific class schemas provide the layout. Schemas live behind the
same type interface as recovered type trees.

### Assets layer

Maps typed objects to useful models (`TextAsset`, `Texture2D`, `Mesh`, etc.).
Raw object bytes always remain available so an unsupported class can still be
inspected, copied or retained unchanged.

### VFS layer

Presents bundle nodes and external files as one path space. Serialized files
can reference streamed resource nodes such as texture, audio and mesh data
streams; object readers ask the VFS for those ranges by path.

## DLL boundary

- Language: C++20, compiled as `UnityAssetBundle.dll`.
- Public surface: `extern "C"` functions in
  `include/unityasset/unityasset.h`.
- No STL types, exceptions or C++ objects cross the DLL boundary.
- Opaque handles: a context owns errors and open bundle state. Callers must
  destroy handles with their matching close/destroy function.
- Strings are UTF-8 (`const char*`); paths are converted to UTF-16 internally
  on Windows.
- All entry points catch exceptions and convert them to `ua_status` values.
- CLI links against `UnityAssetBundle.lib` (import library); the DLL is placed
  beside the executable in `build\x64\<Configuration>`.

The C ABI is intentionally small at scaffold stage and will grow only as
features land.

## Read pipeline

```text
file -> bundle container -> node table -> VFS
                                   |
                                   v
                            SerializedFile metadata
                                   |
                     +-------------+-------------+
                     v                           v
              embedded type tree          class schema fallback
                     +-------------+-------------+
                                   v
                          typed object reader -> asset model
```

## Write-back pipeline

Write-back has three levels, each with its own test bar:

1. **Byte-preserving copy** — parse, make no changes, emit identical file
   bytes. The first writer target; guarantees parser offsets and size fields
   are understood.
2. **Unchanged repack** — rebuild container blocks from node bytes and emit a
   bundle that extracts to byte-identical nodes. Locks down the container
   writer independently of compression details.
3. **Edited rewrite** — modify a parsed object or node, re-serialize changed
   objects, rebuild affected nodes and blocks, and emit a bundle that Unity
   loads with the expected values.

The model retains both parsed values and raw slices so unchanged objects can
be copied without being re-serialized.

## Initial source layout

```text
include/unityasset/unityasset.h          public C ABI
src/UnityAssetBundle/                    DLL sources
src/UnityAssetBundle.Cli/                console driver
tests/                                   smoke tests, later fixtures
docs/formats/                            recovered format specifications
docs/evidence/2022.3.74f1/               evidence notes for this branch
```

Implementation subfolders inside the DLL project will be added as each layer
is recovered; there is no placeholder code for unimplemented parsers.
