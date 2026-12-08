# MAINTAINER_SKILLS.md — AI Maintainer & Developer Playbook

This guide equips AI coding agents (`Codex`, `Gemini CLI`, `Claude Code`, etc.) and human contributors with exact architectural maps, invariants, and domain playbooks for maintaining and extending **MeshX** safely.

Read [AGENTS.md](AGENTS.md) first for foundational engineering rules, then use the skill playbooks below for day-to-day changes.

---

## 1. Repository Map

| Layer / Area | Headers (`include/meshx/...`) | Implementation | Responsibility |
|---|---|---|---|
| `core` | `core/` | `src/core/` (`logger.cpp`, `bvh.cpp`) | Logging, math, BVH spatial index, `Result<T>` (no OCCT/HDF5) |
| `geom` | `geom/` | `src/geom/` (`cad_import.cpp`, `healer.cpp`, `imprint.cpp`, `model.cpp`, `persistence.cpp`, `queries.cpp`) | OCCT shape tree, healing, `BOPAlgo_Builder` single-pass imprint |
| `facet` | `facet/` | `src/facet/` (`faceting.cpp`, `shared_edge_facet.cpp`, `faceted_model.cpp`, `facet_import.cpp`, `gmsh_facet.cpp`, `gmsh_sizing.cpp`, `gmsh_msh_io.cpp`) | Watertight shared-edge surface faceting & Gmsh integration |
| `dagmc` | `dagmc/` | `src/dagmc/` (`dagmc_model.cpp`, `materials.cpp`, `h5m_reader.cpp`, `h5m_writer.cpp`, `companion_io.cpp`, `companion_vtu.cpp`) | DAGMC surface/volume tagging, graveyard, H5M & companion I/O |
| `fem` | `fem/` | `src/fem/` (`fem_refine.cpp`, `fem_adaptive_repair.cpp`, `tet_optimize.cpp`, `tet_cavity_repair.cpp`, `exodus_io.cpp`, `exodus_cdf.cpp`, `exodus_reader.cpp`, `exodus_netcdf.cpp`) | Volumetric TET4/TET10 generation, local refinement, Exodus II |
| `verify` | `verify/` | `src/verify/` (`verify.cpp`, `openmc_verify.cpp`, `fem_verify.cpp`, `fem_verify_report.cpp`) | Watertightness, overlap, OpenMC ray-fire, Jacobian & boundary checks |
| `render` | `render/` | `src/render/` (`camera.cpp`) | Offscreen/viewport camera math & scene data |
| `api` | `api/` (`c_api.h`, `project.hpp`, `python_cad.hpp`, ...) | `src/api/` (`project.cpp`, `project_edit.cpp`, `project_fem.cpp`, `project_fem_refine.cpp`, `inspect.cpp`, `recipe.cpp`, `python_cad.cpp`, `python_cad_script.cpp`, `c_api.cpp`, `c_api_agent.cpp`) | Sole public facade (`Project`, `ProjectSnapshot`) + flat C ABI (`libmeshx_c.so`) |
| `cli` | — | `src/cli/main.cpp` | `meshx` command-line executable (`inspect --json`, recipes, pipeline) |
| `gui` | `gui/` | `src/gui/` (`main.cpp`, `main_window*.cpp`, `command_dock.cpp`, `agent_bridge.cpp`, `terminal_panel.cpp`, `terminal_canvas.cpp`, `terminal_input.cpp`, `vt_screen.cpp`, `python_cad_ui.cpp`, `design_tokens.cpp`, `theme.cpp`, `viewport*.cpp`, `fem_*.cpp`, `materials_panel.cpp`, `properties_panel.cpp`, `diagnostics_panel.cpp`) | Qt6 desktop app (`meshx-gui`), OpenGL viewport, `AgentBridge` socket server, embedded PTY `Terminal` tab |
| `python` | — | `python/meshx/` (`project.py`, `cad_extract.py`, `pycad_introspect.py`, `gui_bridge.py`, `mcp_tools.py`, `mcp_server.py`, `cli_setup.py`) | Pure-stdlib/ctypes SDK (`Project`), MCP stdio server (`meshx-mcp`), live GUI client/CLI (`meshx-gui-ctl`), Paramak/CadQuery introspection & dry-run validator |
| `tests` | — | `tests/unit/*.cpp`, `tests/gui/*.cpp`, `tests/python/*.py` | 13 C++ core/pipeline suites + 3 Qt GUI suites + 2 Python/MCP suites |

