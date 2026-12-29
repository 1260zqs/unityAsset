# SerializedFile metadata and objects

- **Target:** Unity 2022.3.74f1
- **Status:** Not yet recovered
- **Owning layers:** SerializedFile, TypeSystem
- **Entry anchors to investigate:**
  - `SerializedFile::ReadMetadata<...>` @ `0x1412889d0` and `0x141289e10`
  - `SerializedFile::SerializedType::ReadType<...>` @ `0x14128b210`
  - `TypeTreeIO::ReadTypeTree` @ `0x14127d820`
  - `SerializedFileFormatVersion` appears as a parameter type across readers
  - Build-side comparison: `BuildAssetBundleArchiveFile` @ `0x142cd9c60`

## Preliminary map (unverified)

A serialized file inside a bundle is expected to contain a header, versioned
metadata, a type table, an object table, external references, optional type
trees and an object data area. Bundles built for players may omit type trees,
so object decoding will need both a generic type-tree reader and
version-specific class schemas. **None of these details are accepted yet.**

## Questions for Milestone 2

### Header and versioning

- What is the exact header layout and metadata offset for this build?
- Which serialized-file version does 2022.3.74f1 emit for AssetBundles?
- Which older versions, if any, must this branch read?
- Where does metadata live (front/end), and how is alignment handled?
- How are endianness and platform/target encoded?

### Metadata

- Type table: class ID, script ID/type handling, hash, type-tree availability.
- Object table: path ID, byte start, byte size, type index, alignment rules,
  and whether offsets are 32- or 64-bit in this version.
- External references: path, GUID, type, file name.
- Reference types and their type trees.
- User information and AssetBundle metadata.
- Script table: local identifiers, script metadata and mapping to MonoScript
  or assembly/namespace/class.

### Type trees

- Blob header and flags; string buffer layout.
- Node record layout for this format version.
- Meaning of type flags, byte sizes, indices, metadata flags and reference
  hash.
- How minimal vs full type trees differ and which classes omit fields.
- Common string buffer status and handling.
- Which objects carry type trees when built with and without
  `DisableWriteTypeTree`.

### Objects

- Byte-range validation and alignment of object data.
- Root value layout; whether an object payload is wrapped or starts at byte 0.
- Special handling for `MonoBehaviour`, `MonoScript`, `AssetBundle` and
  `AssetBundleManifest`.
- Which class layouts must be hand-written for bundles with stripped type
  trees.

## Recovered specification

_To be filled once evidence notes are recorded._

| Field | Offset | Size | Meaning |
|---|---|---|---|
| — | — | — | Not yet recovered |
