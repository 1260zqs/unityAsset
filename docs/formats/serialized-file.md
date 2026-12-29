# SerializedFile metadata and objects

- **Target:** Unity 2022.3.74f1 (serialized file format version 22)
- **Status:** Confirmed for version 22 TypeTree-enabled files in the real
  corpus; generic object decode/re-encode and scalar/string edit write-back
  implemented
- **Owning classes:** `SerializedFile`, `SerializedFile::SerializedType`,
  `SerializedFile::ObjectInfo`, `SerializedFile::ObjectData`, `TypeTreeNode`,
  `ObjectValue`, `AssetBundle`
- **Evidence:** [Evidence log F-008..F-011](../evidence/2022.3.74f1/README.md)

All SerializedFiles inspected are version 22. Older versions are rejected by
this branch until evidence for them is added.

## 1. File layout and header

Header is **48 bytes, always big-endian** (`SerializedFile::ReadHeader`
@ `0x141297c60`, `SerializedFile::GetHeaderInfoFromData` @ `0x141293c00`).

| Offset | Size | Encoding | Meaning |
|---|---|---|---|
| `0x00` | 8 | raw | Reserved/legacy bytes; zero in observed samples; preserved by the writer |
| `0x08` | 4 | `u32` BE | Serialized file version (`22` = `0x16`) |
| `0x0C` | 4 | raw | Reserved; zero in observed samples; preserved |
| `0x10` | 8 | `u64` BE | `metadataSize` |
| `0x18` | 8 | `u64` BE | `fileSize` |
| `0x20` | 8 | `u64` BE | `dataOffset` |
| `0x28` | 8 | raw | Flags/endianness: low byte = 0 for little-endian metadata + object data, 1 for big-endian; upper bytes preserved |

Observed layout:

```text
[0, 48)                          header
[48, 48 + metadataSize)          metadata (endianness from header byte 0x28)
[48 + metadataSize, dataOffset)  zero padding; dataOffset = align16(48 + metadataSize)
[dataOffset, fileSize)           object data section
```

`metadataSize` and `fileSize` must fit the source bytes. The extracted node
size equals `fileSize`. Object `byteStart` values are relative to
`dataOffset`.

## 2. Metadata

Metadata is read/written in the endianness selected by header byte `0x28`
(little-endian for all observed bundles). The sequence below was confirmed
against `SerializedFile::ReadMetadata` (`0x141289e10`) and three real files;
the parser consumes exactly `metadataSize` bytes on all of them.

```text
unityVersion          C string            e.g. "2022.3.74f1"
targetPlatform        u32                 e.g. 19 (StandaloneWindows64)
enableTypeTree        u8                  (version >= 13) 1 in all observed files
typeCount             i32
SerializedType[typeCount]:
    classID           i32                 e.g. 142 AssetBundle, 83 AudioClip, 213 Sprite, 28 Texture2D
    isStrippedType    u8                  (version >= 16)
    scriptTypeIndex   i16                 (version >= 17) -1 when absent
    scriptID          16 bytes            only if classID == -1 or classID == 114 (MonoBehaviour) or scriptTypeIndex >= 0
    oldTypeHash       16 bytes
    if enableTypeTree:
        TypeTree blob (see 2.1)
        if version >= 21:
            refHashCount  i32
            refHashData   refHashCount * 4 bytes
objectCount           i32
ObjectInfo[objectCount]:
    (align to 4 bytes relative to metadata start)
    pathID            i64
    byteStart         u64                 relative to dataOffset
    byteSize          u32
    typeID            u32                 index into the type table
scriptCount           i32
Script[scriptCount]:
    fileIndex         i32
    (align to 4)      -- version >= 14
    localIdentifier   i64
externalCount         i32
FileIdentifier[externalCount]:
    tempEmpty         C string            (version >= 6; usually empty)
    guid              16 bytes
    type              i32
    path              C string
if version >= 20:
    refTypeCount      i32
    SerializedType[refTypeCount]          same SerializedType layout as above
userInformation       C string            empty in observed files
```

For version 22 each object entry is a fixed 24 bytes plus alignment padding.
`SerializedFile::ObjectInfo` keeps `pathID`, `byteStart`, `byteSize` and
`typeID`. Objects sit in ascending signed `pathID` order on disk, which is the
map iteration order used by Unity.

### 2.1 TypeTree blob

`TypeTreeIO::ReadTypeTree` @ `0x14127d820` calls
`TypeTreeShareableData::BlobRead` @ `0x141271d70` for version >= 12.
For version 22 the blob is:

```text
nodeCount             i32
if nodeCount > 0:
    stringBufferSize  i32
    nodes[nodeCount]  32 bytes each
    stringBuffer      stringBufferSize bytes (local NUL-terminated strings)
if version >= 21:
    refHashCount      i32
    refHashData       refHashCount * 4 bytes
```

Node record (32 bytes, metadata endianness):

