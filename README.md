# MeshX

**MeshX** converts CAD assemblies and parametric Python models into **watertight DAGMC `.h5m` models** for Monte Carlo particle transport (OpenMC, MCNP via DAG-MCNP, FLUKA, Geant4, etc.).

- **Core**: C++20 (OpenCASCADE + native HDF5 `/tstt` + optional Gmsh)
- **Interfaces**: Python API (`import meshx` with CadQuery, Paramak, build123d support), CLI (`meshx`), and Qt6 OpenGL desktop GUI (`meshx-gui`)
- **Pipeline**: import CAD / Python script -> heal -> imprint & merge -> assign materials & BCs -> facet (watertight by construction) -> verify (half-edge, BVH ray-parity, OpenMC) -> write `.h5m` / `.vtk` / `.msh`
- **Coding philosophy**: *Always keep it simple* — rigorous geometry/topology algorithms written in plain, direct, easy-to-read code.

## Quick Start

```bash
# Build headless + tests
cmake --preset dev && cmake --build --preset dev -j"$(nproc)"
ctest --preset dev --output-on-failure

# Build Qt6 desktop GUI + .deb package
cmake --preset gui && cmake --build --preset gui -j"$(nproc)"
cpack --config build/gui/CPackConfig.cmake -B build/pkg
```

## Documentation & GitHub Pages

Sphinx documentation (`.rst` sources and API reference) lives in [`docs/`](docs/index.rst) and deploys automatically via [`.github/workflows/docs.yml`](.github/workflows/docs.yml):

- **Website**: `https://approx-infinity.github.io/MeshX/` *(deployed automatically from GitHub Pages)*
- **Local doc build**:

```bash
pip install -r docs/requirements.txt
PYTHONPATH=python sphinx-build -b html docs docs/_build/html
```

See [steps.md](steps.md) for the implementation roadmap and [AGENT.md](AGENT.md) for engineering conventions.
