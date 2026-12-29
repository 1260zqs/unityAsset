# ADR 0002: Internal names align with Unity Editor names

- **Status:** Accepted
- **Date:** 2026-12-29

## Context

Format behavior is recovered from Unity 2022.3.74f1 Editor code. The IDB
provides class and method names such as `ArchiveStorageHeader`,
`ArchiveStorageReader`, `ArchiveStorageCreator`, `BlocksInfo`,
`StorageBlock`, `DirectoryInfo`, `Node`, `CompressionType` and
`Lz4Decompressor`. Using different internal names makes it harder to compare
our code and notes with the decompiled functions.

## Decision

When a class, structure, method or enum corresponds directly to a Unity
Editor construct, use the same name. Observed method roles keep the Unity
method name too:

- `ArchiveStorageHeader::GetHeaderSize`, `GetBlocksInfoOffset`,
  `GetDataOffset`, `GetBlocksInfoSize`, `GetDirectoryInfoSize`.
- `ArchiveStorageReader::Initialize`, `ReadBlock`, `ReadNode`.
- `Lz4Decompressor::DecompressMemory`,
  `LzmaDecompressor::DecompressMemory`.

Adaptations are limited to C++ language mechanics: the `unityasset`
namespace, references instead of raw Unity pointers, `std::filesystem::path`
for paths, and the public C ABI (`ua_*`). New names are invented only for
code with no Unity counterpart, such as the public C API or CLI helpers.

## Consequences

- Evidence notes, decompiled code and implementation use one vocabulary.
- We copy names and behavior facts, not Unity implementation code.
- When Unity behavior is uncertain, the matching method name makes the open
  question easy to trace back to an IDA anchor.
