# ADR 0003: Raw pointers and explicit ownership

- **Status:** Accepted
- **Date:** 2026-12-29

## Context

The library is a C++20 DLL with a C ABI. The project owner requires raw
pointers and no smart pointers.

## Decision

- Do not use `std::unique_ptr`, `std::shared_ptr`, `std::weak_ptr`,
  `std::auto_ptr` or custom smart-pointer wrappers in project code.
- Heap objects are created with `new` (or `new (std::nothrow)`) and destroyed
  with an explicit `delete` on every success and error path.
- The C API context (`struct ua_context`) owns `AssetBundle* bundle` as a raw
  pointer:
  - `ua_bundle_open` creates the `AssetBundle` with `new`, deletes it if
    `Load()` throws, and otherwise stores it in the context.
  - `ua_bundle_open`, `ua_bundle_close` and `ua_context_destroy` delete the
    current bundle and set the pointer to null.
- `AssetBundle` owns `ArchiveStorageReader* archive_` as a raw pointer:
  - `AssetBundle::Load` creates the reader with `new`, deletes it on failure,
    and otherwise keeps it; the `AssetBundle` destructor deletes it.
- Parse results, byte buffers (`unityasset::Buffer`, see ADR 0006),
  `SerializedFile` objects and decoded `ObjectValue` trees are value objects
  with automatic storage, not heap handles.
- Compression helpers are static methods / free functions; no polymorphic
  object with smart-pointer ownership is allocated for decompression.

## Consequences

- Ownership is visible at each API entry point and in the context cleanup.
- Manual cleanup must be reviewed carefully; the C API wraps every fallible
  entry point in `try`/`catch` so no exception escapes the DLL boundary.
- Exception safety inside the reader/writer relies on value types and
  explicit local cleanup before rethrowing.
