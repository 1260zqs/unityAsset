# Format notes

These are working specifications recovered for Unity 2022.3.74f1. A statement
belongs here only when it has an evidence note and a test, unless it is
explicitly marked **unverified** as an investigation lead.

| Document | Layer | Status |
|---|---|---|
| [unityfs.md](unityfs.md) | Bundle container (`UnityFS`) | Not yet recovered |
| [serialized-file.md](serialized-file.md) | SerializedFile metadata and objects | Not yet recovered |

## Status labels

- **Unverified** — a lead from prior knowledge, names, or a guess. Do not code
  against it.
- **Observed** — seen in decompilation, not yet proven against fixture bytes.
- **Confirmed** — reproduced by a fixture/test and written here with anchors.

No format details are confirmed yet. Milestone 1 starts with `unityfs.md`.
