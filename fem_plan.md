# MeshX FEM Workbench Implementation Plan (`fem_plan.md`)

**Goal:** Add a dedicated **FEM Mesh Preparation Workbench** alongside the existing **DAGMC Neutronics Workbench**, selectable from a top-row Workbench Switcher while sharing one CAD/geometry `Project`, selection state, and OpenGL 3.3 viewport.

- **Design Constraints (`AGENT.md`):** Keep code simple and modular (`<= 500` lines per `.hpp`/`.cpp`, SPDX headers, one-way library DAG, `Result<T>` across module boundaries, no OCCT/NetCDF types in `src/gui/`).
- **Single Source of Truth (`ADR-7`):** Every FEM capability (sizing fields, 3D meshing, element quality audit, auto-refinement, Exodus II export) lives in `meshx::api::Project` so **CLI, Python API, Recipes, and GUI** stay 100% consistent.
- **Zero MOAB Runtime:** Write Exodus II directly via standard `libnetcdf` (no MOAB dependency).

---

## 0. Workbench Separation Overview

| Dimension | **DAGMC Workbench (Existing)** | **FEM Workbench (New)** |
| :--- | :--- | :--- |
| **Primary Mesh** | Watertight 2D surface triangles | Conformal 3D volume elements (`TET4` / `TET10`) + boundary faces |
| **Logical Groups** | `mat:<name>`, `Graveyard`, `Reflecting`/`Vacuum` | **Element Blocks** (volumes), **Sidesets** (boundary faces), **Nodesets** |
| **Verification** | Open half-edges, BVH ray-parity leaks, faceted overlaps, OpenMC | **Scaled Jacobian**, aspect ratio, dihedral angles, inverted tets, boundary conformity |
| **Sizing & Refinement** | Thin-wall deflection + shared-edge OCCT / Gmsh | Entity-restricted (`Restrict`) Gmsh fields, curvature sizing, `auto_refine()` |
| **Exports** | `.h5m` (DAGMC `/tstt`), `.vtk`, `report.json` | **`.exo` / `.e` (Exodus II)**, `.msh` (Gmsh 4.1), `.vtu` (ParaView) |

---

## 1. Architecture Strategy: Shared Core + Swapped Workbench Views

Do **not** duplicate `Project`, `AppState`, or `ViewportWidget` per workbench. A user should be able to import and imprint a reactor once, generate `.h5m` in **DAGMC**, switch to **FEM** on the same imprinted geometry, and export an `.exo` thermal-hydraulics mesh (e.g., OpenMC + MOOSE/Cardinal coupling).

```text
                        Top Row: [ Workbench: DAGMC | FEM ]
                                         |
          +------------------------------+------------------------------+
          | Shared State & Central 3D View                              |
          |  - meshx::api::Project (single CAD + mesh database)         |
          |  - AppState (selection, visibility, clip plane)             |
          |  - ViewportWidget (GL 3.3 + Tet cross-section + quality map)|
          |  - CommandDock (Console, Problems, Script, Report)          |
          +------------------------------+------------------------------+
                                         |
          +------------------------------+------------------------------+
          | Workbench-Swapped Views (QStackedWidget)                    |
          |  - Main Toolbar action group (DAGMC vs FEM actions)         |
          |  - Left Explorer Dock:                                      |
          |      Page 0 (DAGMC): Volumes | Materials & BCs              |
          |      Page 1 (FEM):   Blocks | Sidesets & Nodesets | Fields  |
          |  - Right Pipeline & Inspector Dock:                         |
          |      Page 0 (DAGMC): 7-step DAGMC stepper                   |
          |      Page 1 (FEM):   7-step FEM stepper + Quality inspector |
          +-------------------------------------------------------------+
```

---

## Phase F1: FEM Data Model, Entity-Restricted Sizing & Auto-Refinement

**Target modules:** `meshx_core`, `meshx_facet`, `meshx_geom`

- [x] **Step F1.1 — Extend `FacetModel` / `FemMetadata` (`include/meshx/facet/faceted_model.hpp`):**
  - Keep existing `FacetVolume::tets` (`TET4`) and add optional quadratic mid-edge node storage (`tet10_elements`) or general `VolumeMeshBlock` metadata (`block_id`, `block_name`, `material`, `elem_order` `1` or `2`).
  - Add `SidesetDef` (`id`, `name`, `bc_type`, `surface_ids`) and `NodesetDef` (`id`, `name`, `node_indices`, rule metadata such as surface/plane/vertex selection).
