Benchmarks
==========

This page compares **MeshX**, **cad_to_dagmc**, and **Stellarmesh** on the 5-layer fusion tokamak geometry from :doc:`examples` (``examples/simple_tokamak/model.py``).

Benchmark Design
----------------

To keep the comparison apples-to-apples, the benchmark suite under ``benchmarks/tokamak_comparison/`` separates CAD construction from meshing, runs each tool in a fresh subprocess, and checks every generated ``.h5m`` with an independent PyMOAB evaluator:

- **Frozen CAD geometry:** ``prepare_geometry.py`` evaluates ``examples/simple_tokamak/model.py`` once outside timed runs, strips the plasma region, and freezes the 5 solid layers (``central_solenoid``, ``tf_coil``, ``first_wall``, ``breeder_blanket``, ``vacuum_vessel``; outer radius ``810 cm``; exact OCCT total volume ``943,376,543.87 cm³``) into ``simple_tokamak.step`` in centimeter coordinates.
- **Matched meshing controls:** All three tools run single-threaded (``threads=1``) with ``max_mesh_size=25.0 cm``, ``min_mesh_size=5.0 cm``, and Gmsh 2D ``Delaunay`` surface meshing (``mesh_algorithm=5``).
- **Two separate tracks:**
  - **Surface track (``surface``):** Watertight DAGMC ``.h5m`` surface model with all 4 material tags (``copper``, ``tungsten``, ``Li4SiO4``, ``steel``).
  - **Volume track (``volume``):** Watertight DAGMC surface ``.h5m`` plus a conformal 3D tetrahedral volume mesh.
- **Process isolation & verification:** Each configuration runs ``1`` warmup followed by ``3`` timed subprocesses. Peak resident set size (RSS) is recorded per child process via ``resource.getrusage(RUSAGE_SELF).ru_maxrss``, and outputs are verified with ``evaluate_h5m.py`` for bounding-box scale, material tags, triangle/tet counts, per-volume CAD preservation, and surface triangle winding consistency.

Tokamak Comparison Results
--------------------------

Measured in the ``moose`` Conda environment using **MeshX** ``0.1.0`` (``build/release/libmeshx_c.so``), **cad_to_dagmc** ``0.14.2``, **Stellarmesh** ``2.2.0``, and **Gmsh** ``4.15.2``:

.. list-table:: ``simple_tokamak`` at ``max_mesh_size = 25.0 cm``, ``min_mesh_size = 5.0 cm``, ``threads = 1``
   :header-rows: 1
   :widths: 17 8 11 12 9 9 8 9 9 8

   * - Tool
     - Track
     - Median (s)
     - Min..Max (s)
     - Peak RSS (MB)
     - Triangles
     - Tets
     - Total Vol Err (%)
     - Max Vol Err (%)
     - Flipped Edges
   * - **cad_to_dagmc (0.14.2)**
     - surface
     - **5.181**
     - 4.578..5.285
     - 643.0
     - 110,004
     - 0
     - 0.0031%
     - **0.6121%**
     - 104
   * - **meshx (0.1.0)**
     - surface
     - 5.319
     - 5.255..5.377
     - **465.4**
     - 122,554
     - 0
     - 0.0235%
     - 0.8455%
     - **0**
   * - **stellarmesh (2.2.0)**
     - surface
     - 6.621
     - 6.607..6.632
     - 777.4
     - 164,286
     - 0
     - 0.0026%
     - **0.6121%**
     - 104
   * - **meshx (0.1.0)**
     - volume
     - **12.313**
     - 12.285..12.413
     - **476.1**
     - 122,554
     - **488,644**
     - 0.0235%
     - 0.8455%
     - **0**
   * - **cad_to_dagmc (0.14.2)**
     - volume
     - Failed
     - —
     - —
     - —
     - —
     - —
     - —
     - —
   * - **stellarmesh (2.2.0)**
     - volume
     - Failed
     - —
     - —
     - —
     - —
     - —
     - —
     - —

All passing outputs contained the 5 expected DAGMC volume sets, all 4 material groups (``copper``, ``tungsten``, ``Li4SiO4``, ``steel``), zero unmatched volume boundary edges, and matched the ``[-810, 810] × [-810, 810] × [-510, 510] cm`` geometry extent. Output file sizes on disk were ``5.17 MB`` (MeshX surface ``.h5m``) plus ``24.57 MB`` (MeshX tetrahedral ``.h5m``), ``5.71 MB`` (``cad_to_dagmc``), and ``5.97 MB`` (Stellarmesh).

Per-Volume CAD Error & Normal Consistency
-----------------------------------------

Breaking the surface volume check down by component clarifies why the **total summed error** looks smaller for ``cad_to_dagmc`` and Stellarmesh (``~0.003%``) than MeshX (``0.0235%``):

