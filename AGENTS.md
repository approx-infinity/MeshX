# AGENTS.md — MeshX Engineering Rules

> **Maintainer & AI Agent Playbook:** Before making non-trivial changes, read [`MAINTAINER_SKILLS.md`](MAINTAINER_SKILLS.md) alongside this file and follow its domain playbooks (`Skills A–E`) for C API / Python SDK, Qt6 Desktop GUI, `AgentBridge` / PTY `Terminal` / MCP, Python CAD (`Paramak`), and DAGMC / FEM pipelines.

## 1. Core Philosophy: Always Keep It Simple
"Simple" means **simple coding style, never simple/dumbed-down algorithms**.
- Write plain, direct C++20 and Python that is easy to read and understand.
- Prefer plain data structs and free functions over deep inheritance, abstract factories, or heavy template metaprogramming.
- Keep functions short with flat control flow (early returns, minimal nesting).
- Avoid premature abstraction: only introduce a polymorphic interface when multiple interchangeable implementations are actively used.
- Add brief comments explaining *why* (especially geometry/topology invariants), not *what*.

## 2. Repository Hygiene (Enforced by `tools/check_repo_hygiene.py`)
- **Line limit**: every `.hpp` and `.cpp` file must be `<= 500` lines. Split by responsibility when approaching the limit rather than compressing code unnaturally or raising the cap.
- **SPDX header**: every `.hpp`, `.cpp`, and `.py` file must include `SPDX-License-Identifier: BSD-3-Clause` within its first 5 lines.
- **Flat structure**: avoid deeply nested folders; keep one clear responsibility per file.
- **Error handling**: use `meshx::Result<T>` across C++ module boundaries instead of throwing exceptions.
- **No mutable globals**: pass state, tolerances, and sinks explicitly.
- **GUI hygiene** (`src/gui/`, `include/meshx/gui/`):
  - Zero hardcoded `"#RRGGBB"` hex color literals outside `src/gui/design_tokens.cpp`.
  - `QInputDialog` is forbidden (use `Inspector` / `MaterialsPanel`).
- **Always check before committing**: run `python3 tools/check_repo_hygiene.py`.

## 3. Architecture & Layering (Enforced One-Way DAG)
Dependencies only flow downward (verified by `tools/check_repo_hygiene.py`):
```text
core    -> {core}
geom    -> {core, geom}
facet   -> {core, geom, facet}
dagmc   -> {core, geom, facet, dagmc}
fem     -> {core, geom, facet, dagmc, fem}
verify  -> {core, geom, facet, dagmc, verify}
render  -> {core, geom, facet, render}
api     -> {core, geom, facet, dagmc, fem, verify, api}
gui     -> {core, api, render, gui}
cli     -> {core, api, cli}
python  -> {core, api, python}
```
- **Boundary rule**: OCCT and NetCDF types never cross `meshx_api` (`meshx::api::Project` and `ProjectSnapshot` are the sole facade for `cli`, `python`, and `gui`).

## 4. Geometry, Meshing & Python ABI Rules
- **Watertight by construction first**: shared-edge tessellation and conformal imprinting are the primary path; geometric weld/seal is the fallback and faceted-input path.
- **Explicit units & tolerances**: working units are explicit everywhere (default `cm`). Be mindful of STEP unit metadata (`SI_UNIT`) vs. raw coordinates across OCCT, CadQuery, Paramak, and Gmsh.
- **Single-pass imprinting**: derive volume overlaps from `BOPAlgo_Builder` (`GeneralFuse`) history rather than redundant `O(N^2)` pairwise boolean pre-checks when conformal imprinting runs.
- **Progress and cancellation**: every operation that can take `> 1 s` accepts `ProgressSink` and `CancelToken`.
- **General, not special-cased**: never branch on entity names, file names, or hard-coded bounding boxes.
- **C ABI & Python sync**: keep `include/meshx/api/c_api.h`, `src/api/c_api.cpp`, and `python/meshx/project.py` (`ctypes` signatures) in sync. Packaging in `pyproject.toml` (`scikit-build-core`) builds and bundles `libmeshx_c.so` and the `meshx` CLI; rebuild `build/release` (`meshx_c`) before testing or benchmarking editable `python/meshx`.

## 5. Desktop GUI Rules (`src/gui/`)
- **Initialization order**: `MainWindow` calls `setup_menus_and_toolbar()` before `setup_docks()` and `setup_workbench_ui()`. Do not add dock/workbench-owned `QAction*` pointers during menu setup; connect menu items directly to `MainWindow` slots.
- **Dock width constraints**: `PipelineDock` has `minimumWidth(285)` / default `295` px (`ExplorerDock` defaults to `305` px). Keep subpanel `minimumSizeHint().width() <= 280` across Ubuntu X11/Xvfb fonts (note `setMinimumWidth(0)` on `QSpinBox`/`QDoubleSpinBox` does not override `minimumSizeHint()`, so cap spinbox hints explicitly).
- **Icons**: keep desktop launcher icons synced with `docs/_static/meshx.svg`.
- **Qt `AUTOMOC` & Terminal/Bridge UX**: register any new `Q_OBJECT` header (`include/meshx/gui/*.hpp`) on `meshx_gui_lib` in `CMakeLists.txt`, and keep `AgentBridge` / MCP script updates non-disruptive (`show_tab=false` by default so active `Terminal` sessions retain focus). See [`MAINTAINER_SKILLS.md`](MAINTAINER_SKILLS.md) for details.

## 6. Documentation & Benchmarks
- **Sphinx docs (`docs/`)**: pages use reStructuredText (`.rst`) plus `myst_nb` for `docs/examples/simple_tokamak.ipynb`. In `.rst` files, use `:math:`...`` (never `$...$`), double backticks ```` ``code`` ````, and no nested inline markup inside `**...**`. Build with `-W` (warnings as errors, matching `.github/workflows/docs.yml`, which deploys from `main`):
  ```bash
  PYTHONPATH=python sphinx-build -b html -W -D nb_execution_mode=off docs /tmp/meshx_docs_check
  ```
- **Benchmarks (`benchmarks/`)**:
  - C++ internal DAGMC pipeline: `benchmarks/bench_pipeline.cpp` (`bench_pipeline` target).
  - External 3-tool comparison (`MeshX` vs. `cad_to_dagmc` vs. `Stellarmesh`): `benchmarks/tokamak_comparison/` (outputs in `artifacts/` and `results/` are gitignored).

## 7. Build, Test & Packaging Checklist
Presets live in `CMakePresets.json` (`dev`, `release`, `gui`, `asan`, `tsan`):
```bash
# 1. Repository hygiene
python3 tools/check_repo_hygiene.py

# 2. Headless build & tests (or release / asan / tsan)
cmake --preset dev && cmake --build --preset dev -j"$(nproc)"
ctest --preset dev --output-on-failure

# 3. Qt6 GUI build, all 18 test suites, and Ubuntu .deb package
cmake --preset gui && cmake --build --preset gui -j"$(nproc)"
ctest --test-dir build/gui --output-on-failure   # CI runs under xvfb-run -a
cpack --config build/gui/CPackConfig.cmake -B build/pkg

# 4. Full local release gate
python3 tools/release_gate.py
```
