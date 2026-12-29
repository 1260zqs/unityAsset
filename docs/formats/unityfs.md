# UnityFS bundle container

- **Target:** Unity 2022.3.74f1
- **Status:** Not yet recovered
- **Owning layer:** Bundle
- **Entry anchors to investigate:**
  - `LoadFromFile` @ `0x1416b9d40`
  - `AssetBundleLoadFromFileAsyncOperation::Execute` @ `0x1416a6100`
  - `AssetBundleLoadFromFileAsyncOperation::LoadArchiveJob` @ `0x1416a8410`
  - `Lz4Decompressor::DecompressMemory` @ `0x14100e960`
  - `LzmaDecompressor::DecompressMemory` @ `0x14100e9e0`
  - Build-side comparison: `BuildAssetBundleArchiveFile` @ `0x142cd9c60`

## Preliminary map (unverified)

Prior knowledge suggests the container has a `UnityFS` header, a compressed
block-info record, a block table and a node/directory table, with optional
compression per block and optional placement of block info at the end of the
file. **None of these details are accepted yet.** Field widths, flag bits,
alignment and placement rules must be recovered from the load path and
checked against bytes produced by this editor.

## Questions for Milestone 1

### Header

- Which signatures and versions are accepted by this build?
- Exact order and widths of header fields.
- Which condition controls alignment before compressed block info?
- Which flag bits select compression, block-info placement and any other
  layout variations?
- How are size fields validated against the actual stream?

### Block info

- Where block info starts in each supported variant.
- Whether and how block info itself is compressed; which methods and framing.
- How padding inside/around decompressed block info is handled.
- Exact layout of the hash, block count, block entries and node count.
- Allowed compression flag values for blocks and how LZ4/LZ4HC/LZMA/uncompressed
  are distinguished.
- LZMA framing: properties byte, dictionary size, compressed length,
  uncompressed length and any padding.

### Nodes and data stream

- Order and width of node fields.
- Whether node offsets are relative to the concatenated uncompressed block
  stream, a physical block, or something else.
- Node path encoding, separators and duplicate-path behavior.
- Whether blocks and nodes must be contiguous or may have gaps/overlap.
- Behavior when zero blocks or zero nodes are present.

### Limits and errors

- Maximum counts/sizes accepted before rejection in the editor path.
- Behavior for truncated headers, bad block sizes, invalid compressed data and
  out-of-range nodes.
- What our reader must reject before allocation.

## Writer requirements

The writer must eventually support:

1. Byte-identical copy of a parsed bundle.
2. Repacking unchanged node data with a rebuilt block table.
3. Repacking changed node data, including recompression and block-info
   placement rules.

## Recovered specification

_To be filled once evidence notes are recorded._

| Field | Offset | Size | Meaning |
|---|---|---|---|
| — | — | — | Not yet recovered |
