# Format notes

These are working specifications recovered for Unity 2022.3.74f1. A statement
belongs here only when it has an evidence note and a test, unless it is
explicitly marked **unverified** as an investigation lead.

| Document | Layer | Status |
|---|---|---|
| [unityfs.md](unityfs.md) | Bundle container (`UnityFS`) | Confirmed for read/extract/preserved/repacked write-back; open items listed in that file |
| [serialized-file.md](serialized-file.md) | SerializedFile metadata and objects | Not yet recovered |

## Status labels

- **Unverified** — a lead from prior knowledge, names, or a guess. Do not code
  against it.
- **Observed** — seen in decompilation, not yet proven against fixture bytes.
- **Confirmed** — reproduced by a fixture/test and written here with anchors.

UnityFS findings F-001..F-007 are recorded in the evidence log. The next
format work starts with `serialized-file.md`.