### One-Way Dependency DAG (Enforced)
Never violate the downward include graph checked by `tools/check_repo_hygiene.py`:
- OCCT and NetCDF types stay **inside** `geom`/`facet`/`dagmc`/`fem`/`verify`/`api`; `cli`, `gui`, and `python` interact strictly through `meshx::api` (`Project` / `c_api.h`).
- `gui` may include `core`, `api`, `render`, and `gui` headers only.

---

## 2. Non-Negotiable Maintainer Invariants

Every edit MUST preserve these checks (enforced automatically by `tools/check_repo_hygiene.py`):
1. **500-Line Ceiling:** Every `.hpp` and `.cpp` file must remain `<= 500` lines. Split cohesively by responsibility (as done with `terminal_canvas.cpp` + `terminal_input.cpp`, `main_window_*.cpp`, and `project_fem*.cpp`) instead of cramping formatting.
2. **SPDX License Header:** Every `.hpp`, `.cpp`, and `.py` file must contain `SPDX-License-Identifier: BSD-3-Clause` within the first 5 lines.
3. **Theme Token Hygiene (`gui`):** Never place literal `"#RRGGBB"` hex colors in `src/gui/` or `include/meshx/gui/` outside `src/gui/design_tokens.cpp`. In `resources/styles/app.qss`, always use `@token@` placeholders (expanded in `src/gui/theme.cpp`). Keep Light and Dark palettes accessible (WCAG AA contrast checked in `tests/gui/test_gui_widgets.cpp`).
4. **No `QInputDialog`:** Use dedicated panels or styled `QDialog`s (checked statically in `tools/check_repo_hygiene.py`).
5. **Qt `AUTOMOC` Header Registration:** In `CMakeLists.txt`, `add_library(meshx_gui_lib ...)` lists GUI headers explicitly alongside `.cpp` sources. Whenever you add `Q_OBJECT` in a new `include/meshx/gui/*.hpp` header, add that `.hpp` path to `meshx_gui_lib` in `CMakeLists.txt` or linker `vtable` errors will occur.
6. **Clean Error & Progress Propagation:** Return `meshx::Result<T>` across C++ modules (no exceptions across boundaries) and pass `ProgressSink` + `CancelToken` to long operations (`> 1 s`).

---

## 3. Core Maintainer Skills (Playbooks)

### Skill A — Extending the C API & Python SDK
Files: `include/meshx/api/c_api.h` -> `src/api/c_api.cpp` (or `src/api/c_api_agent.cpp`) -> `python/meshx/project.py`.
1. Add C ABI declarations in `include/meshx/api/c_api.h` using plain C types / opaque handles (`mx_project_t`) and `mx_status_t` error codes.
2. Implement the wrapper in `src/api/c_api.cpp` or `src/api/c_api_agent.cpp`, translating C++ exceptions/statuses cleanly to C status + thread/handle error buffers (`mx_last_error`).
3. Register `argtypes` / `restype` and Python method wrappers in `python/meshx/project.py` (using UTF-8 encoding/decoding and `ctypes` cleanup).
4. Expose new capabilities cleanly in `python/meshx/mcp_tools.py` (`build_tool_specs` + `dispatch_tool`) if useful to AI agents.
5. **Important:** Rebuild `meshx_c` before running Python tests (`python_api_tests`, `mcp_server_tests`), since `python/meshx/project.py` dynamically loads `libmeshx_c.so` via `MESHX_LIB`.

