# Evidence log — Unity 2022.3.74f1

## Target snapshot

Recorded 2026-12-29:

| Item | Observed value |
|---|---|
| `Unity.exe` | `D:\Program Files\Unity\2022.3.74f1\Editor\Unity.exe` |
| `Unity.exe` size | 76,665,256 bytes |
| `Unity.exe` SHA-256 | `2D530E8068500BB936B1401FACDF7CC97E67C1B536EF7BDDF5BEB5FC3A39C5A4` |
| `Unity.exe` last write (UTC) | `2026-06-09T02:09:53.7283550Z` |
| IDA input | same path as above |
| IDB | `D:\Program Files\Unity\2022.3.74f1\Editor\Unity.exe.i64` |
| IDA image base | `0x140000000` |
| Functions in IDA status | 151,601 |
| Segments in IDA status | 7 |
| Hex-Rays available | `true` |
| Bridge `/status` input string | `D:\Program Files\Unity\2022.3.74f1\Editor\Unity.exe` |

The hash and size pin the addresses in this evidence log to the recorded
`Unity.exe`. If either differs, re-check the evidence before using these
anchors.

## Candidate anchors

Names below were read from the IDB symbol table through the bridge. Behavior
is unconfirmed.

| Address | Symbol (demangled) | Verification status |
|---|---|---|
| `0x1416b9d40` | `LoadFromFile(basic_string, uint, VFS::FileSize)` | Name only |
| `0x1416a6100` | `AssetBundleLoadFromFileAsyncOperation::Execute` | Name only |
| `0x1416a8410` | `AssetBundleLoadFromFileAsyncOperation::LoadArchiveJob` | Name only |
| `0x14100e960` | `Lz4Decompressor::DecompressMemory` | Name only |
| `0x14100e9e0` | `LzmaDecompressor::DecompressMemory` | Name only |
| `0x1412889d0` | `SerializedFile::ReadMetadata<...>` | Name only |
| `0x141289e10` | `SerializedFile::ReadMetadata<...>` | Name only |
| `0x14128b210` | `SerializedFile::SerializedType::ReadType<...>` | Name only |
| `0x14127d820` | `TypeTreeIO::ReadTypeTree` | Name only |
| `0x142cd9c60` | `BuildAssetBundleArchiveFile` | Name only |
| `0x141f79190` | `AssetBundleBuilder::BuildCustomAssetBundle` | Name only |

## Findings

None recorded yet. Use the template in
[../../reverse-engineering.md](../../reverse-engineering.md#recording-a-finding).
