# AGENTS.md — MeshX AI Maintainer Constitution

Before designing or editing code, follow the 4-step maintainer loop:

1. **Consult Experience:** Scan [`.agents/experience/INDEX.tsv`](.agents/experience/INDEX.tsv) and open only the `EXP-###.md` cards matching your task.
2. **Load Scoped Skill:** Read only the skill(s) in [`.agents/skills/`](.agents/skills/agent-workflow.md) for the directories you touch (`api-python-mcp.md`, `dagmc-fem-pipeline.md`, `qt-gui-layout.md`, `ci-docs-packaging.md`).
3. **Verify Proportionally:** Run `python3 tools/verify_change.py` before finishing (`check_repo_hygiene.py` + affected targets/tests).
4. **Record & Cite:** If you solved a non-obvious root cause or trap, add a concise `<= 60`-line card in `.agents/experience/` + row in `INDEX.tsv`, and cite `Experience-Cited:` / `Experience-Added:` trailers on non-trivial commits.

---

## Architecture & Invariants (Enforced by `tools/check_repo_hygiene.py`)

- **Keep code simple:** Plain C++20 structs and free functions, shallow control flow, early returns; comment *why* invariants exist, not *what*.
- **File & header layout:**
  - Every `.hpp` and `.cpp` must be `<= 500` lines.
  - All C/C++ headers belong under `include/meshx/<module>/`, **never** under `src/`.
  - Every `.hpp`, `.cpp`, and `.py` file must include `SPDX-License-Identifier: BSD-3-Clause` in its first 5 lines.
- **One-way include DAG & facade boundary (`ADR-7`):**
  ```text
  core   -> {core}
  geom   -> {core, geom}
  facet  -> {core, geom, facet}
  dagmc  -> {core, geom, facet, dagmc}
  fem    -> {core, geom, facet, dagmc, fem}
  verify -> {core, geom, facet, dagmc, verify}
  render -> {core, geom, facet, render}
  api    -> {core, geom, facet, dagmc, fem, verify, api}
  gui    -> {core, api, render, gui}
  cli    -> {core, api, cli}
  python -> {core, api, python}
  ```
  OCCT and NetCDF types never cross `meshx::api`; `cli`, `gui`, and `python` use `Project` / `ProjectSnapshot` / `c_api.h` only.
- **Error handling & determinism:** Return `meshx::Result<T>` across module boundaries (no thrown exceptions), pass `ProgressSink` + `CancelToken` to operations `> 1 s`, no mutable globals, explicit `cm` working units.
- **GUI hygiene:** Zero hardcoded `"#RRGGBB"` hex colors outside `src/gui/design_tokens.cpp`, no `QInputDialog`, register any new `Q_OBJECT` header in `CMakeLists.txt`.

## Build & Verification Commands

```bash
python3 tools/check_repo_hygiene.py          # Static checks (SPDX, 500L, DAG, src headers, experience)
python3 tools/verify_change.py               # Diff-aware build + tests for changed modules
python3 tools/release_gate.py                # Full release + GUI + packaging gate
```
