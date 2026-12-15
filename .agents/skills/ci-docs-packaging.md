# Skill: CI, Docs & Packaging

**Scope:** `.github/workflows/`, `docs/`, `CMakeLists.txt`, `CMakePresets.json`, `environment.yml`, `tools/`

## Repository Hygiene (`tools/check_repo_hygiene.py`)
Enforced in CI `hygiene` job and CTest `repo_hygiene_tests`:
- `.hpp`/`.cpp` <= 500 lines.
- `SPDX-License-Identifier: BSD-3-Clause` within top 5 lines of `.hpp`, `.cpp`, `.py`.
- One-way include DAG across modules (`AGENTS.md`).
- Zero `.h`/`.hpp`/`.hh`/`.hxx` files under `src/` (`EXP-001`).
- Every `.agents/experience/EXP-###.md` card <= 60 lines and indexed in `.agents/experience/INDEX.tsv`.

## Sphinx Docs (`.github/workflows/docs.yml`)
- Keep agent-only files out of `docs/` (put them in `.agents/`). Anything inside `docs/` that is not in a Sphinx toctree triggers `-W` errors unless listed in `docs/conf.py` `exclude_patterns`.
- In `.rst` files, use `:math:`...`` (never `$...$`), double backticks ```` ``code`` ````, and no nested inline markup inside `**...**`.
- Local build check:
  ```bash
  PYTHONPATH=python sphinx-build -b html -W -D nb_execution_mode=off docs /tmp/meshx_docs_check
  ```
- **ParaStell / `pymoab` in CI (`EXP-006`):** `conda-forge` `moab>=5.6` omits `pymoab` while `dagmc` and `openmc` require `moab >=5.6.0,<5.7.0a0`. `docs.yml` builds `pymoab` Cython extensions against `$CONDA_PREFIX/lib/libMOAB.so` and creates `pymoab/core/{include,lib}` symlinks scoped strictly to MOAB headers (`*moab*`, `MB*`) and `libMOAB*`—never symlink `$CONDA_PREFIX` directly as `pymoab/core` or `pymoab/paths.py`'s recursive `glob` enters an infinite loop.

## Native `.deb` & Release Packaging
- CMake `gui` preset builds `meshx`, `meshx-gui`, `libmeshx_c.so`, and `.deb` (`cpack --config build/gui/CPackConfig.cmake -B build/pkg`).
- Full pre-release validation: `python3 tools/release_gate.py`.
