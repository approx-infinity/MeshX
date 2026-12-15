# Agent Maintainer Workflow (Learn -> Verify -> Record -> Cite)

Follow this loop on every non-trivial task in MeshX:

## 1. Learn Before Editing
1. Read `.agents/experience/INDEX.tsv` (1 line per lesson). Open only the `EXP-###.md` cards whose `Area` or `Symptom` matches your task.
2. Read only the scoped skill(s) in `.agents/skills/` for the directories you will modify:
   - `include/meshx/api/`, `src/api/`, `python/meshx/` -> `api-python-mcp.md`
   - `src/geom/`, `src/facet/`, `src/dagmc/`, `src/fem/`, `src/verify/`, `examples/` -> `dagmc-fem-pipeline.md`
   - `include/meshx/gui/`, `src/gui/`, `resources/`, `tests/gui/` -> `qt-gui-layout.md`
   - `.github/workflows/`, `docs/`, `CMakeLists.txt`, `environment.yml` -> `ci-docs-packaging.md`

## 2. Prefer Executable Rules Over Prose
Whenever you discover a bug class or layout/repo constraint, enforce it in code or tests (for example `tools/check_repo_hygiene.py`, `tests/gui/test_pipeline_layout.cpp`, or a targeted unit test) rather than relying solely on documentation.

## 3. Verify Proportionally
Run `python3 tools/verify_change.py` before concluding. It runs `tools/check_repo_hygiene.py` plus the build and test targets matching your changed paths.

## 4. Record & Cite Experience (AI Agents; Optional for Humans)
- Add a new `.agents/experience/EXP-###.md` card (<= 60 lines) + 1-line `INDEX.tsv` row **only** for non-obvious root causes, cross-module traps, or verified invariants—not routine edits.
- When committing or opening a PR for a non-trivial change, add only the trailer(s) that apply below the commit body:
  - **Used existing lessons only:** include `Experience-Cited: EXP-002` and **omit `Experience-Added:`** (do not write `none` or create a redundant card).
  - **Added a new lesson:** include `Experience-Added: EXP-010` (plus `Experience-Cited:` if prior lessons also guided the fix).
  - **Routine change with neither:** omit both trailers.