- [x] **Step F1.2 — Entity-Restricted Gmsh Sizing (`src/facet/gmsh_facet.cpp`):**
  - Replace axis-aligned `Box` background fields for local overrides with Gmsh **`Restrict`** fields targeting exact `SurfacesList` / `VolumesList` / `CurvesList` IDs, preventing mesh-size bleed across tightly nested curved surfaces.
  - Expose FEM meshing controls: `element_order` (`1` = `TET4`, `2` = `TET10`), `mesh_size_from_curvature`, `size_gradation` (`Mesh.MeshSizeExtendFromBoundary`), and `optimize_netgen` / `Mesh.Optimize` / `Mesh.OptimizeThreshold`.
- [x] **Step F1.3 — Conformal Verification-Driven Auto-Refinement (`src/facet/faceting.cpp`, `src/api/project.cpp`):**
  - Implement `auto_refine(max_iters, min_jacobian_target, max_rel_vol_error)`:
    1. Run 2D/3D meshing (`OCCT` or `Gmsh`).
    2. Audit surface watertightness, CAD-vs-mesh volume error, and 3D tet quality.
    3. Identify only failing `SurfaceId` / `VolumeId` entities, halve their local sizing / deflection constraints, and re-run `Mesh 2` + `Mesh 3` together so boundary triangles and 3D tetrahedra stay 100% conformal (never post-split surface triangles independently when `volume_tets` is active).
- [x] **Step F1.4 — Interface Mode Option for Imprint:**
  - Support **Conformal Shared Nodes** (default `imprint`, continuous thermal/structural interface) and optional **Split Contact Pairs** (dual-surface `Interface` sidesets for thermal contact resistance / gap conductance).

---

## Phase F2: FEM Mesh Quality & Conformity Audit

**Target module:** `meshx_verify`

- [x] **Step F2.1 — Element Quality Engine (`include/meshx/verify/fem_verify.hpp`, `src/verify/fem_verify.cpp`):**
  - Compute per-tetrahedron metrics using Knupp's algebraic shape metrics:
    - **Scaled Jacobian** $\in [-1, 1]$ (flag `< 0` inverted, `< 0.1` poor)
    - **Aspect Ratio** (`longest_edge / inradius` normalized)
    - **Min / Max Dihedral Angle** (degrees)
    - **Element Edge Length** min / max / distribution
  - Compute per-block summaries (`min_jacobian`, `avg_jacobian`, `max_aspect_ratio`, `inverted_count`, `poor_count`, `cad_vs_mesh_vol_error`).
- [x] **Step F2.2 — FEM Topology & Set Audits:**
  - **Boundary Conformity Audit:** Verify every boundary triangle of every `TET4`/`TET10` volume matches a `FacetSurface` triangle with identical node indices (0 hanging nodes, 0 orphan faces).
  - **Block & Sideset Coverage:** Flag volumes missing a Block assignment, duplicate block IDs, or empty Sidesets/Nodesets.
- [x] **Step F2.3 — Viewport Heat-Map & Diagnostic Markers:**
  - Return worst-element centroid coordinates (`DiagnosticMarker`) and per-surface / per-element quality scalars so the GUI highlights poor elements and zooms directly to them on click.

---

## Phase F3: Native Exodus II & FEM File I/O (Zero MOAB)

**Target modules:** `CMakeLists.txt`, `meshx_dagmc` (or dedicated `exodus_io.cpp`)

- [x] **Step F3.1 — Optional/Standard NetCDF Dependency (`CMakeLists.txt`):**
  - `find_package(NetCDF QUIET)` / `pkg_check_modules(NETCDF netcdf)` using Ubuntu's standard `libnetcdf-dev` (keep a clean guard `MESHX_WITH_EXODUS` defaulting `ON` when `libnetcdf` is found; add `libnetcdf-dev` to CI & `.deb` deps).
