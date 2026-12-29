# Format notes

These are working specifications recovered for Unity 2022.3.74f1. A statement
belongs here only when it has an evidence note and a test, unless it is
explicitly marked **unverified** as an investigation lead.

| Document | Layer | Status |
|---|---|---|
| [unityfs.md](unityfs.md) | Bundle container (`UnityFS`) | Confirmed for read/extract/preserved/repacked write-back; open items listed in that file |
| [serialized-file.md](serialized-file.md) | SerializedFile v22 metadata, TypeTrees, object encoding, edited write-back | Confirmed for version 22 TypeTree-enabled files in the corpus |

## Status labels

- **Unverified** — a lead from prior knowledge, names, or a guess. Do not code
  against it.
- **Observed** — seen in decompilation, not yet proven against fixture bytes.
- **Confirmed** — reproduced by a fixture/test and written here with anchors.

UnityFS findings F-001..F-007 and SerializedFile/object findings
F-008..F-011 are recorded in the evidence log.
