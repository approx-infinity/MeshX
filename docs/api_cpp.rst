C++20 & C ABI Reference
=======================

C++20 Facade (``include/meshx/api/project.hpp``)
------------------------------------------------

``meshx::api::Project`` is the single entry point used by the CLI, Python facade, and Qt6 GUI. No OpenCASCADE or HDF5 types cross this boundary.

.. code-block:: cpp

   #include "meshx/api/project.hpp"

   meshx::api::Project proj(meshx::LengthUnit::Centimeter);
   proj.import_cad("blanket.step");
   proj.heal(1e-6, /*unify_faces=*/false);
   proj.imprint(0.0, "priority");
   proj.assign_from_cad_names();
   proj.assign_material_by_glob("breeder*", "Li4SiO4");
   proj.enable_graveyard(0.20, 0.0, 5.0);
   proj.facet(/*deflection=*/0.0, /*angular_deg=*/15.0);

   auto rep = proj.verify(/*ray_samples=*/10000);
   if (rep.is_ok() && rep.value().watertight) {
     proj.export_dagmc("blanket.h5m", "blanket.vtk", "report.json");
   }

Core API Types
--------------

- ``meshx::api::VolumeSummary`` — ``id``, ``name``, ``material``, ``color``, ``volume``, ``bbox``
- ``meshx::api::SurfaceSummary`` — ``id``, ``fwd_vol``, ``rev_vol``, ``area``, ``bc``
- ``meshx::api::VerifySummary`` — ``passed``, ``watertight``, ``total_volumes``, ``total_surfaces``, ``total_triangles``, ``total_open_edges``, ``total_ray_leaks``, ``total_faceted_overlaps``, ``text_report``, ``issues``
- ``meshx::api::FemQualitySummary`` — ``passed``, ``conformal_boundary``, ``elem_order``, ``total_blocks``, ``total_tets``, ``total_tet10``, ``inverted_tets``, ``poor_tets``, ``boundary_mismatches``, ``min_scaled_jacobian``, ``avg_scaled_jacobian``, ``max_aspect_ratio``, ``min_dihedral_deg``, ``max_dihedral_deg``, ``max_rel_volume_error``, ``blocks``, ``issues``
- ``meshx::api::FemMeshSpec`` / ``FemAutoRefineSpec`` — FEM element order (``1`` / ``2``, ``fast_order2``), curvature sizing, auto-refinement limits, and ``conformal`` / ``split_contact`` interface modes
- ``meshx::api::OpenmcVerifySummary`` — ``openmc_available``, ``passed``, ``openmc_version``, ``python_used``, ``particles_simulated``, ``lost_particles``, ``volumes``, ``issues``
- ``meshx::api::MeshBuffer`` — ``nodes``, ``triangles``, ``tri_volume_ids``, ``tri_surface_ids``, ``open_edges``, ``issue_markers``, ``tets``, ``tet_block_ids``, ``tet_scaled_jacobians``
- ``meshx::api::Recipe`` — declarative pipeline configuration with ``load_recipe_file``, ``save_recipe_file``, and ``run_recipe``

Inspection Helper (``include/meshx/api/inspect.hpp``)
-----------------------------------------------------

- ``meshx::api::inspect_file(std::string_view filepath)`` → ``Result<InspectSummary>``

C ABI (``include/meshx/api/c_api.h`` / ``libmeshx_c.so``)
---------------------------------------------------------

ABI-stable C interface consumed by Python ``ctypes`` and external FFI bindings:

.. code-block:: c

   meshx_project* meshx_project_new(const char* working_unit);
   void meshx_project_free(meshx_project* p);
   const char* meshx_last_error(const meshx_project* p);

   int meshx_import_cad(meshx_project* p, const char* filepath);
   int meshx_import_brep_ex(meshx_project* p, const char* data, size_t len, const char* source_unit);
   int meshx_heal(meshx_project* p, double tolerance, int unify_faces);
   int meshx_imprint(meshx_project* p, double fuzzy, const char* overlaps_policy);

   size_t meshx_assign_material_glob(meshx_project* p, const char* pattern, const char* material, int overwrite);
   void meshx_enable_graveyard(meshx_project* p, double margin_fraction, double margin_abs, double thickness);
   int meshx_facet_mesh_algo(meshx_project* p, double deflection, double angular_deg,
                             double min_size, double max_size, const char* mesher,
                             int volume_tets, int gmsh_algorithm_2d, int gmsh_algorithm_3d);

   int meshx_verify(meshx_project* p, size_t ray_samples, size_t overlap_samples,
                    int require_materials, meshx_verify_result* out);
   int meshx_export_dagmc_ex(meshx_project* p, const char* h5m_path, const char* vtk_path,
                             const char* report_json_path, const char* msh_path);
   int meshx_export_tet_h5m(meshx_project* p, const char* tet_h5m_path);

   /* FEM blocks, boundary conditions, volumetric meshing & Exodus II export */
   size_t meshx_set_volume_block(meshx_project* p, const uint32_t* ids, size_t count,
                                 uint32_t block_id, const char* block_name);
   uint32_t meshx_create_sideset_plane(meshx_project* p, double px, double py, double pz,
                                       double nx, double ny, double nz,
                                       uint32_t sideset_id, const char* name,
                                       const char* bc_type, double tol);
   int meshx_generate_fem_mesh(meshx_project* p, double max_size, double min_size,
                               int element_order, const char* mesher,
                               int curvature_sizing, double size_gradation);
   int meshx_auto_refine_fem(meshx_project* p, int max_iters, double min_jacobian,
                             double max_rel_vol_error, double max_size, int element_order);
   int meshx_verify_fem(meshx_project* p, double min_jacobian, meshx_fem_verify_result* out);
   int meshx_export_exodus(meshx_project* p, const char* exo_path, const char* msh_path,
                           const char* vtu_path, const char* report_json_path);
