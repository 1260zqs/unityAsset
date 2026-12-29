# Roadmap

Each milestone ends with tests and updated format/evidence docs. A milestone
is not complete because code compiles; its exit criterion is the gate.

## Milestone 0 — Repository foundation

- [x] Initialize Git with branch `unity/2022.3.74f1`
- [x] Write architecture, roadmap, RE and testing docs
- [x] Create Visual Studio solution: C++ DLL + console driver
- [x] Public C ABI and CLI
- [x] Smoke and round-trip test scripts; Debug/Release builds verified with MSBuild

## Milestone 1 — UnityFS container read, raw extract, write-back

Implemented for the UnityFS container used by the current corpus:

- [x] Recover header fields, version limit, header sizing and alignment from
      `ArchiveStorageReader::ReadHeader` / `ArchiveStorageHeader::GetHeaderSize`.
- [x] Recover block-info placement (`0x80`), data alignment (`0x200`) and
      flag semantics.
- [x] Recover blocks table (16-byte hash, count, 10-byte entries) and
      directory table (node count, `offset/size/flags/path`).
- [x] Implement none, LZ4/LZ4HC and LZMA decompression, including full-block
      decoding of streamed LZMA blocks.
- [x] CLI `inspect`, `extract`, `rewrite`, `repack`; safe extraction paths;
      in-place write-back through a workspace-local `.tmp` file.
- [x] Preserved writer: byte-identical output on tested real bundles.
- [x] Repacked writer: uncompressed blocks + blocks info; extracted nodes
      byte-identical to source.
- [x] Real-bundle tests: small LZ4HC bundle and large streamed-LZMA bundle;
      header scan of all 9,824 `.unity3d` files in the read-only game corpus.
- [ ] Confirm blocks-info hash semantics and verify a repacked bundle loads
      in Unity (only needed if stale hash matters or Unity-load validation is
      required; see `docs/formats/unityfs.md` open questions).
- [ ] Legacy `UnityWeb` / `UnityRaw` / `UnityArchive` containers — not needed
      for the current game corpus.

## Milestone 2 — SerializedFile metadata and type trees

Work:

- Recover header and metadata layout for the serialized-file version emitted
  by 2022.3.74f1 (extracted nodes from the current corpus are the first real
  samples).
- Parse type table, object table, externals, reference types, user info and
  AssetBundle metadata.
- Parse embedded type-tree blobs (nodes, string buffer, reference types).
- CLI: `inspect-sf`, `dump-metadata`.

Exit criteria:

- Every fixture SerializedFile parses; object ranges are in bounds and type
  trees account for object sizes where expected.
- Format notes carry function anchors and struct layouts validated by tests.

## Milestone 3 — Object decoding

Work:

- Generic type-tree value reader with alignment and all observed node types.
- Class schemas for stripped type trees, starting with `AssetBundle`,
  `AssetBundleManifest`, `TextAsset`, `Texture2D`, `Sprite`, `Mesh`,
  `AudioClip`, `Shader`, `Material`, `GameObject`, `Transform` and
  `MonoBehaviour` (with type tree first).
- Object writer sufficient to re-emit unchanged objects and then edited
  objects.

Exit criteria:

- Extracted objects from the real corpus reveal their types and names.
- Unchanged object re-serialization reproduces original object bytes.
- Edited rewrite passes Unity load verification (Milestone 4).

## Milestone 4 — Assets, streams, CLI and edited write-back

Work:

- Resolve streamed resource data (VFS paths plus offsets/sizes) for `.resS`,
  `.resource` and related nodes.
- Typed asset models and exports. Initial scope to confirm:
  raw + metadata for all supported classes; decoded text; texture and audio
  payload handling; mesh geometry.
- CLI: `extract`, `dump`, `replace`/`repack` commands for round-trip tests.
- Unity-driven verification harness.

Exit criteria:

- Golden fixtures pass extraction checks against values recorded from Unity.
- Edited bundles load in Unity with the expected changed values.

## Milestone 5 — Hardening and corpus coverage

- Expand class coverage from real target bundles.
- Add robustness tests for corrupt counts, overlapping ranges, bad offsets,
  invalid string encodings and compressed-size lies.
- Document unsupported features (for example encryption or custom forks).
- Publish branch format notes for all implemented layers.

## Branching for another Unity version

1. Create `unity/<version>` from the agreed base.
2. Record the new editor binary fingerprint and open a matching IDB.
3. Re-run anchor discovery; addresses and some layouts will differ.
4. Re-run the suite against bundles built for that version.
5. Keep version-specific constants and schemas explicit in that branch.
