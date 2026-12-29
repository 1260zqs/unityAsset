# Reverse-engineering method

## Target under analysis

| Item | Value |
|---|---|
| Unity version | 2022.3.74f1 (Windows x64) |
| Editor binary | `D:\Program Files\Unity\2022.3.74f1\Editor\Unity.exe` |
| IDA database | `D:\Program Files\Unity\2022.3.74f1\Editor\Unity.exe.i64` |
| Image base | `0x140000000` |
| IDA bridge documentation | `D:\app\IDA Pro 8.3\plugins\ida_bridge\ida_bridge.md` |
| Observed bridge endpoint | `http://127.0.0.1:13337` (runtime value; always rediscover) |

The IDB exposes about 151,601 functions, 7 segments and Hex-Rays pseudocode
for this build. The database lives beside the editor installation; treat it
as read-only from project tooling unless a deliberate naming/comment pass is
agreed.

Addresses in this repository are absolute IDA addresses at image base
`0x140000000`. When reading IDB function starts directly, subtract the image
base if RVA is required.

## Workspace and read-only inputs

- Real test bundles live at
  `D:\work\DDSJ_IL2CPP_NeiWang2\斗道世界_Data\StreamingAssets\res` and are
  **read-only input**. Never write, rename or delete anything there.
- All generated bundles, extracted nodes, logs or temporary files must live
  inside this workspace under gitignored paths (`artifacts/`, `.tmp/`,
  `scratch/`, `build/`). See ADR 0004.
- Bundle writes use `<output>.tmp` beside the requested output and replace the
  destination afterwards; tests keep outputs under `artifacts/`.

## Rules of evidence

1. **Primary evidence only.** A format claim is accepted from Unity Editor
   code, Unity-produced fixture bytes, or a test observation. Existing
   third-party parsers and wikis are not evidence for this branch.
2. **Names are leads, not proof.** PDB-derived function names, RTTI strings
   and adjacent helper names guide investigation. Confirm behavior by reading
   the code and testing a fixture.
3. **No cross-version inference.** Code and layouts in this branch apply to
   2022.3.74f1. Another Unity version gets another branch and fresh checks.
4. **Write down the observation.** Every accepted layout or rule lands in
   `docs/formats/` with at least one anchor and the test that exercises it.
5. **Prefer small, decodable functions.** Template instances, thunks and
   exception funclets can share readable names. Walk callers/callees and
   decompile the non-template root functions.
6. **Keep secrets and unrelated data out.** Evidence notes contain only
   format-relevant function names, addresses and short derived pseudocode.

## IDA bridge workflow

The bridge is plain HTTP on loopback. Discover its port with `/whoami` rather
than hard-coding it:

```powershell
$base = 'http://127.0.0.1:13337'
Invoke-RestMethod "$base/status"
Invoke-RestMethod "$base/names?like=AssetBundle&limit=40"
Invoke-RestMethod "$base/decompile?ea=0x1416b9d40"
Invoke-RestMethod "$base/callees?ea=0x1416b9d40"
Invoke-RestMethod "$base/xrefs?ea=0x1416b9d40&dir=to"
```

Notes for `/exec`:

- Everything assigned at snippet top level is returned; bind noisy state
  inside a helper function and assign only `result`.
- List comprehensions cannot see `exec` locals; use explicit loops.
- The bridge has no authentication and grants IDAPython execution. Stay on
  loopback and shut it down when finished if it is not needed.

## Recording a finding

Use this shape in `docs/evidence/2022.3.74f1/`:

```markdown
### F-000: <short finding>

- **Question:** ...
- **Anchors:** `function_name` @ `0x...` (role: entry point / helper / writer)
- **Observation:** control flow, constants, comparisons and size arithmetic
  that establish the rule.
- **Derived layout/rule:** offsets, widths, conditions, formulas.
- **Confidence:** confirmed by decompilation / hypothesis pending test.
- **Test:** fixture and assertion that validates it.
```

When a finding is stable, promote the result to the relevant file under
`docs/formats/` and reference the finding ID.

## Initial anchor table

These addresses were observed in the IDB's symbol table. All were decompiled
and recorded as findings F-001..F-011 in
[the evidence log](evidence/2022.3.74f1/README.md).

Additional anchors used for the SerializedFile object model and write-back:

| Role | Symbol / data | Address |
|---|---|---|
| SerializedFile header reader | `SerializedFile::ReadHeader` | `0x141297c60` |
| Header info helper | `SerializedFile::GetHeaderInfoFromData` | `0x141293c00` |
| Metadata reader (little-endian) | `SerializedFile::ReadMetadata<0>` | `0x141289e10` |
| Serialized type reader | `SerializedFile::SerializedType::ReadType<0,0>` | `0x14128bd20` |
| TypeTree reader | `TypeTreeIO::ReadTypeTree` | `0x14127d820` |
| TypeTree blob reader | `TypeTreeShareableData::BlobRead` | `0x141271d70` |
| Object payload extraction | `SerializedFile::ExtractObjectData` | `0x141292740` |
| Whole-file update and write | `SerializedFile::UpdateObjectDataAndWrite` | `0x141299080` |
| SerializedFile finalization | `SerializedFile::FinishWriting` | `0x141292d20` |
| `AssetBundle` TypeTree transfer | `AssetBundle::Transfer<GenerateTypeTreeTransfer>` | `0x1416ac0d0` |
| `AssetBundle` binary read | `AssetBundle::Transfer<StreamedBinaryRead>` | `0x1416ae3b0` |
| Shared string table init | `CommonStringTable::StaticInitialize` | `0x140c223a0` |
| Shared string buffer ("AABB") | 112 NUL-terminated strings, 1,209 bytes | `0x1439FB240` |

| Role to confirm | Symbol (demangled) | Address |
|---|---|---|
| Editor/runtime bundle load entry | `LoadFromFile(basic_string, uint, VFS::FileSize)` | `0x1416b9d40` |
| File bundle load operation execute | `AssetBundleLoadFromFileAsyncOperation::Execute` | `0x1416a6100` |
| Archive load job | `AssetBundleLoadFromFileAsyncOperation::LoadArchiveJob` | `0x1416a8410` |
| LZ4 block decompression | `Lz4Decompressor::DecompressMemory` | `0x14100e960` |
| LZMA block decompression | `LzmaDecompressor::DecompressMemory` | `0x14100e9e0` |
| SerializedFile metadata reader (template instance) | `SerializedFile::ReadMetadata<...>` | `0x1412889d0` |
| SerializedFile metadata reader (template instance) | `SerializedFile::ReadMetadata<...>` | `0x141289e10` |
| Serialized type reader (template instance) | `SerializedFile::SerializedType::ReadType<...>` | `0x14128b210` |
| Type tree reader | `TypeTreeIO::ReadTypeTree` | `0x14127d820` |
| Bundle archive writer (build path) | `BuildAssetBundleArchiveFile` | `0x142cd9c60` |
| AssetBundle builder | `AssetBundleBuilder::BuildCustomAssetBundle` | `0x141f79190` |

Template instances share display names; identify each by its address and
argument types before relying on it.

## From finding to code

1. Capture the evidence note and update the format note.
2. Encode the layout as named constants/structs in the owning layer.
3. Add a fixture or unit test that fails if the rule is wrong.
4. Only then expose behavior through the C API and CLI.