.. list-table:: Per-volume CAD volume error on the ``surface`` track
   :header-rows: 1
   :widths: 20 18 15 15 15 17

   * - Component
     - CAD Volume (cm³)
     - MeshX Err
     - ``cad_to_dagmc`` Err
     - Stellarmesh Err
     - Notes
   * - ``central_solenoid`` (r=10..40)
     - 4,806,636.76
     - -0.6925%
     - +0.6121%
     - +0.6121%
     - MeshX: 0 flipped edges; others: 104 flipped edges on r=10
   * - ``tf_coil`` (r=40..90)
     - 20,828,759.29
     - -0.8455%
     - +0.0065%
     - +0.0080%
     - MeshX: uniform 24-gon chordal shrinkage
   * - ``first_wall``
     - 101,076,661.32
     - -0.0017%
     - +0.0027%
     - -0.0018%
     - Matched accuracy across tools
   * - ``breeder_blanket``
     - 744,018,439.50
     - +0.0003%
     - +0.0005%
     - +0.0005%
     - Matched accuracy across tools
   * - ``vacuum_vessel``
     - 72,646,047.00
     - -0.0176%
     - -0.0116%
     - -0.0116%
     - Matched accuracy across tools

- **Why MeshX's summed error is -0.0235%:** MeshX enables ``Mesh.MeshSizeFromCurvature`` from ``angular_deg=15.0`` (``24`` points per full circle), producing clean, inward-inscribed 24-gon cross-sections on ``tf_coil`` and ``central_solenoid`` with zero flipped normals (``0`` flipped winding edges). Because every curved surface shrinks slightly inward, the negative errors accumulate cleanly rather than cancelling out; tightening ``angular_deg`` (e.g., to ``7.5°``) cuts this :math:`O(1/N^2)` chordal shrinkage by ~4×.
- **Why cad_to_dagmc and Stellarmesh show ~0.003% total:** Without curvature sizing, Gmsh meshed the :math:`r = 10\text{ cm}` inner solenoid cylinder with only 7 circumferential vertices and **104 flipped winding edges** (``109`` of ``392`` triangles pointing outward instead of inward), artificially pushing ``central_solenoid`` positive (``+29,423 cm³`` / ``+0.6121%``) and cancelling the negative shrinkage on ``vacuum_vessel`` (``-8,412 cm³``).

Key Findings
------------

1. **Conformal 3D volume meshing reliability:** On the ``volume`` track, **MeshX** was the only tool to complete the coupled surface + 3D tetrahedral pipeline (``488,644`` tetrahedra in ``12.31 s`` median). Both ``cad_to_dagmc`` and ``stellarmesh`` failed 3D meshing on the 360° periodic cylinder seam (``Invalid boundary mesh (overlapping facets) on surface 4`` in Gmsh Delaunay 3D; Stellarmesh also failed with ``HXT 3D mesh failed`` under HXT).
2. **Lowest memory footprint:** MeshX used the least peak RAM (``465.4 MB`` on ``surface``, ``476.1 MB`` on ``volume``) compared to ``cad_to_dagmc`` (``643.0 MB``) and ``stellarmesh`` (``777.4 MB``), enabled by its C++20 core without PyMOAB or CadQuery runtime overhead during meshing and ``.h5m`` export.
3. **Surface phase breakdown:** In ``raw_runs.json`` for the ``surface`` track, MeshX spent ``0.16–0.17 s`` in import, ``2.44–2.58 s`` in single-pass healing/imprinting/overlap check, ``2.50–2.72 s`` in Gmsh meshing, and ``0.005–0.008 s`` in ``.h5m`` export (``5.32 s`` median total). By comparison, ``cad_to_dagmc`` spent ``0.09–0.10 s`` in import and ``4.49–5.19 s`` in combined imprint/mesh/export (``5.18 s`` median), and Stellarmesh spent ``0.12–0.13 s`` in import, ``1.34–1.37 s`` in imprint, ``3.96–3.98 s`` in mesh, and ``1.16–1.18 s`` in PyMOAB ``.h5m`` export (``6.62 s`` median).
4. **Methodology & environment notes:**

   - **Stellarmesh OCCT ABI workaround:** Under PyPI ``cadquery-ocp 7.9.3.1.1`` and ``gmsh 4.15.2``, Stellarmesh's default ``gmsh.model.occ.import_shapes_native_pointer`` raised ``OpenCASCADE exception GeomAdaptor_Surface::UContinuity``; ``run_stellarmesh.py`` therefore transfers shapes via temporary ``.brep`` files.
   - **Gmsh 2D algorithm selection:** Stellarmesh's default ``GmshSurfaceAlgo.AUTOMATIC`` (``MeshAdapt``) required ~28 minutes on a single warmup run due to the large curved ``Surface of Revolution`` tokamak layers before aligning all three tools on Gmsh 2D ``Delaunay`` (``5``).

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

MeshX also includes an internal C++ DAGMC pipeline benchmark binary (``bench_pipeline`` in ``benchmarks/bench_pipeline.cpp``) covering a 5×5 pin-lattice assembly (26 volumes) across imprint, faceting, verification, and ``.h5m`` export.