### Skill B — Adding & Debugging Desktop GUI Features
Files: `include/meshx/gui/main_window.hpp`, `src/gui/main_window*.cpp`, `src/gui/command_dock.cpp`, `resources/styles/app.qss`, `tests/gui/`.
1. **Constructor order matters:** `MainWindow` invokes `setup_menus_and_toolbar()` before `setup_docks()` and `setup_workbench_ui()`. Connect menu `QAction`s to `MainWindow` slots rather than capturing uninitialized dock pointers.
2. **Minimum dock sizes:** Keep left/right dock panels narrow enough (`<= 280 px` minimum size hint) so docks don't lock out viewport resizing on standard screens. Clamp `QSpinBox` / `QDoubleSpinBox` hints where needed.
3. **Destructor signal safety:** Widgets owning child subprocesses/notifiers (`TerminalPanel`, workers) must disconnect child signals or pass `emit_signal = false` in destructors so tearing down children does not invoke slots on already-destroyed sibling widgets.
4. **Testing GUI under `offscreen`:** `QT_QPA_PLATFORM=offscreen` cannot create real `QOpenGLWidget` contexts cleanly when calling `MainWindow::show()`. Keep `MainWindow` unshown in headless unit tests (test child panels/dialogs/layout directly or via `grab()`), matching `tests/gui/test_gui_widgets.cpp`, `test_fem_gui.cpp`, and `test_agent_bridge.cpp`.

### Skill C — Maintaining AgentBridge, PTY Terminal & MCP Integrations
Files: `src/gui/agent_bridge.cpp`, `include/meshx/gui/terminal_panel.hpp`, `src/gui/terminal_panel.cpp`, `src/gui/terminal_canvas.cpp`, `src/gui/terminal_input.cpp`, `src/gui/vt_screen.cpp`, `python/meshx/gui_bridge.py`, `python/meshx/mcp_server.py`, `python/meshx/mcp_tools.py`, `python/meshx/cli_setup.py`.
1. **How live GUI control works:**
   - `AgentBridge` listens on a user-private UNIX domain socket (`/tmp/meshx-gui-<uid>/meshx-gui-<pid>.sock` unless `MESHX_GUI_SOCKET` is set, or disabled with `MESHX_GUI_SOCKET=off`) and writes discovery metadata to `sessions.json`.
   - Supported JSON-RPC methods: `ping`, `get_state`, `execute_command`, `select_volumes`, `set_workbench`, `capture_screenshot`, `get_script`, `set_script`.
2. **Non-disruptive UX rule:** `set_script` defaults `show_tab` to `false` across `AgentBridge`, `mcp_tools.py`, and `gui_bridge.py`, and `python_cad_ui.cpp` checks `command_dock_->is_terminal_active()` before switching to Console—never steal focus from the user's active Terminal unless `show_tab=true` is explicitly requested.
3. **Terminal PTY & `PATH` precedence:**
   - `TerminalPanel::ensure_runtime_bin_dir()` creates `meshx-gui-ctl`, `meshx-mcp`, transparent `codex` / `claude` MCP wrappers, and `meshx_bashrc`.
   - `meshx_bashrc` sources `~/.bashrc` *first* and then prepends `runtime_bin_dir_` to `PATH` so `~/.local/bin` or NVM paths never shadow MeshX's wrappers.
   - `sync_cli_mcp_configs()` (via `python3 -m meshx.cli_setup`) merges `[mcp_servers.meshx]` (with `env_vars = ["MESHX_GUI_SOCKET", "MESHX_LIB", "PYTHONPATH"]`) into `~/.codex/config.toml` and `mcpServers.meshx` into `~/.gemini/settings.json` / `~/.claude.json` idempotently (skipped when `QT_QPA_PLATFORM=offscreen`).
