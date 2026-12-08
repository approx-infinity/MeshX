# Simple Tokamak Benchmark: MeshX vs. cad_to_dagmc vs. Stellarmesh

Compares **MeshX**, **cad_to_dagmc**, and **Stellarmesh** on the 5-layer tokamak model from [examples/simple_tokamak/model.py](../../examples/simple_tokamak/model.py) (`central_solenoid`, `tf_coil`, `first_wall`, `breeder_blanket`, `vacuum_vessel`) in centimeter coordinates (`major_radius = 450 cm`).

## Setup

Create the comparison environment containing Paramak, CadQuery, Gmsh, MOAB, OpenMC, `cad_to_dagmc`, `stellarmesh`, and `meshx`:

```bash
conda env create -f benchmarks/tokamak_comparison/environment.yml
conda activate meshx-bench

# Build and install meshx into the active conda environment
cmake --preset release && cmake --build build/release -j
pip install --no-build-isolation -e .
```

## Running the Benchmark

1. **Freeze the exact input geometry once** (outside timed runs):
   ```bash
   python3 benchmarks/tokamak_comparison/prepare_geometry.py
   ```
   This writes `artifacts/simple_tokamak.brep`, `artifacts/simple_tokamak.step` (with `CM` STEP units), and `artifacts/metadata.json` containing exact OCCT reference volumes and bounding box.

2. **Run isolated subprocess benchmarks** (`--tracks surface volume`, default `max_mesh_size=25.0 cm`):
   ```bash
   python3 benchmarks/tokamak_comparison/run_benchmark.py \
     --tracks surface volume \
     --mesh-sizes 50 25 10 \
     --threads 1 4 \
     --runs 5 --warmups 1 \
     --openmc
   ```
   Outputs are written to `benchmarks/tokamak_comparison/results/`:
   - `raw_runs.json` — per-phase timings and peak RSS (`ru_maxrss`) for every run
   - `summary.csv` — median/min/max runtime, memory, triangle/tet counts, volume error, OpenMC throughput
   - `summary.md` — Markdown comparison table

3. **Inspect any `.h5m` standalone** with MOAB + optional OpenMC transport:
   ```bash
   python3 benchmarks/tokamak_comparison/evaluate_h5m.py \
     --h5m benchmarks/tokamak_comparison/results/meshx_surface_h25_t1/surface.h5m \
     --metadata benchmarks/tokamak_comparison/artifacts/metadata.json \
     --openmc
   ```

## Design Notes
- **Separate Tracks:** `surface` benchmarks watertight DAGMC surface meshing only; `volume` benchmarks surface + conformal 3D tetrahedral meshing so each tool is compared apples-to-apples.
- **Process Isolation:** Each iteration spawns a clean subprocess so C++ allocator caches (OCCT, Gmsh, MOAB) do not leak across timings or skew peak RSS.
- **Independent Verification:** `evaluate_h5m.py` uses PyMOAB directly to verify triangle/tet counts, unit scale (`bbox_cm`), material tags (`mat:*`), CAD volume preservation (`% error`), and OpenMC ray-trace throughput (`particles/sec` and lost particles).
