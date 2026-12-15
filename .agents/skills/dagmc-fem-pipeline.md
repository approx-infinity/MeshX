# Skill: CAD, DAGMC & FEM Pipelines (Including Paramak & ParaStell)

**Scope:** `src/core/`, `src/geom/`, `src/facet/`, `src/dagmc/`, `src/fem/`, `src/verify/`, `python/meshx/cad_extract.py`, `examples/`

## Core Invariants
- **Working units (`cm`):** Scale explicit input units on import (`mm` -> `0.1`, `m` -> `100.0`, STEP `SI_UNIT` honored unless overridden).
- **Watertightness first (`ADR-2`):** Shared-edge conformal faceting is primary; geometric weld/seal is fallback and faceted-input path.
- **Single-pass imprinting:** Derive overlaps from `BOPAlgo_Builder` (`GeneralFuse`) history rather than redundant $O(N^2)$ pairwise booleans.
- **Zero MOAB runtime dependency (`ADR-5`):** Core `.h5m` I/O (`h5m_writer.cpp`, `h5m_reader.cpp`) uses native HDF5 `/tstt`.
- **Progress & cancellation:** Operations taking `> 1 s` must accept `ProgressSink` and `CancelToken`.
- **General geometry handling:** Never special-case filenames, entity names, or hardcoded bounding boxes.

## Pipeline Ordering
- **DAGMC:** Import -> remove plasma/void fillers if needed -> `heal` -> `imprint` -> assign materials + graveyard shell (`mat:Graveyard`) -> `facet` -> `verify` (`verify_openmc` optional) -> export `.h5m`.
- **FEM:** Import -> remove plasma cavity -> `heal` -> `imprint` -> blocks/sidesets/nodesets -> sizing / local refinement -> `mesh_fem` (Gmsh TET4/TET10) -> `check_quality` (`inverted_tets == 0`, positive scaled Jacobian) -> export `.exo` / `.msh` / `.vtu`.

## Python CAD Scripts (`Paramak`, `CadQuery`, `ParaStell`, `build123d`)
- Assign output to `result = ...` (or `reactor`, `assembly`, `model`, `solid`, `show_object(...)`); scripts must not export STEP/H5M files directly unless explicitly requested.
- Use installed `paramak.tokamak_from_plasma(...)` API (not legacy `paramak.Tokamak`).
- **ParaStell 360° stellarators (`EXP-007`):** Specify one field period in `toroidal_angles` (e.g., `0.0..90.0`) with `repeat=3` in `construct_invessel_build(...)`. Lofting a single closed `0.0..360.0` interval self-intersects at the `0° == 360°` seam.
- Validate scripts safely via `meshx_validate_python_script` / `pycad_introspect.validate_python_cad_script` before mutating live GUI state.
