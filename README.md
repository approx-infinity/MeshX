<div align="center">
  <img src="docs/_static/meshx.svg" alt="MeshX Logo" width="76" />
  <h1>MeshX</h1>
  <p>
    <strong>CAD-to-Mesh Pipeline &amp; Desktop Workspace for DAGMC Neutronics and 3D Finite-Element Analysis</strong>
  </p>
  <p>
    <a href="https://approx-infinity.github.io/MeshX/">Documentation</a> ·
    <a href="docs/installation.rst">Installation</a> ·
    <a href="https://github.com/approx-infinity/MeshX/releases">Releases (.deb)</a> ·
    <a href="docs/benchmarks.rst">Benchmarks</a> ·
    <a href="docs/examples.rst">Examples</a>
  </p>
</div>

---

> **From B-Rep CAD to Simulation-Ready Meshes — Zero MOAB Runtime Dependencies.**

**MeshX** transforms native CAD assemblies and parametric Python models into **watertight DAGMC `.h5m` geometries** for Monte Carlo radiation transport ([OpenMC](https://openmc.org/), DAG-MCNP, FLUKA, Geant4) and **conformal 3D tetrahedral meshes** for finite-element analysis (Exodus II `.exo`, ParaView `.vtu`, Gmsh `.msh`).

Powered by a **C++20 OpenCASCADE** core, MeshX delivers a single, reproducible pipeline across four interfaces:

| Interface | Target Workflow |
| :--- | :--- |
| **Python API (`import meshx`)** | Scripted workflows, Jupyter notebooks, NumPy array extraction, and Paramak / ParaStell / CadQuery integration |
| **Command Line (`meshx`)** | Headless batch conversion, DAGMC verification, material retagging, and CI pipelines |
| **Declarative Recipes** | Version-controlled `YAML` / `JSON` pipeline specifications for reproducible meshing |
| **Desktop Studio (`meshx-gui`)** | Interactive Qt6 + OpenGL 3.3 viewport with entity picking, local refinement, and live diagnostics |

---

## Highlights

- **CAD & Parametric Geometry:** Native `STEP`, `IGES`, and `BRep` import (preserving XCAF assembly names and materials) alongside direct in-memory extraction for **CadQuery**, **Paramak**, **ParaStell** (plus YAML configs), and **build123d**.
- **Single-Pass Conformal Imprinting:** Tolerance-aware healing, BVH-accelerated overlap detection and resolution (`error`, `priority`, `split`), near-miss gap diagnostics, and shared-interface preservation.
- **Watertight Surface & 3D FEM Meshing:** Curvature-aware Gmsh and OpenCASCADE faceting, linear (`TET4`) and quadratic (`TET10`) tetrahedral generation, boundary layer/curve/surface sizing overrides, and local Jacobian refinement.
- **Built-In Verification:** Half-edge watertightness checks, BVH ray-parity leak testing, scaled-Jacobian element quality audits, and optional OpenMC transport verification.

---

## Contributing & License

Contributions are welcome — see [CONTRIBUTING.md](CONTRIBUTING.md) and [AGENTS.md](AGENTS.md) for development guidelines.  
MeshX is open-source software released under the **BSD-3-Clause** License.