| Offset | Size | Field |
|---|---|---|
| `0` | 2 | `version` u16 |
| `2` | 1 | `level` u8 |
| `3` | 1 | `typeFlags` u8 (`0x01` = array-like) |
| `4` | 4 | `typeStrOffset` u32 |
| `8` | 4 | `nameStrOffset` u32 |
| `12` | 4 | `byteSize` u32 |
| `16` | 4 | `index` u32 |
| `20` | 4 | `metaFlag` u32 |
| `24` | 8 | `refTypeHash` u64 |

Nodes are in pre-order; a node's children are the following nodes with higher
`level` until the next node with `level <=` its own level.

String offsets:

- High bit `0x80000000` set: low 31 bits are a byte offset into the shared
  `CommonStringTable` buffer for this editor version.
- High bit clear: byte offset into the blob's local `stringBuffer`.

The shared buffer was extracted from `CommonStringTable::StaticInitialize`
@ `0x140c223a0`: 112 strings, 1,209 bytes, starting with `"AABB"` at
`0x1439FB240`, SHA-256
`8ccbe81c4cb7091944fab427ba7be790149c04cbda941415cc24ff2f0729814b`.
It is compiled into the DLL as `VersionData_CommonStrings.inc` (generated by
`tools/extract_common_strings.py`). The local buffer is stored raw in each
TypeTree blob.

## 3. TypeTree value encoding

The generic object reader/writer follows the TypeTree. Observed object data
uses the metadata endianness (little-endian for all real samples).

### 3.1 Primitive and string values

| Type name | Encoding |
|---|---|
| `bool` | 1 byte (0/1) |
| `SInt8`, `UInt8`, `char` | 1 byte |
| `SInt16`, `short`, `UInt16`, `unsigned short` | 2 bytes |
| `SInt32`, `int`, `Type*`, `UInt32`, `unsigned int` | 4 bytes |
| `SInt64`, `long long`, `UInt64`, `unsigned long long`, `FileSize` | 8 bytes |
| `float` | 4-byte IEEE 754 |
| `double` | 8-byte IEEE 754 |
| `string` | `i32` byte count, that many bytes (text plus trailing NUL), then alignment |

A `string` node has an `Array` child with `typeFlags & 1`; its bytes are
padded to a 4-byte boundary when that Array node has `metaFlag & 0x4000`.

### 3.2 Arrays and structs

- A node with `typeFlags & 1` is itself an array-like node (for example
  `Array` and `TypelessData`). Its first child is `size` (`int`) and its
  second child is the element node. Encoding: `i32 count` followed by `count`
  elements.
- A container node such as `vector`, `map`, `set`, `staticvector` has a direct
  child named `Array` with `typeFlags & 1`. Encoding: `i32 count` from that
  Array child, followed by `count` copies of the Array's element node
  (`children[1]`), which may itself be a `pair` or struct.
- Other nodes with children are structs: children are encoded in order.
- After a node with `metaFlag & 0x4000` (`kAlignBytesFlag`), the stream
  advances to a 4-byte boundary. `0x8000` (`kAnyChildUsesAlignBytesFlag`) is
  informational. Other meta bits observed (`0x1`, `0x200000`) do not change
  binary layout.
- Array alignment is taken from the array node's own `metaFlag` (or the
  separate Array child's `metaFlag` for containers).

These rules decoded and re-encoded every object byte-for-byte in the three
main samples (78 objects total, including 74-object `m_29_attack` with 167-node
`Sprite` and 48-node `Texture2D` TypeTrees) and matched object sizes exactly.

### 3.3 Serializable `AssetBundle` object

The `AssetBundle` class (classID 142) appears in every observed bundle at
`pathID = 1`. Its TypeTree-level fields are:

- base `NamedObject`: `m_Name`
- `m_PreloadTable` (`vector<PPtr<Object>>`)
- `m_Container` (`map<string, AssetInfo>`)
- `m_MainAsset` (`AssetInfo`: `preloadIndex: int`, `preloadSize: int`,
  `asset: PPtr<Object>`)
- `m_RuntimeCompatibility` (`int`)
- `m_AssetBundleName` (`string`)
- `m_Dependencies` (`vector<string>`)
- `m_IsStreamedSceneAssetBundle` (`bool`)
- `m_ExplicitDataLayout` (`int`)
- `m_PathFlags` (`int`)
- `m_SceneHashes` (`map<string, string>`)

Example from `battle_shoujinv.unity3d`:

```text
pathID 1, byteStart 168, byteSize 248, typeID 1 (AssetBundle)
m_Name = "ui/audio/sfx/scene/battle_shoujinv.unity3d"
m_Container[0].first = "assets/application/builds/ui/audio/sfx/scene/battle_shoujinv.wav"
m_Container[0].second.preloadSize = 1
m_Container[0].second.asset = PPtr(fileID=0, pathID=-4781173986806725309)
```

The pointed-to object is `AudioClip` (classID 83, `pathID =
-4781173986806725309`).

## 4. Editing and write-back

### 4.1 In-memory model

