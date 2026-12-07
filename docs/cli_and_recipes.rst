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

``meshx run``
^^^^^^^^^^^^^

Execute a declarative YAML or JSON recipe:

.. code-block:: bash

   meshx run <recipe.yaml>

For ``fem-convert``, ``--threads N`` sets the Gmsh meshing thread count as well.
Both commands default to 2 threads; values from 1 to 64 are supported.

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
     - Glob rule ``pattern=material`` (repeatable)
   * - ``graveyard``
     - ``false``
     - Add outer vacuum graveyard bounding shell
   * - ``graveyard_margin`` / ``graveyard_thickness``
     - ``0.20`` / ``5.0``
     - Bounding margin fraction and shell wall thickness
   * - ``deflection`` / ``angular_deg``
     - ``0.0`` / ``15.0``
     - Chordal deflection (``0.0`` = auto thin-wall) and angular limit
   * - ``mesher``
     - ``occt``
     - ``occt`` (shared-edge) or ``gmsh``
   * - ``gmsh_algorithm_2d`` / ``gmsh_algorithm_3d``
     - ``5`` / ``10``
     - Gmsh 2D/3D meshing algorithms
   * - ``gmsh_threads``
     - ``2``
     - Gmsh meshing thread count (1–64); higher counts can use more memory
   * - ``volume_tets``
     - ``false``
     - Also generate conformal 3D tetrahedra (forces Gmsh)
   * - ``ray_samples``
     - ``1000``
     - Number of BVH ray-parity samples per volume
   * - ``output``
     - required
     - Output DAGMC ``.h5m`` path
   * - ``output_vtk`` / ``output_msh`` / ``output_tet_h5m`` / ``output_report``
     - optional
     - Companion visualization, mesh, volumetric H5M, and JSON outputs