4. **VT100 / TUI scrolling & keyboard capture:**
   - `TerminalCanvasWidget::event()` accepts `QEvent::ShortcutOverride` (everything except `F12`) so single-letter `MainWindow` shortcuts (`F`, `W`, `X`, `T`, `Esc`, `Delete`) do not steal keystrokes from shells/CLI agents, and handles `Tab`/`Backtab` before Qt focus traversal.
   - `wheelEvent()` handles xterm mouse reporting (`?1000`/`?1002`/`?1003` + `?1006` SGR), alternate-screen arrow fallback (`?1049`), touchpad `pixelDelta`, and primary scrollback synced with `TermScrollBar`.

### Skill D — Python CAD Scripts (`Paramak`, `CadQuery`, `build123d`)
Files: `src/api/python_cad.cpp`, `src/api/python_cad_script.cpp`, `python/meshx/cad_extract.py`, `python/meshx/pycad_introspect.py`.
1. **In-memory contract:** User/agent scripts assign geometry to `result = ...` (or `reactor`, `assembly`, `model`, `solid`, or `show_object(...)`) and must **not** call `.export_step()` / `cq.exporters.export()` unless file export was explicitly requested.
2. **Installed Paramak API:** Verified examples in `examples/simple_tokamak/model.py` and `docs/examples/tokamak_fem_exodus.ipynb` use `paramak.tokamak_from_plasma(radial_build=[(paramak.LayerType.GAP|SOLID|PLASMA, t), ...], elongation=..., triangularity=..., rotation_angle=...)`—never legacy v0.8 classes (`paramak.Tokamak`, `ToroidalFieldCoilSquare`).
3. **Safe validation:** Use `meshx_validate_python_script` (`pycad_introspect.validate_python_cad_script`) to dry-run scripts in an isolated temporary `Project` before mutating the live GUI.

### Skill E — CAD, DAGMC & FEM Pipeline Invariants
1. **Default units:** Internal working unit is `cm`. STEP `SI_UNIT` scaling vs raw coordinates must remain explicit (`import <file> mm` scales by `0.1`).
2. **DAGMC preparation order:** Import -> remove plasma/void fillers if needed -> `heal` -> `imprint` (`BOPAlgo_Builder` shared faces) -> assign materials + `"graveyard"` shell (`mat:Graveyard`) -> `facet` -> `verify` / `verify_openmc` -> export `.h5m`.
3. **FEM preparation order:** Import -> remove plasma cavity -> `heal` -> `imprint` -> `set_volume_block` + `create_sideset` / `create_nodeset` -> per-volume sizing / local refinement -> `mesh_fem` (Gmsh TET4/TET10) -> `check_quality` (`inverted_tets == 0`, `boundary_mismatches == 0`, positive scaled Jacobian) -> export `.exo` / `.msh` / `.vtu`.

---

## 4. Build, Verification & Release Checklist

Run checks in this order before finishing any task:

```bash
# 1. Static repo hygiene (<=500 lines, SPDX headers, DAG includes, no hex colors/QInputDialog)
python3 tools/check_repo_hygiene.py

# 2. Configure & build presets (from CMakePresets.json: dev | release | gui | asan | tsan)
cmake --preset gui && cmake --build build/gui -j"$(nproc)"

# 3. Full test suite (all 18 C++, Python, MCP, and Qt GUI tests)
ctest --test-dir build/gui --output-on-failure

# 4. Sphinx documentation check (when docs/ or public APIs change; -W fails on warnings)
PYTHONPATH=python sphinx-build -b html -W -D nb_execution_mode=off docs /tmp/meshx_docs_check

# 5. Full local release gate before packaging/tagging
python3 tools/release_gate.py
```

### Quick Test Filter Reference
- **C++ core & geometry:** `core_tests`, `geom_tests`, `import_heal_tests`, `imprint_tests`, `materials_tags_tests`, `faceting_tests`, `h5m_io_tests`, `exodus_io_tests`, `fem_refine_tests`, `verify_tests`, `api_pipeline_tests`, `golden_corpus_tests`, `phase1_spike_tests`
- **Python & MCP:** `python_api_tests`, `mcp_server_tests`
- **Qt6 Desktop GUI & Terminal/Bridge:** `gui_widget_tests`, `fem_gui_tests`, `agent_bridge_tests`
