<div align="center">
  <img src="docs/_static/meshx.svg" alt="MeshX Logo" width="72" />
  <h1>MeshX</h1>
  <p>
    <strong>CAD-to-Mesh Pipeline &amp; Desktop Workspace for DAGMC Neutronics and 3D Finite-Element Analysis</strong>
  </p>
  <p>
    <a href="https://approx-infinity.github.io/MeshX/">Documentation</a> ·
    <a href="https://github.com/approx-infinity/MeshX/releases">Releases (.deb)</a> ·
    <a href="docs/benchmarks.rst">Benchmarks</a> ·
    <a href="docs/examples.rst">Examples</a>
  </p>
</div>

---

**MeshX** converts CAD assemblies and parametric Python models into **watertight DAGMC `.h5m` models** for Monte Carlo radiation transport ([OpenMC](https://openmc.org/), DAG-MCNP, FLUKA, Geant4) and **conformal 3D tetrahedral meshes** (Exodus II `.exo`, ParaView `.vtu`, Gmsh `.msh`).

Built on a C++20 OpenCASCADE core with **zero MOAB runtime dependencies**, MeshX exposes the same pipeline uniformly through Python (`import meshx`), the `meshx` CLI, declarative YAML/JSON recipes, and the Qt6 + OpenGL 3.3 `meshx-gui` desktop application.

## Highlights

- **CAD & Parametric Inputs:** Native STEP, IGES, and BRep (with XCAF assembly names/materials) plus in-memory Python extraction for CadQuery, Paramak, and build123d.
- **Single-Pass Conformal Imprinting:** Tolerance healing, overlap detection/resolution (`error`, `priority`, `split`), near-miss gap diagnostics, and split-contact interface preservation.
- **Watertight Surface & 3D FEM Meshing:** Curvature-aware Gmsh and OpenCASCADE faceting, linear (`TET4`) and quadratic (`TET10`) tetrahedral meshing, and local Jacobian refinement.
- **Built-In Verification:** Half-edge watertightness, BVH ray-parity leak checks, scaled-Jacobian FEM audits, and optional OpenMC transport verification.

## Quick Start

Install the Python package (bundles `libmeshx_c.so` and the `meshx` CLI) or the native Ubuntu `.deb` package:

```bash
# Ubuntu 24.04 (includes meshx-gui, CLI, and Python package; see docs for 26.04)
wget https://github.com/approx-infinity/MeshX/releases/latest/download/meshx_0.1.0-ubuntu24.04_amd64.deb
sudo apt install ./meshx_0.1.0-ubuntu24.04_amd64.deb

# Or Python package via pip (requires OCCT and HDF5 dev libraries)
pip install "git+https://github.com/approx-infinity/MeshX.git"
```

For Ubuntu 26.04, source builds, CMake presets, and usage guides, see the **[Documentation](https://approx-infinity.github.io/MeshX/)** and **[Installation Guide](docs/installation.rst)**.

## Contributing & License

See [CONTRIBUTING.md](CONTRIBUTING.md) and [AGENTS.md](AGENTS.md). MeshX is released under the **BSD-3-Clause** License.