- [x] **Step F3.2 — Native Exodus II Writer (`write_exodus`):**
  - Write standard Exodus II `.exo` / `.e` files directly via NetCDF C API (~250 lines):
    - Global dims (`num_dim = 3`, `num_nodes`, `num_elem`, `num_el_blk`, `num_side_sets`, `num_node_sets`), `coor_names` (`x`, `y`, `z`), `coordx/y/z`.
    - Element blocks (`connect1..N` with `elem_type = "TETRA4"` or `"TETRA10"`, `eb_prop1`, `eb_names`).
    - Sidesets (`ss_prop1`, `ss_names`, `elem_ss*`, `side_ss*` mapping each surface triangle to its owning parent tetrahedron and Exodus 1-based local face index `1..4`).
    - Nodesets (`ns_prop1`, `ns_names`, `node_ns*`).
- [x] **Step F3.3 — Native Exodus II Reader (Inspection & Round-Trip):**
  - Implement `read_exodus()` so `.exo` files can be imported back into MeshX for 3D inspection, section slicing, and quality verification.
- [x] **Step F3.4 — VTU & Gmsh `.msh` Parity:**
  - Upgrade `write_vtu()` / `write_vtk()` to include `block_id`, `scaled_jacobian`, and `aspect_ratio` cell arrays for ParaView.
  - Align `write_gmsh_msh()` `$PhysicalNames` with FEM Block names, Sideset names, and Nodeset names.

---

## Phase F4: Unified C++ Facade, C ABI, Python API & CLI

**Target modules:** `meshx_api`, `meshx_c`, `meshx` CLI, `python/meshx`

- [x] **Step F4.1 — `meshx::api::Project` FEM Methods (`include/meshx/api/project.hpp`):**
  - `set_volume_block(volume_ids, block_id, block_name)`
  - `create_sideset(surface_ids, sideset_id, name, bc_type)` / `create_sideset_by_plane(...)`
  - `create_nodeset(node_ids, ...)` / `create_nodeset_by_surfaces(...)`
  - `generate_fem_mesh(const FemMeshSpec& spec, ProgressSink, CancelToken)`
  - `auto_refine_fem(const FemAutoRefineSpec& spec, ProgressSink, CancelToken)`
  - `Result<FemQualitySummary> verify_fem(double min_jacobian = 0.1)`
  - `Status export_fem(exo_path, msh_path = "", vtu_path = "", report_json_path = "")`
- [x] **Step F4.2 — C ABI & Python (`c_api.h`, `python/meshx/project.py`):**
  - Expose `meshx_generate_fem_mesh`, `meshx_verify_fem`, `meshx_export_exodus`, plus clean Python methods (`proj.mesh_fem(...)`, `proj.check_quality()`, `proj.export_exodus(...)`).
- [x] **Step F4.3 — CLI & Declarative Recipe (`src/cli/main.cpp`, `src/api/recipe.cpp`):**
  - Support `workbench: fem` in `recipe.yaml` and `meshx fem-convert in.step out.exo [--order 1|2] [--max-size ...] [--min-jacobian 0.1]`.

---

## Phase F5: Qt6 Multi-Workbench GUI (`meshx-gui`)

**Target modules:** `include/meshx/gui/`, `src/gui/`

- [x] **Step F5.1 — Top-Row Workbench Switcher (`main_window_menus.cpp`, `main_window.hpp`):**
  - Add `enum class WorkbenchMode { Dagmc, Fem };` to `AppState` / `MainWindow`.
  - Place a clean segmented control or combo box (`Workbench: DAGMC | FEM`) on the **top engineering toolbar** (plus `View -> Workbench` menu & `Ctrl+1` / `Ctrl+2` shortcuts; persist choice in `QSettings`).
  - Switching workbenches swaps only active UI views (`QStackedWidget`) while preserving the loaded CAD model, selection, camera, and undo stack.
- [x] **Step F5.2 — Workbench Toolbar Actions:**
  - Shared left group: `Import`, `Open`, `Save`, `Fit`, `Pick (V/S/M)`, `Theme`.
  - **DAGMC group:** `Run All`, `Verify DAGMC`, `Export .h5m`.
  - **FEM group:** `Mesh 3D`, `Auto-Refine`, `Check Quality`, `Export Exodus (.exo)`.
