# Roadmap

Each milestone ends with tests and updated format/evidence docs. A milestone
is not complete because code compiles; its exit criterion is the gate.

## Milestone 0 — Repository foundation

- [x] Initialize Git with branch `unity/2022.3.74f1`
- [x] Write architecture, roadmap, RE and testing docs
- [x] Create Visual Studio solution: C++ DLL + console driver
- [x] Public C ABI and CLI; smoke/round-trip tests

## Milestone 1 — UnityFS container read, raw extract, write-back

- [x] Header, flags, block-info/data offsets and alignment
- [x] Block and directory tables (10-byte entries, 24-byte v22 nodes)
- [x] none / LZ4 / LZ4HC / LZMA decompression, including streamed LZMA
- [x] `inspect`, `extract`, `rewrite` (byte-identical), `repack`
- [x] Real-bundle tests on LZ4HC, streamed-LZMA and 9-block mixed bundles
- [ ] Recompute the blocks-info hash and verify Unity loads repacked bundles
- [ ] Legacy `UnityWeb` / `UnityRaw` / `UnityArchive` containers (not needed
      for the current corpus)

## Milestone 2 — SerializedFile metadata and TypeTrees (v22)

- [x] 48-byte big-endian header; metadata/data layout; endianness flag
- [x] Metadata: unity version, target platform, type table, object table,
      script/external/reference-type/user-info sections
- [x] `SerializedFile::ObjectInfo` and `SerializedFile::ObjectData`
- [x] TypeTree blob parsing, node tree, local string offsets
- [x] 2022.3.74f1 shared TypeTree string table (CommonStringTable) embedded
      and verified
- [x] `files`, `objects`, `dump` CLI/API
- [x] 102-bundle scan: 6,491 objects parsed, zero failures/undecoded
- [ ] Older serialized-file versions and legacy remapping
- [ ] Stripped-TypeTree class schema fallback (current corpus has TypeTrees)

## Milestone 3 — Object decoding, editing and write-back

- [x] Generic TypeTree value reader/writer for primitives, strings, arrays,
      maps, pairs, structs, PPtrs and TypelessData
- [x] Byte-exact decode/re-encode of all 74 objects in the large sample and
      the other two named bundles
- [x] `AssetBundle` class (fixed name) with parsed `SerializedFile` list and
      object lookup by file index + path ID
- [x] Direct primitive/string field edits via field path
      (`m_Name`, `m_Container[0].first`, ...), `get`/`set` CLI/API
- [x] Rebuild SerializedFile (8-byte object alignment, updated ObjectInfo
      and header) and repack modified nodes into the archive
- [x] Edited write-back tests: `AssetBundle`, `AudioClip`, `Sprite`; in-place
      writes; resource nodes preserved
- [ ] Array resizing, object add/remove, new references / TypeTree changes
- [ ] Typed convenience views for `AssetBundle::AssetInfo`, `Sprite`, etc.
      beyond the generic TypeTree tree
- [ ] Edit through object classes without TypeTrees (schemas)

## Milestone 4 — Assets, streams and verification

- [ ] Typed asset exports (texture payload, mesh geometry, audio streams,
      text bytes) using the VFS/resource-stream mapping
- [ ] Compression-writing for edited bundles (LZ4HC / LZMA) instead of
      uncompressed output
- [ ] Unity Editor/runtime load verification of edited bundles
- [ ] Blocks-info hash semantics

## Milestone 5 — Hardening and corpus coverage

- [ ] Larger corpus scan for object decode/encode edge cases
- [ ] Corrupt-input and fuzz tests for SerializedFile/TypeTree parsers
- [ ] Document unsupported features (encryption, custom forks)
- [ ] Complete branch format notes and evidence promotion

## Branching for another Unity version

1. Create `unity/<version>` from the agreed base.
2. Record the new editor binary fingerprint and open a matching IDB.
3. Re-run anchor discovery; addresses and some layouts will differ.
4. Extract that version's CommonStringTable buffer into version data.
5. Re-run all suites against bundles built for that version.
