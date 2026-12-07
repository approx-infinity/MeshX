Installation
============

MeshX targets zero-hassle native desktop/CLI usage on Linux as well as full scripted workflows in Python and Conda.

1. Native Ubuntu ``.deb`` Package (Recommended for End Users)
-------------------------------------------------------------

Download the prebuilt Ubuntu 24.04 or 26.04 (``amd64``) Debian package from `GitHub Releases <https://github.com/approx-infinity/MeshX/releases>`_:

.. list-table::
   :header-rows: 1
   :widths: 16 24 60

   * - Version
     - Platform
     - Package Download
   * - ``0.1.0``
     - Ubuntu 24.04 (``amd64``)
     - `meshx_0.1.0-ubuntu24.04_amd64.deb <https://github.com/approx-infinity/MeshX/releases/latest/download/meshx_0.1.0-ubuntu24.04_amd64.deb>`_
   * - ``0.1.0``
     - Ubuntu 26.04 (``amd64``)
     - `meshx_0.1.0-ubuntu26.04_amd64.deb <https://github.com/approx-infinity/MeshX/releases/latest/download/meshx_0.1.0-ubuntu26.04_amd64.deb>`_

Install from the terminal (automatically resolves runtime OpenCASCADE, HDF5, Gmsh, and Qt6 dependencies — no Conda needed):

.. code-block:: bash

   # Ubuntu 24.04
   wget https://github.com/approx-infinity/MeshX/releases/latest/download/meshx_0.1.0-ubuntu24.04_amd64.deb
   sudo apt install ./meshx_0.1.0-ubuntu24.04_amd64.deb

   # Ubuntu 26.04
   wget https://github.com/approx-infinity/MeshX/releases/latest/download/meshx_0.1.0-ubuntu26.04_amd64.deb
   sudo apt install ./meshx_0.1.0-ubuntu26.04_amd64.deb

Or build the ``.deb`` package from source:

.. code-block:: bash

   cmake --preset gui
   cmake --build --preset gui -j"$(nproc)"
   cpack --config build/gui/CPackConfig.cmake -B build/pkg
   sudo apt install ./build/pkg/meshx_0.1.0_amd64.deb

This installs:

- ``meshx`` — headless CLI (``inspect``, ``convert``, ``run``, ``verify``, ``retag``)
- ``meshx-gui`` — Qt6 + OpenGL 3.3 desktop application + desktop launcher
- ``libmeshx_c.so`` — ABI-stable C library for Python (``import meshx``)
- ``meshx`` Python package under ``/usr/lib/python3/dist-packages/meshx``

2. Building from Source (CMake Presets)
---------------------------------------

System prerequisites on Ubuntu 24.04:

.. code-block:: bash

   sudo apt-get update
   sudo apt-get install -y \
     cmake ninja-build g++ \
     libocct-foundation-dev libocct-modeling-data-dev \
     libocct-modeling-algorithms-dev libocct-data-exchange-dev \
     libocct-ocaf-dev libhdf5-dev catch2 nlohmann-json3-dev \
     qt6-base-dev libgl1-mesa-dev libglu1-mesa-dev gmsh

Configure, build, and test using presets in ``CMakePresets.json``:

.. code-block:: bash

   # Headless Debug build + 14 test suites
   cmake --preset dev
   cmake --build --preset dev -j"$(nproc)"
   ctest --preset dev --output-on-failure

   # Release build with Qt6 Desktop GUI + 16 test suites
   cmake --preset gui
   cmake --build --preset gui -j"$(nproc)"
   ctest --test-dir build/gui --output-on-failure

Available CMake options:

.. list-table::
   :header-rows: 1
   :widths: 28 14 58

   * - Option
     - Default
     - Purpose
   * - ``MESHX_WITH_GUI``
     - ``OFF``
     - Build Qt6 OpenGL desktop GUI (``meshx-gui``) and widget tests
   * - ``MESHX_WITH_PYTHON``
     - ``OFF``
     - Enable nanobind extension detection (``ctypes`` wrapper builds automatically)
   * - ``MESHX_WITH_MOAB``
     - ``OFF``
     - Optional MOAB/DAGMC oracle integration
   * - ``MESHX_BUILD_TESTS``
     - ``ON``
     - Build C++, Python API, and GUI test suites

3. Python Package (``pip install``) & Optional Integrations
------------------------------------------------------------

Install ``meshx`` (compiles and bundles ``libmeshx_c.so`` and the ``meshx`` CLI
via ``scikit-build-core`` against your system or Conda OpenCASCADE and HDF5
development libraries):

.. code-block:: bash

   # Install from a local checkout
   pip install .

   # Or directly from GitHub
   pip install "git+https://github.com/approx-infinity/MeshX.git"

   # Editable developer install with optional CAD/NumPy extras
   pip install -e ".[all]"

Optional extras in ``pyproject.toml``:

- ``pip install ".[cadquery]"`` — CadQuery ``Workplane``, ``Shape``, and ``Assembly`` import
- ``pip install ".[paramak]"`` — Paramak ``Reactor``, ``tokamak_from_plasma``, and radial-build components
- ``pip install ".[build123d]"`` — build123d ``Shape``, ``Part``, and ``Compound`` import
- ``pip install ".[numpy]"`` — zero-copy ``Project.triangles()`` NumPy arrays

4. Conda Developer / OpenMC Verification Environment
----------------------------------------------------

To run external DAGMC and OpenMC transport verification locally:

.. code-block:: bash

   conda env create -f environment.yml
   conda activate meshx
   cmake --preset dev && cmake --build --preset dev -j
   ctest --preset dev --output-on-failure

Environment variable overrides recognized at runtime:

- ``MESHX_LIB`` — explicit path to ``libmeshx_c.so``
- ``MESHX_CAD_PYTHON`` / ``MESHX_PYTHON`` — Python executable used by the GUI/CLI to execute ``.py`` CAD scripts
- ``MESHX_OPENMC_PYTHON`` — Python executable with ``openmc`` installed for ``verify_openmc``
- ``MESHX_GMSH_BIN`` — explicit path to the ``gmsh`` binary
