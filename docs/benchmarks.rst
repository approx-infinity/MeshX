Benchmarks
==========

This page compares **MeshX**, **cad_to_dagmc**, and **Stellarmesh** on the 5-layer fusion tokamak geometry from :doc:`examples` (``examples/simple_tokamak/model.py``). The tables and findings below are automatically regenerated on each documentation deployment from ``benchmarks/tokamak_comparison/run_benchmark.py`` via ``benchmarks/tokamak_comparison/render_docs.py``.

Benchmark Design
----------------

To keep the comparison apples-to-apples, the benchmark suite under ``benchmarks/tokamak_comparison/`` separates CAD construction from meshing, runs each tool in a fresh subprocess, and checks every generated ``.h5m`` with an independent PyMOAB evaluator:

- **Frozen CAD geometry:** ``prepare_geometry.py`` evaluates ``examples/simple_tokamak/model.py`` once outside timed runs, strips the plasma region, and freezes the 5 solid layers (``central_solenoid``, ``tf_coil``, ``first_wall``, ``breeder_blanket``, ``vacuum_vessel``; outer radius ``810 cm``; exact OCCT total volume ``943,376,543.87 cm³``) into ``simple_tokamak.step`` in centimeter coordinates.
- **Matched meshing controls:** All three tools run single-threaded (``threads=1``) with ``max_mesh_size=25.0 cm``, ``min_mesh_size=5.0 cm``, and Gmsh 2D ``Delaunay`` surface meshing (``mesh_algorithm=5``).
- **Two separate tracks:**
  - **Surface track (``surface``):** Watertight DAGMC ``.h5m`` surface model with all 4 material tags (``copper``, ``tungsten``, ``Li4SiO4``, ``steel``).
  - **Volume track (``volume``):** Watertight DAGMC surface ``.h5m`` plus a conformal 3D tetrahedral volume mesh.
- **Process isolation & verification:** Each configuration runs ``1`` warmup followed by ``3`` timed subprocesses. Peak resident set size (RSS) is recorded per child process via ``resource.getrusage(RUSAGE_SELF).ru_maxrss``, and outputs are verified with ``evaluate_h5m.py`` for bounding-box scale, material tags, triangle/tet counts, per-volume CAD preservation, and surface triangle winding consistency.

.. include:: _generated/tokamak_results.rst

Architecture & Methodology Notes
--------------------------------

- **Curvature sizing vs. winding consistency:** MeshX enables ``Mesh.MeshSizeFromCurvature`` from ``angular_deg=15.0`` (``24`` points per full circle), producing inward-inscribed cross-sections on cylindrical coils without flipped normals. Without curvature sizing, coarse cylindrical faceting can flip edge winding on the innermost :math:`r = 10\text{ cm}` solenoid cylinder, artificially pushing its signed volume positive and cancelling negative shrinkage on outer shells.
- **Stellarmesh OCCT ABI workaround:** Under PyPI ``cadquery-ocp`` and ``gmsh``, Stellarmesh's default ``gmsh.model.occ.import_shapes_native_pointer`` raises ``GeomAdaptor_Surface::UContinuity``; ``run_stellarmesh.py`` therefore transfers shapes via temporary ``.brep`` files.
- **Gmsh 2D algorithm selection:** All three tools are aligned on Gmsh 2D ``Delaunay`` (``5``) because Stellarmesh's default ``AUTOMATIC`` (``MeshAdapt``) takes ~28 minutes on the large curved ``Surface of Revolution`` tokamak layers.

Reproducing Locally
-------------------

.. code-block:: bash

   # 1. Create or activate an environment with Paramak, CadQuery, Gmsh, MOAB, cad_to_dagmc, stellarmesh
   conda env create -f benchmarks/tokamak_comparison/environment.yml
   conda activate meshx-bench

   # 2. Freeze the tokamak STEP/BREP geometry once
   python3 benchmarks/tokamak_comparison/prepare_geometry.py

   # 3. Run the comparison benchmark (add --openmc if OPENMC_CROSS_SECTIONS is configured)
   python3 benchmarks/tokamak_comparison/run_benchmark.py \
     --tracks surface volume \
     --mesh-sizes 25.0 \
     --min-mesh-size 5.0 \
     --threads 1 \
     --warmups 1 \
     --runs 3

   # 4. Regenerate the Sphinx benchmark include file
   python3 benchmarks/tokamak_comparison/render_docs.py

MeshX also includes an internal C++ DAGMC pipeline benchmark binary (``bench_pipeline`` in ``benchmarks/bench_pipeline.cpp``) covering a 5×5 pin-lattice assembly (26 volumes) across imprint, faceting, verification, and ``.h5m`` export.
