# ADR 0001: C++20 DLL with C ABI and a console driver

- **Status:** Accepted
- **Date:** 2026-12-29

## Context

The project reads Unity AssetBundles and writes them back. It is built with
reverse-engineered knowledge for one Unity version per branch, starting with
Unity 2022.3.74f1. Other tools and tests need to call the parser, and the
parser needs a fast, dependency-light implementation.

## Decision

- Implement the library in **C++20** as **`UnityAssetBundle.dll`** for Windows
  x64.
- Expose an `extern "C"` API from `include/unityasset/unityasset.h`. STL
  types, exceptions and C++ objects do not cross the DLL boundary.
- Build a separate console project, **`unityasset-cli.exe`**, that links the
  DLL's import library and drives it for manual and scripted tests.
- Use one branch per Unity version. Version-specific layouts and class
  schemas are explicit rather than hidden behind best-effort fallbacks.
- Do not depend on existing AssetBundle parsers.

## Consequences

- Any language with C FFI can call the DLL; the CLI is the first consumer.
- ABI stability is maintained deliberately by opaque handles and additive
  API changes.
- MSVC/Visual Studio is the primary build environment; source should avoid
  unnecessary Windows-only code outside the DLL boundary and file layer.
- Two projects must stay in sync through the public header and import
  library.
