CLI & Declarative Recipes
=========================

The ``meshx`` executable exposes the full conversion, inspection, verification, and retagging pipeline for headless scripts and CI.

CLI Commands
------------

``meshx inspect``
^^^^^^^^^^^^^^^^^

Inspect CAD/mesh files without converting:

.. code-block:: bash

   meshx inspect <cad-file>

Reports format, working/source units, volume/surface/curve/vertex counts, bounding box, and per-volume names, volumes, and colors.

``meshx convert``
^^^^^^^^^^^^^^^^^

Single-command conversion from CAD/mesh/Python script to verified DAGMC ``.h5m``:

.. code-block:: bash

   meshx convert <in-cad> <out.h5m> \
     [--material glob=mat] \
     [--deflection d] \
     [--mesher occt|gmsh] \
     [--gmsh-algo2d N] [--gmsh-algo3d N] \
     [--threads N] \
     [--volume-tets] \
     [--overlaps error|ignore|priority|split] \
     [--graveyard] \
     [--vtk out.vtk] \
     [--msh out.msh] \
     [--tet-h5m out_tet.h5m] \
     [--report out.json]

``meshx fem-convert``
^^^^^^^^^^^^^^^^^^^^^

Single-command CAD-to-Exodus II (``.exo``) finite-element conversion with optional ``TET4``/``TET10`` selection, Jacobian auto-refinement, and companion ``.msh`` / ``.vtu`` outputs:

.. code-block:: bash

   meshx fem-convert <in-cad> <out.exo> \
     [--order 1|2] \
     [--min-size s] [--max-size s] \
     [--min-jacobian 0.1] \
     [--auto-refine] [--refine-iters N] \
     [--material glob=mat] \
     [--msh out.msh] [--vtu out.vtu] \
     [--threads N] [--report out.json]

``meshx run``
^^^^^^^^^^^^^

Execute a declarative YAML or JSON recipe:

.. code-block:: bash

   meshx run <recipe.yaml>

For both ``convert`` and ``fem-convert``, ``--threads N`` sets the Gmsh meshing thread count (default 2, range 1–64).

``meshx verify``
^^^^^^^^^^^^^^^^

Run built-in watertight, orientation, BVH ray-parity, and overlap verification on an existing ``.h5m``, plus optional OpenMC checks:

.. code-block:: bash

   meshx verify <file.h5m> [--rays N] [--json out.json] \
     [--openmc] [--particles N] [--vol-samples N] [--openmc-python py]

``meshx retag``
^^^^^^^^^^^^^^^

Update material tags in an existing ``.h5m`` without re-faceting:

.. code-block:: bash

   meshx retag <in.h5m> -o <out.h5m> [--rename old=new] [--vol id=mat]

Recipe Reference
----------------

.. list-table::
   :header-rows: 1
   :widths: 24 18 58

   * - Key
     - Default
     - Description
   * - ``workbench``
     - ``dagmc``
     - Pipeline mode: ``dagmc`` or ``fem``
   * - ``units``
     - ``cm``
     - Target working unit (``cm``, ``mm``, ``m``)
   * - ``input``
     - required
     - Input CAD, mesh, or ``.py`` CAD script path
   * - ``heal`` / ``heal_tolerance``
     - ``true`` / ``1e-6``
     - Run OCCT ShapeFix healing
   * - ``imprint`` / ``fuzzy``
     - ``true`` / ``0.0``
     - Run conformal OCCT General Fuse imprint (``auto`` or float)
   * - ``overlaps``
     - ``error``
     - Overlap policy: ``error``, ``ignore``, ``priority``, or ``split``
   * - ``material``
     - —
     - Repeatable ``material: pattern=material`` line
   * - ``graveyard``
     - ``false``
     - Add outer vacuum graveyard bounding shell
   * - ``graveyard_margin`` / ``graveyard_thickness``
     - ``0.20`` / ``5.0``
     - Bounding margin fraction and shell wall thickness
   * - ``deflection`` / ``angular_deg``
     - ``0.0`` / ``15.0``
     - Chordal deflection (``0.0`` = auto thin-wall) and angular limit
   * - ``min_size`` / ``max_size``
     - ``0.0`` / ``0.0``
     - Explicit minimum / maximum Gmsh element sizes
   * - ``mesher``
     - ``occt``
     - ``occt`` (shared-edge) or ``gmsh``
   * - ``element_order``
     - ``1``
     - FEM tetrahedral order: ``1`` (``TET4``) or ``2`` (``TET10``)
   * - ``auto_refine`` / ``refine_iters`` / ``min_jacobian``
     - ``false`` / ``4`` / ``0.15``
     - Iterative FEM quality refinement options
   * - ``gmsh_algorithm_2d`` / ``gmsh_algorithm_3d``
     - ``5`` / ``10``
     - Gmsh 2D/3D meshing algorithms
   * - ``gmsh_threads``
     - ``2``
     - Gmsh meshing thread count (1–64); higher counts can use more memory
   * - ``volume_mesh``
     - ``false``
     - Also generate conformal 3D tetrahedra (forces Gmsh)
   * - ``ray_samples``
     - ``1000``
     - Number of BVH ray-parity samples per volume
   * - ``output`` / ``output_exo``
     - required
     - Output DAGMC ``.h5m`` (``output``) or Exodus II ``.exo`` (``output_exo``)
   * - ``output_vtk`` / ``output_vtu`` / ``output_msh`` / ``output_tet_h5m`` / ``output_report``
     - optional
     - Companion visualization, VTU, Gmsh, volumetric H5M, and JSON outputs
