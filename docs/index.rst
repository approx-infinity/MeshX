MeshX
=====

MeshX is an open-source CAD-to-mesh pipeline and desktop workspace for converting
CAD assemblies and parametric Python models into watertight DAGMC ``.h5m``
surface models for Monte Carlo radiation transport (`OpenMC <https://openmc.org/>`_,
DAG-MCNP, FLUKA, Geant4) and conformal 3D finite-element meshes (``.exo``,
``.msh``, ``.vtu``). It supports native STEP, IGES, and BRep imports with full
XCAF assembly metadata as well as parametric Python geometry scripts authored
with CadQuery, Paramak, and build123d.

Built on a C++20 OpenCASCADE core with zero MOAB runtime dependencies, MeshX
provides shared-edge conformal faceting, half-edge and BVH ray-parity
watertightness verification, and Gmsh-backed linear (``TET4``) and quadratic
(``TET10``) tetrahedral meshing with local Jacobian refinement. All capabilities
are exposed uniformly through the ``meshx`` CLI, declarative YAML/JSON
recipes, an ABI-stable Python API (``import meshx``), and the Qt6 + OpenGL 3.3
``meshx-gui`` application. Source code and issue tracking are hosted on
`GitHub <https://github.com/approx-infinity/MeshX>`_.

.. admonition:: Quick Install on Ubuntu 24.04 & 26.04
   :class: tip

   Prebuilt ``amd64`` Debian packages are published for Ubuntu 24.04 and 26.04
   and install ``meshx``, ``meshx-gui``, ``libmeshx_c.so``, and the Python
   ``meshx`` package with system OpenCASCADE, HDF5, Gmsh, and Qt6 dependencies.
   See :doc:`installation` for download links, CMake preset builds, and Conda
   developer environments.

Contents
--------

.. toctree::
   :maxdepth: 1

   installation
   benchmarks
   examples
   gui
   cli_and_recipes
   mcp_and_agents
   agent_guide
   architecture
   api_python
   api_cpp