Objects are decoded lazily during bundle load into `ObjectValue` trees. For
unchanged primitives and strings the original bytes are retained, so
re-serialization cannot drift. `SerializedFile::SetField(object, path, value)`
resolves paths like `m_Name`, `m_Container[0].first`, or
`m_Container[0].second.preloadSize` and replaces a primitive or string value;
the object is marked dirty. Array structure, struct layout and TypeTree are
unchanged. Current edit scope is primitive and string fields.

### 4.2 Rebuilding the SerializedFile

`SerializedFile::Serialize()` follows the behavior observed in
`SerializedFile::UpdateObjectDataAndWrite` @ `0x141299080` and
`SerializedFile::FinishWriting` @ `0x141292d20`:

1. Re-encode dirty objects; keep raw bytes for unmodified objects.
2. Write objects in object-table order (ascending `pathID`), aligning each
   object start to 8 bytes within the data section. Update every
   `ObjectInfo.byteStart` and `byteSize`.
3. Rebuild metadata as:
   `metadataPrefix` + `objectCount` + 24-byte-aligned object entries +
   `metadataSuffix`. The prefix/suffix bytes are preserved from the original
   file, so TypeTrees, script table, external references, reference types and
   user info are not re-encoded and stay byte-identical.
4. `dataOffset = align16(48 + newMetadataSize)`. Header `metadataSize`,
   `fileSize` and `dataOffset` are updated; other header bytes are preserved.
5. Layout: header + metadata + zero padding (or preserved original padding
   when sizes match) + data section.

For object-table entries, field edits keep the count and fixed 24-byte entry
size, so metadata size and `dataOffset` stay unchanged; only the data section
grows or shrinks. On the Python prototype the same rebuild reproduced the
three original SerializedFiles byte-for-byte before edits.

### 4.3 Rebuilding the AssetBundle archive

`AssetBundle::WriteRepacked(output)` (backing `ua_bundle_write(...,
UA_WRITE_REPACK)`):

1. For every `SerializedFile` with dirty objects, call `Serialize()` and keep
   the rebuilt bytes.
2. `ArchiveStorageCreator::RepackUncompressed(output, overrides)` packs all
   directory nodes in directory order: replacement bytes for rebuilt
   `SerializedFile` nodes, original decompressed bytes for other nodes
   (`.resS`, `.resource`, etc.). Node offsets and sizes are recomputed.
3. Block table is rebuilt as uncompressed blocks (<= 64 MiB each, `flags=0`);
   archive flags clear the low 6 compression bits and set `0x40` (blocks +
   directory combined). Header size fields and blocks-info hash (copied from
   the source) are updated as in the existing repack writer.
4. Output is written through `<output>.tmp` and replaces the destination;
   input and output may be the same path.

`AssetBundle::WritePreserved` refuses when any object has pending edits.

Observed checks:

- `battle_shoujinv.unity3d`: editing `AssetBundle.m_Name`,
  `m_Container[0].first`, and `m_Container[0].second.preloadSize` shrinks the
  TypeTree-serialized node; reload shows edited values, untouched `AudioClip`
  fields unchanged, `.resource` node byte-identical.
- `audio_sence_dongtaicheng.unity3d`: editing `AudioClip.m_Frequency` (int)
  and `m_Length` (float) in place through repeated `set` calls succeeds; the
  `.resource` node stays byte-identical.
- `m_29_attack.unity3d`: editing a `Sprite.m_Name` produces a 67.5 MiB
  uncompressed bundle; all 74 objects reload, and the 64 MiB `.resS` node
  stays byte-identical.

## 5. Real corpus validation

- 102 bundles sampled by size across the 9,824-bundle corpus: 102/102 parsed
  with zero failures and zero undecoded objects; 6,491 objects decoded.
- Classes seen in that sample: `Sprite` (4,230), `MonoBehaviour` (523),
  `GameObject` (519), `RectTransform` (519), `CanvasRenderer` (405),
  `AssetBundle` (102), `Texture2D` (94), `MonoScript` (69), `AudioClip` (17),
  `Material` (4), `Shader` (4), `VideoClip` (2), `TextAsset` (2),
  `CanvasGroup` (1).
- All sampled serialized files declare `unityVersion = "2022.3.74f1"`,
  target platform 19, and `enableTypeTree = 1`.

## 6. Open items / limits

- Only primitive and string field edits are implemented. Array resizing,
  adding/removing objects, changing TypeTrees, or changing references to
  newly added objects are not implemented.
- Objects in bundles with stripped TypeTrees remain raw (`decoded=no`); the
  current corpus is TypeTree-enabled. Hand-written class schemas are a later
  fallback.
- Only serialized file format version 22 is supported.
- Edited bundles have been reloaded with this implementation and decoded by
  it; loading an edited bundle in a Unity Editor/runtime process is still
  pending. The blocks-info hash is copied, not recomputed.
- MonoBehaviour custom managed-reference data is currently handled only as
  far as the generic TypeTree allows.