- [x] **Step F5.3 — New FEM Left Explorer Page (`fem_explorer_panel.hpp/.cpp`):**
  - Hosted inside `explorer_stack_` (`QStackedWidget`, page 1):
    - **Blocks Tab:** Tree of Element Blocks (`Block ID`, `Volume Name`, `Material`, `Tet Count`, `Min Jacobian` badge, visibility checkbox).
    - **Sidesets & Nodesets Tab:** Create/rename/delete Sidesets from selected surfaces or plane queries, assign FEM BC types (`Dirichlet`, `Neumann`, `Convection`, `Symmetry`, `Interface`), and manage Nodesets.
    - **Sizing Fields Tab:** Add/edit/remove entity-restricted size rules (`Volume`, `Surface`, `Curve`, target edge length, curvature pts/circle).
- [x] **Step F5.4 — New FEM Right Pipeline Page (`fem_pipeline_panel.hpp/.cpp`):**
  - Hosted inside `pipeline_stack_` (`QStackedWidget`, page 1):
    - 7-step FEM stepper:
      1. `Import CAD / Mesh`
      2. `Heal Geometry`
      3. `Imprint & Conformal Interfaces`
      4. `Element Blocks, Sidesets & Nodesets`
      5. `3D Volume Meshing (Gmsh HXT/Delaunay, Tet4/Tet10, Entity Sizing)`
      6. `Element Quality Audit & Auto-Refine`
      7. `Export (.exo / .msh / .vtu)`
    - FEM Context Inspector: displays block tet count, min/mean scaled Jacobian, max aspect ratio, and quick refine buttons.
- [x] **Step F5.5 — 3D Viewport FEM Visualization (`viewport_scene.cpp`, `viewport_widget.cpp`, `viewport_overlay.cpp`):**
  - Add FEM color modes: **Element Quality** (blue→yellow→red heat map by Scaled Jacobian / Aspect Ratio), **Element Block**, and **Sideset**.
  - **Interactive Tet Cross-Section Clipping:** When a section plane (`clip x/y/z`) cuts through a volumetric mesh in FEM mode, extract and render the intersected interior `TET4` faces clipped cleanly at the plane so users inspect interior tet grading and thin layers directly in 3D.
  - **Click-to-Zoom on Worst Element:** Clicking an inverted/low-Jacobian issue in `Problems` or `Report` frames the camera on that tetrahedron.

---

## Phase F6: Tests, Verification & Packaging Gates

- [x] **Step F6.1 — Unit & Integration Tests:**
  - `tests/unit/test_fem_quality.cpp`: Known regular tet (`Jacobian = 1.0`), skewed/degenerate tet, inverted tet (`Jacobian < 0`), hanging-node rejection, `TET4` vs `TET10` curvature error convergence.
  - `tests/unit/test_exodus_io.cpp`: Write multi-block + multi-sideset + nodeset `.exo`, verify NetCDF dimensions/variables (`eb_names`, `ss_names`, `elem_ss`, `side_ss` local face numbering `1..4`), and round-trip via `read_exodus()`.
  - `tests/unit/test_fem_refine.cpp`: Twisted/curved thin-wall model initially failing quality threshold converges to `passed == true` via `auto_refine_fem()`.
- [x] **Step F6.2 — GUI Widget Tests (`tests/gui/test_gui_widgets.cpp`):**
  - Verify switching `WorkbenchMode::Dagmc <-> WorkbenchMode::Fem` updates toolbar actions, explorer stack, and pipeline stack without resetting `Project` geometry.
  - Test creating a Sideset, running 3D Gmsh meshing + quality check, activating `ElementQuality` color mode + section slice, and exporting `.exo`.
- [x] **Step F6.3 — CI & Packaging (`ci.yml`, `CMakeLists.txt`):**
  - Add `libnetcdf-dev` to Ubuntu CI and CPack `.deb` runtime dependency list.
  - Enforce `python3 tools/check_repo_hygiene.py` (`<= 500` lines per file, SPDX headers, clean layer DAG).

---

## Recommended Implementation Order

1. **Phase F2 + F1.2/F1.3** (`FemQualityReport` + entity-restricted Gmsh sizing + `auto_refine`) — immediately upgrades mesh robustness on tricky curved models.
2. **Phase F3** (`write_exodus` via `libnetcdf`) — enables native zero-MOAB Exodus II export for MOOSE/Cardinal/ParaView.
3. **Phase F4** (`Project` FEM API + CLI + Python) — locks down the shared backend facade.
4. **Phase F5 + F6** (Top-bar **Workbench Switcher**, `FemExplorerWidget`, `FemPipelineWidget`, tet section-clip + quality heat-map, and full test coverage).
