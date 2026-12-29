# LZMA SDK (decoder only)

These files are the LZMA decoder from the LZMA SDK by Igor Pavlov, used only
as the low-level LZMA block decompressor behind `LzmaDecompressor`.

- Upstream mirror: https://github.com/jljusten/LZMA-SDK
- Pinned commit: `781863cdf592da3e97420f50de5dac056ad352a5` (18.05)
- Vendored files: `C/LzmaDec.c`, `C/LzmaDec.h`, `C/7zTypes.h`,
  `C/Compiler.h`, `C/Precomp.h`
- License: Public domain (stated in each file header; the LZMA SDK is
  distributed by Igor Pavlov as public domain)
- Modifications: none

No files from AssetStudio, AssetsTools.NET, UnityPy or other AssetBundle
parsers are used. This directory contains only the generic LZMA decoder.
