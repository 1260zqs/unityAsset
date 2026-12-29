# ADR 0005: `AssetBundle` session, SerializedFile object model and edited write-back

- **Status:** Accepted
- **Date:** 2026-12-29

## Context

Unity 2022.3.74f1 bundles in the current corpus contain one SerializedFile
node (version 22) plus resource nodes. All sampled SerializedFiles have
TypeTrees enabled and metadata/object data in little-endian order under a
big-endian 48-byte header. The next required capability is to expose an
`AssetBundle` class, keep `SerializedFile::ObjectInfo` per object, decode
objects by class name, edit an object field directly, and write the edited
object back to a bundle file.

Naming constraints from the project owner:

- The top-level loaded bundle class is named `AssetBundle` and must not be
  renamed (for example to `AssetBundleFile`).
- Internal names align with Unity Editor names where they map directly.

## Decision

### Model and naming

- `AssetBundle` is the loaded bundle wrapper. It owns `ArchiveStorageReader*`
  (raw pointer, explicit `new`/`delete`), a `std::vector<SerializedFile>`, and
  maps SerializedFiles to archive node indices.
- `SerializedFile` contains nested `SerializedType`, `ObjectInfo` and
  `ObjectData`. Serialized Unity class names (`"AssetBundle"`, `"AudioClip"`,
  `"Sprite"`, ...) are strings taken from the TypeTree root node (or a small
  class-ID fallback table when no type tree exists); there is no second C++
  class named `AssetBundle`.
- `AssetBundle::Load` opens the archive, skips resource nodes (`*.resS`,
  `*.resource`, `*.assets`), reads remaining nodes and parses them as
  `SerializedFile`.
- Object values use a generic `ObjectValue` tree (`Primitive`, `String`,
  `Array`, `Struct`) driven by `TypeTreeNode`. Unchanged primitive/string
  bytes are retained for exact re-serialization.

### TypeTree strings

- Offsets with bit `0x80000000` resolve into the version-specific editor
  CommonStringTable buffer; other offsets resolve in the TypeTree's local
  string buffer.
- The 2022.3.74f1 common buffer (112 strings, 1,209 bytes, starting `AABB`)
  was extracted from `CommonStringTable::StaticInitialize` @ `0x140c223a0`
  and is compiled into the DLL as `VersionData_CommonStrings.inc`.
- `tools/extract_common_strings.py` regenerates the include from the local
  IDA bridge; the generated file is committed and pinned by source hash.

### Editing

- `SerializedFile::SetField(object, path, value)` resolves paths such as
  `m_Name`, `m_Container[0].first` or
  `m_Container[0].second.preloadSize` through the TypeTree and modifies a
  primitive or string value in the `ObjectValue` tree.
- The object is marked dirty. `AssetBundle::HasEdits()` reports pending edits.
- Current scope is primitive and string fields. Array resizing, object
  add/remove, new references and TypeTree changes are not supported yet.
- Objects that fail TypeTree decode keep their raw bytes (`decoded=no`) and
  cannot be edited, but do not prevent bundle load.

### Write-back

- `SerializedFile::Serialize()` follows the behavior seen in
  `SerializedFile::UpdateObjectDataAndWrite` and `FinishWriting`:
  - Re-encode dirty objects; copy raw bytes for others.
  - Write objects in existing map order with each object start aligned to 8
    bytes in the data section; update every `ObjectInfo` `byteStart` and
    `byteSize`.
  - Rebuild metadata as preserved `metadataPrefix` + regenerated object table
    + preserved `metadataSuffix`. Field edits keep the object entry count
    fixed (24 bytes per entry for v22), so metadata size and `dataOffset` stay
    unchanged.
  - Update header `metadataSize`, `fileSize`, `dataOffset`
    (`align16(48 + metadataSize)`) and preserve all other header bytes.
- `AssetBundle::WriteRepacked(output)` rebuilds dirty SerializedFiles and
  calls `ArchiveStorageCreator::RepackUncompressed(output, overrides)`, which
  packs directory nodes in directory order (replacement bytes for rebuilt
  SerializedFiles, original node bytes otherwise), recomputes node offsets
  and sizes, and writes uncompressed blocks of at most 64 MiB. The archive
  output is written through `<output>.tmp` and may replace the input path.
- `AssetBundle::WritePreserved` (and `UA_WRITE_PRESERVE`) refuses to write when
  edits are pending, so edits cannot be silently discarded.
- Output compression (LZ4HC/LZMA) is not yet re-applied; edited bundles are
  currently written uncompressed.

### C API

- `ua_context` owns `AssetBundle*` with a raw pointer.
- Added SerializedFile/object enumeration, field read/dump/set and object info
  calls. Returned strings are allocated with `malloc` and released with
  `ua_free`.
- Raw pointers only; no smart pointers.

## Consequences

- The bundle can be opened, inspected, edited and rewritten with one
  in-memory model and a single opaque API context.
- Unchanged objects keep their exact raw bytes; edited objects are re-encoded
  from the generic value tree and reloaded to validate field values.
- Edits currently change object data size only through strings/values, not
  through structural changes. Metadata size stays stable for these edits.
- Unity-load validation of edited bundles, recomputing the blocks-info hash,
  compressed edited output and stripped-TypeTree schemas remain follow-up
  work.
