# ADR 0004: Read-only game assets and workspace-local temporary files

- **Status:** Accepted
- **Date:** 2026-12-29

## Context

Real test bundles are available at:

```text
D:\work\DDSJ_IL2CPP_NeiWang2\斗道世界_Data\StreamingAssets\res
```

This directory is a read-only input. Generated bundles, extracted nodes,
logs and any other temporary files must stay inside the workspace and must be
ignored by Git.

## Decision

- Never write to, rename, delete or otherwise modify anything under the game
  asset directory. Tests hash the source before and after.
- All test output goes under `artifacts/` in the workspace. Scratch work goes
  under `.tmp/` or `scratch/` if needed.
- `build/`, `artifacts/`, `.tmp/`, `scratch/`, `test-output/`, `*.tmp` and
  `*.log` are gitignored.
- The CLI writes a sibling `<output>.tmp` while producing output and replaces
  the destination only after the temporary file is complete. When tests use
  `artifacts/`, even this transient file is inside the ignored workspace.
- Scripts avoid embedding the non-ASCII directory name where possible; the
  round-trip script locates the `*_Data` directory with a wildcard and accepts
  `-SourceRoot` for an explicit override. Paths are still passed as Unicode
  arguments and converted internally.

## Consequences

- Source assets cannot be corrupted by a failed test.
- Git status stays clean after builds and tests.
- Outputs under `artifacts/roundtrip-test/` can be inspected after a run and
  deleted at any time.
