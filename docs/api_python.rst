Python API Reference
====================

High-Level Module (``meshx``)
-----------------------------

.. automodule:: meshx
   :members:
   :undoc-members:
   :show-inheritance:

Project & Pipeline Functions
----------------------------

.. automodule:: meshx.project
   :members: Project, VolumeInfo, VerifyReport, FemQualityReport, from_cadquery, from_paramak, from_build123d, from_brep_bytes, verify_h5m, retag, run_recipe, is_gmsh_available
   :member-order: bysource

In-Memory Python CAD Extraction
-------------------------------

.. automodule:: meshx.cad_extract
   :members: ExtractedSolid, extract_solids, apply_material_tags, solids_to_brep_bytes
   :member-order: bysource
