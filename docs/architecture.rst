Architecture & Watertightness
=============================

Layered C++20 Design
--------------------

MeshX enforces a strict one-way dependency DAG verified in CI by ``tools/check_repo_hygiene.py``:

.. figure:: _static/images/pipeline_architecture.svg
   :alt: MeshX library dependency DAG and pipeline flow
   :align: center
   :width: 100%

   Enforced library layering: OpenCASCADE and NetCDF internals never cross ``meshx_api``.

- ``meshx_core``: Persistent entity IDs, ``Result<T>``, math, BVH, units, progress/cancellation.
- ``meshx_geom``: OCCT-first ``Model``, STEP/IGES/BREP XCAF import (preserving names, colors, units), ShapeFix healing, single-pass ``BOPAlgo_Builder`` (``GeneralFuse``) imprint/merge with shared-cell overlap detection, near-miss gap and split-contact diagnostics, and ``.meshx`` persistence.
- ``meshx_facet``: Primary shared-edge watertight extraction, thin-wall-aware deflection & curvature sizing, Gmsh 2D/3D conformal backend (Delaunay 2D + HXT 3D with automatic safe fallback), local volume/surface/curve/region sizing, and geometric weld/T-junction fallback for STL/OFF/OBJ/PLY/MSH.
- ``meshx_dagmc``: ``DagmcModel``, material/BC/graveyard groups, zero-MOAB native HDF5 ``/tstt`` + ``/meshx`` reader/writer, VTK/STL/MSH companion I/O.
- ``meshx_fem``: ``FemMesh``, element blocks, sidesets, nodesets, ``TET4`` / ``TET10`` meshing, adaptive Jacobian refinement, and Exodus II (``.exo``), Gmsh (``.msh``), and ParaView (``.vtu``) writers.
- ``meshx_verify``: Half-edge watertightness, signed-volume orientation, BVH ray-parity leak detection, faceted overlaps, CAD-vs-mesh volume deviation, FEM quality/Jacobian audits, and OpenMC subprocess validation.
- ``meshx_render``: GPU vertex/index mesh buffers and OpenGL 3.3 viewport scene helpers (depends only on ``meshx_core``, ``meshx_geom``, and ``meshx_facet``).
- ``meshx_api``: Single ``meshx::api::Project`` facade, YAML/JSON ``Recipe`` runner, Python CAD subprocess bridge, and ``libmeshx_c.so`` C ABI consumed by ``meshx`` CLI, ``python/meshx``, and ``meshx-gui``.

Watertight by Construction
--------------------------

.. figure:: _static/images/watertight_shared_edge.svg
   :alt: Shared-edge extraction vs unmerged T-junctions
   :align: center
   :width: 95%

   Every topological edge shared by imprinted faces emits one shared ``Poly_PolygonOnTriangulation`` vertex list, preventing boundary cracks and T-junctions by construction.

- **Single-pass overlap resolution:** When imprinting conformal volumes, MeshX runs ``BOPAlgo_Builder`` once and derives overlapping volume pairs directly from shared output solid cells in ``BRepTools_History`` — avoiding redundant pairwise boolean passes while preserving ``error``, ``priority``, and ``split`` semantics.
- **Consistent surface winding:** Shared boundary faces maintain canonical ``GEOM_SENSE_2`` orientation relative to forward/reverse volumes, ensuring zero flipped triangle patches and reliable downstream 3D tetrahedral meshing.

Auto Thin-Wall Deflection & Curvature Sizing
--------------------------------------------

When ``deflection=0.0`` (Auto), MeshX estimates each solid's minimum wall thickness from its volume-to-surface-area ratio (:math:`t \approx 2 V / A`) and tightens local linear deflection relative to both model diagonal and minimum wall thickness so thin plasma-facing armor layers remain crisp without over-tessellating bulky shields.

In Gmsh mode, ``angular_deg`` maps to ``Mesh.MeshSizeFromCurvature`` (:math:`360 / \text{angular\_deg}` segments per full circle, clamped between ``min_mesh_size`` and ``max_mesh_size``), keeping small-radius cylindrical components cleanly resolved with zero inverted facets.

DAGMC ``.h5m`` & FEM Exodus II Contracts
----------------------------------------

MeshX writes compliant HDF5 ``/tstt`` entities validated against MOAB, DAGMC, and OpenMC:

- ``/tstt/nodes/coordinates`` and ``/tstt/elements/Tri3/connectivity`` (plus optional ``Tet4`` volumetric mesh export)
- Surface, Volume, and Material/BC Group entity sets with ``CATEGORY``, ``GEOM_DIMENSION``, ``GLOBAL_ID``, ``GEOM_SENSE_2`` (with ``is_handle=1``), ``NAME`` (``mat:<material>`` / ``bc:<kind>``), ``FACETING_TOL``, and ``GEOMETRY_RESABS``
- Provenance metadata stored cleanly under ``/meshx`` (version, working unit, source unit, unit scale)

For finite-element workflows, ``meshx_fem`` and ``meshx_verify`` additionally enforce:

- Zero boundary surface-to-tet mismatches (``conformal_boundary == true``)
- Zero inverted elements (``inverted_tets == 0``), scaled-Jacobian and dihedral angle reporting, and per-volume relative volume error checks (``max_rel_volume_error``)
- Multi-block Exodus II (``.exo``) output with named element blocks, sidesets, and nodesets alongside ParaView ``.vtu`` quality fields
