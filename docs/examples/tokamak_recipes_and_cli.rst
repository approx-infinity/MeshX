Headless CLI, YAML Recipes & NumPy Extraction
================================================

This walkthrough applies the **MeshX CLI**, declarative **YAML recipes**, and zero-copy **NumPy** extraction to ``examples/simple_tokamak/model.py`` without writing boilerplate conversion scripts.

1. Inspect Any CAD or Script Model
----------------------------------

Inspect volume names, bounding box, and CAD volumes before meshing:

.. code-block:: bash

   meshx inspect examples/simple_tokamak/model.py

2. Single-Command CLI Conversion (DAGMC & FEM)
----------------------------------------------

Convert the tokamak model directly to a verified DAGMC ``.h5m`` surface model (and optional tetrahedral volume mesh):

.. code-block:: bash

   meshx convert examples/simple_tokamak/model.py simple_tokamak_surface.h5m \
     --mesher gmsh \
     --overlaps priority \
     --graveyard \
     --volume-tets \
     --tet-h5m simple_tokamak_volume.h5m \
     --material layer_1=copper \
     --material layer_2=copper \
     --material layer_3=tungsten \
     --material layer_4=Li4SiO4 \
     --material layer_5=steel \
     --report verify_report.json

Or generate an **Exodus II** finite-element mesh in one command:

.. code-block:: bash

   meshx fem-convert examples/simple_tokamak/model.py simple_tokamak.exo \
     --order 2 --min-size 8.0 --max-size 30.0 --threads 4

3. Declarative YAML Recipe
--------------------------

Save reproducible meshing settings in ``simple_tokamak.yaml`` and run via ``meshx run simple_tokamak.yaml`` or ``meshx.run_recipe("simple_tokamak.yaml")``:

.. code-block:: yaml

   units: cm
   input: examples/simple_tokamak/model.py
   heal: true
   heal_tolerance: 1.0e-6
   imprint: true
   overlaps: priority
   graveyard: true
   mesher: gmsh
   angular_deg: 15.0
   max_size: 25.0
   volume_mesh: true
   material: layer_1=copper
   material: layer_2=copper
   material: layer_3=tungsten
   material: layer_4=Li4SiO4
   material: layer_5=steel
   output: simple_tokamak_surface.h5m
   output_tet_h5m: simple_tokamak_volume.h5m
   output_report: verify_report.json

See :doc:`../cli_and_recipes` for the full CLI flag and YAML key reference.

4. Verify, Retag & In-Memory NumPy Extraction
---------------------------------------------

Post-process existing ``.h5m`` files without re-meshing, or stream triangle buffers directly into NumPy:

.. code-block:: bash

   # Update a material tag in place and run independent ray-parity verification
   meshx retag simple_tokamak_surface.h5m -o updated.h5m --rename steel=eurofer97
   meshx verify updated.h5m --rays 5000 --json verify_report.json

.. code-block:: python

   import meshx

   proj = meshx.Project(units="cm").import_cad("examples/simple_tokamak/model.py")
   proj.delete_volumes("plasma").heal(1e-6).imprint(overlaps="priority")
   proj.facet(angular_deg=15.0, max_mesh_size=25.0, mesher="gmsh")

   # Zero-copy NumPy arrays: nodes (N, 3) float64, tris (M, 3) uint32
   nodes, tris = proj.triangles()
   print(f"Triangles: {len(tris)}, Vertices: {len(nodes)}")
