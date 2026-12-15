// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "meshx/core/math.hpp"
#include "meshx/core/progress.hpp"
#include "meshx/core/result.hpp"
#include "meshx/core/units.hpp"

namespace meshx::api {

struct VolumeSummary {
  std::uint32_t id = 0;
  std::string name;
  std::string material;
  Rgb color;
  double volume = 0.0;
  BBox bbox;
};

struct SurfaceSummary {
  std::uint32_t id = 0;
  std::uint32_t fwd_vol = 0;
  std::uint32_t rev_vol = 0;
  double area = 0.0;
  std::string bc;
};

struct CurveSummary {
  std::uint32_t id = 0;
  double length = 0.0;
  BBox bbox;
};

struct EdgeSegment {
  std::uint32_t curve_id = 0;
  Vec3 a;
  Vec3 b;
};

struct IssueSummary {
  std::string severity;
  std::string code;
  std::uint32_t entity_id = 0;
  Vec3 location;
  std::string message;
};

struct VerifySummary {
  bool passed = false;
  bool watertight = false;
  std::size_t total_volumes = 0;
  std::size_t total_surfaces = 0;
  std::size_t total_triangles = 0;
  std::size_t total_open_edges = 0;
  std::size_t total_ray_leaks = 0;
  std::size_t total_faceted_overlaps = 0;
  std::string text_report;
  std::vector<IssueSummary> issues;
};

struct OpenmcVolumeSummary {
  std::string material;
  double volume_cm3 = 0.0;
  double uncertainty_cm3 = 0.0;
};

struct OpenmcVerifySummary {
  bool openmc_available = false;
  bool passed = false;
  std::string openmc_version;
  std::string python_used;
  std::size_t particles_simulated = 0;
  std::size_t lost_particles = 0;
  std::vector<OpenmcVolumeSummary> volumes;
  std::vector<IssueSummary> issues;
  std::string text_report;
};

struct MeshSizeOverride {
  double min_size = 0.0;
  double max_size = 0.0;
};

struct RefinementRegionInfo {
  std::uint32_t id = 0;
  std::string name;
  int shape = 0;  // 0=Sphere, 1=Box, 2=Cylinder, 3=Painted (Brush/Lasso)
  Vec3 center{};
  Vec3 size{1.0, 1.0, 1.0};
  Vec3 axis{0.0, 0.0, 1.0};
  double radius = 1.0;
  double thickness = 0.0;
  double min_mesh_size = 0.0;
  double max_mesh_size = 0.0;
  std::size_t max_elements = 0;
  bool scoped_only = false;
  std::vector<std::uint32_t> scope_volumes;
  std::vector<std::uint32_t> scope_surfaces;
  std::vector<Vec3> points;
};

struct DiagnosticMarker {
  Vec3 position;
  std::uint8_t kind = 0;  // 0=open_edge, 1=ray_leak, 2=overlap, 3=poor_tet
  std::uint32_t entity_id = 0;
};

// Plain triangle + optional tet mesh buffer for Python NumPy interop and the Qt6 3D viewport.
struct MeshBuffer {
  std::vector<Vec3> nodes;
  std::vector<std::array<std::uint32_t, 3>> triangles;
  std::vector<std::uint32_t> tri_volume_ids;
  std::vector<std::uint32_t> tri_surface_ids;
  std::vector<std::pair<Vec3, Vec3>> open_edges;
  std::set<std::uint32_t> issue_volume_ids;
  std::set<std::uint32_t> overlap_volume_ids;
  std::vector<DiagnosticMarker> issue_markers;
  std::vector<std::array<std::uint32_t, 4>> tets;
  std::vector<std::uint32_t> tet_block_ids;
  std::vector<double> tet_scaled_jacobians;
  std::vector<double> surf_min_jacobians;
  std::vector<EdgeSegment> cad_edges;
};

struct FemSidesetRule {
  std::uint32_t id = 0;
  std::string name;
  std::string bc_type;
  std::vector<std::uint32_t> surface_ids;
};

struct FemNodesetRule {
  std::uint32_t id = 0;
  std::string name;
  std::vector<std::uint32_t> node_indices;
  std::vector<std::uint32_t> surface_ids;  // If derived from surfaces (re-applied on remesh)
};

struct FemBlockInfo {
  std::uint32_t vol_id = 0;
  std::uint32_t block_id = 0;
  std::string name;
  std::string material;
  std::size_t tet_count = 0;
  std::size_t tet10_count = 0;
  double min_scaled_jacobian = 1.0;
  double avg_scaled_jacobian = 1.0;
  double max_aspect_ratio = 1.0;
  std::size_t inverted_count = 0;
  std::size_t poor_count = 0;
};

struct FemMeshSpec {
  std::string mesher = "gmsh";  // "gmsh" or "occt"
  int element_order = 1;        // 1 = TET4, 2 = TET10
  bool fast_order2 = false;     // Straight-edged TET10 promotion (~15x faster on NURBS shells)
  double min_mesh_size = 0.0;
  double max_mesh_size = 0.0;
  double deflection = 0.0;
  double angular_deg = 15.0;
  int gmsh_algorithm_2d = 6;
  int gmsh_algorithm_3d = 1;
  int gmsh_threads = 4;
  bool curvature_sizing = true;
  double size_gradation = 1.0;
  bool optimize_mesh = true;
  std::string interface_mode = "conformal";  // "conformal" or "split_contact"
};

struct FemAutoRefineSpec {
  FemMeshSpec mesh;
  int max_iters = 4;
  double min_scaled_jacobian = 0.15;
  double max_rel_volume_error = 0.01;
  double refine_factor = 0.5;
  double min_size_floor = 0.0;
  std::size_t max_total_elements = 2000000;
};

struct FemQualitySummary {
  bool passed = false;
  bool conformal_boundary = false;
  int elem_order = 1;
  std::size_t total_blocks = 0;
  std::size_t total_tets = 0;
  std::size_t total_tet10 = 0;
  std::size_t inverted_tets = 0;
  std::size_t poor_tets = 0;
  std::size_t boundary_mismatches = 0;
  double min_scaled_jacobian = 1.0;
  double avg_scaled_jacobian = 1.0;
  double max_aspect_ratio = 1.0;
  double min_dihedral_deg = 70.528779;
  double max_dihedral_deg = 70.528779;
  double max_rel_volume_error = 0.0;
  std::string text_report;
  std::vector<FemBlockInfo> blocks;
  std::vector<IssueSummary> issues;
};

// Single facade used by CLI, Python, and GUI (ADR-7).
// No OCCT or HDF5 types ever cross this header.
class Project {
 public:
  explicit Project(LengthUnit working_unit = LengthUnit::Centimeter);
  ~Project();
  Project(Project&&) noexcept;
  Project& operator=(Project&&) noexcept;

  // Pipeline steps
  Status import_cad(std::string_view filepath, std::string_view source_unit = "");
  Status import_brep_bytes(std::string_view brep_data, std::string_view source_unit = "");
  LengthUnit source_unit() const;
  double unit_scale() const;
  Status import_python_script(std::string_view script_path,
                              std::string_view python_executable = "",
                              std::string_view target_name = "",
                              std::string_view source_unit = "",
                              ProgressSink progress = {},
                              CancelToken cancel = {},
                              std::string* out_log = nullptr);
  Status heal(double tolerance = 1e-6, bool unify_faces = false);
  Status imprint(double fuzzy = 0.0,
                 std::string_view overlaps_policy = "error",
                 ProgressSink progress = {},
                 CancelToken cancel = {});

  // Materials, BCs, and Graveyard
  std::size_t assign_from_cad_names();
  std::size_t assign_material_by_glob(std::string_view pattern,
                                      std::string_view material,
                                      bool overwrite = true);
  std::size_t assign_material_by_color(Rgb color,
                                       std::string_view material,
                                       float tol = 0.05f,
                                       bool overwrite = true);
  std::size_t assign_material(const std::vector<std::uint32_t>& volume_ids,
                              std::string_view material,
                              bool overwrite = true);
  bool rename_volume(std::uint32_t volume_id, std::string_view new_name);
  bool set_volume_color(std::uint32_t volume_id, Rgb color);
  std::size_t delete_volumes(const std::vector<std::uint32_t>& volume_ids);

  // Lightweight immutable state checkpoint for GUI undo/redo of destructive edits
  std::shared_ptr<const void> capture_checkpoint() const;
  bool restore_checkpoint(const std::shared_ptr<const void>& checkpoint);
  std::size_t set_surface_bc(const std::vector<std::uint32_t>& surface_ids,
                             std::string_view kind);
  std::vector<std::uint32_t> unassigned_volumes() const;
  std::size_t assign_bc_by_plane(Vec3 point,
                                 Vec3 normal,
                                 std::string_view kind,
                                 double tol = 1e-4);
  void enable_graveyard(double margin_fraction = 0.20,
                        double margin_abs = 0.0,
                        double thickness = 5.0);
  void disable_graveyard();

  // Local per-volume / per-surface / per-curve mesh size overrides (0 = inherit global)
  void set_volume_mesh_size(std::uint32_t volume_id, double min_size, double max_size);
  void set_surface_mesh_size(std::uint32_t surface_id, double min_size, double max_size);
  void set_curve_mesh_size(std::uint32_t curve_id, double min_size, double max_size);
  void clear_mesh_size_overrides();
  std::map<std::uint32_t, MeshSizeOverride> volume_mesh_sizes() const;
  std::map<std::uint32_t, MeshSizeOverride> surface_mesh_sizes() const;
  std::map<std::uint32_t, MeshSizeOverride> curve_mesh_sizes() const;
  void set_volume_max_elements(std::uint32_t volume_id, std::size_t max_elements);
  void set_surface_max_elements(std::uint32_t surface_id, std::size_t max_elements);
  std::map<std::uint32_t, std::size_t> volume_max_elements() const;
  std::map<std::uint32_t, std::size_t> surface_max_elements() const;
  std::map<std::uint32_t, std::size_t> volume_tet_counts() const;
  std::map<std::uint32_t, std::size_t> surface_tri_counts() const;
  std::vector<std::uint32_t> pending_local_refine_volumes() const;
  std::vector<std::uint32_t> pending_local_refine_surfaces() const;
  std::uint32_t add_refinement_region(const RefinementRegionInfo& region);
  bool update_refinement_region(std::uint32_t region_id, const RefinementRegionInfo& region);
  bool remove_refinement_region(std::uint32_t region_id);
  void clear_refinement_regions();
  std::vector<RefinementRegionInfo> refinement_regions() const;
  std::vector<std::uint32_t> pending_local_refine_regions() const;
  std::map<std::uint32_t, std::size_t> region_element_counts() const;
  std::size_t count_region_elements(const RefinementRegionInfo& region) const;

  // FEM workbench setup, volumetric meshing, auto-refinement, quality audit, and Exodus II export
  std::size_t set_volume_block(const std::vector<std::uint32_t>& volume_ids,
                               std::uint32_t block_id,
                               std::string_view block_name = "");
  std::uint32_t create_sideset(const std::vector<std::uint32_t>& surface_ids,
                               std::uint32_t sideset_id = 0,
                               std::string_view name = "",
                               std::string_view bc_type = "");
  std::uint32_t create_sideset_by_plane(Vec3 point,
                                        Vec3 normal,
                                        std::uint32_t sideset_id = 0,
                                        std::string_view name = "",
                                        std::string_view bc_type = "",
                                        double tol = 1e-4);
  std::uint32_t create_nodeset(const std::vector<std::uint32_t>& node_indices,
                               std::uint32_t nodeset_id = 0,
                               std::string_view name = "");
  std::uint32_t create_nodeset_by_surfaces(const std::vector<std::uint32_t>& surface_ids,
                                           std::uint32_t nodeset_id = 0,
                                           std::string_view name = "");
  std::uint32_t create_nodeset_by_plane(Vec3 point,
                                        Vec3 normal,
                                        std::uint32_t nodeset_id = 0,
                                        std::string_view name = "",
                                        double tol = 1e-4);
  std::vector<FemSidesetRule> sidesets() const;
  std::vector<FemNodesetRule> nodesets() const;
  void clear_fem_sets();
  Status generate_fem_mesh(const FemMeshSpec& spec = {},
                           ProgressSink progress = {},
                           CancelToken cancel = {});
  Status auto_refine_fem(const FemAutoRefineSpec& spec = {},
                         ProgressSink progress = {},
                         CancelToken cancel = {});
  Status local_auto_refine_fem(const FemAutoRefineSpec& spec = {},
                               const std::vector<std::uint32_t>& target_volumes = {},
                               const std::vector<std::uint32_t>& target_surfaces = {},
                               ProgressSink progress = {},
                               CancelToken cancel = {},
                               const std::vector<std::uint32_t>& target_regions = {});
  Result<FemQualitySummary> verify_fem(double min_jacobian = 0.10,
                                       double max_aspect_ratio = 20.0,
                                       double max_rel_vol_error = 0.02);
  Status export_fem(std::string_view exo_path,
                    std::string_view msh_path = "",
                    std::string_view vtu_path = "",
                    std::string_view report_json_path = "");

  // Faceting, verification, export, and persistence
  Status facet(double deflection = 0.0,
               double angular_deg = 15.0,
               ProgressSink progress = {},
               CancelToken cancel = {},
               double min_mesh_size = 0.0,
               double max_mesh_size = 0.0,
               std::string_view mesher = "occt",
               bool volume_tets = false,
               int gmsh_algorithm_2d = 5,
               int gmsh_algorithm_3d = 10,
               int gmsh_threads = 4);
  Result<VerifySummary> verify(std::size_t ray_samples = 1000,
                               std::size_t overlap_samples = 500,
                               bool require_materials = true);
  Result<OpenmcVerifySummary> verify_openmc(std::size_t particles = 10000,
                                            std::size_t volume_samples = 50000,
                                            std::string_view python_hint = "",
                                            ProgressSink progress = {},
                                            CancelToken cancel = {});
  Status export_dagmc(std::string_view h5m_path,
                      std::string_view vtk_path = "",
                      std::string_view report_json_path = "",
                      std::string_view msh_path = "",
                      std::string_view tet_h5m_path = "");

  Status save(std::string_view project_dir) const;
  Status load(std::string_view project_dir);

  // Queries (plain data only)
  std::vector<VolumeSummary> volumes() const;
  std::vector<SurfaceSummary> surfaces() const;
  std::vector<CurveSummary> curves() const;
  BBox bbox() const;
  MeshBuffer mesh_buffer() const;
  bool has_geometry() const;
  bool has_facets() const;
  std::size_t tetrahedra_count() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// Declarative pipeline recipe (Step 9.2, ADR-8)
struct Recipe {
  std::string workbench = "dagmc";  // "dagmc" or "fem"
  std::string units = "cm";
  std::string input_file;
  bool do_heal = true;
  double heal_tol = 1e-6;
  bool do_imprint = true;
  double imprint_fuzzy = 0.0;
  std::string overlaps = "error";
  std::vector<std::pair<std::string, std::string>> material_globs;
  bool add_graveyard = false;
  double graveyard_margin = 0.20;
  double graveyard_thickness = 5.0;
  double deflection = 0.0;
  double angular_deg = 15.0;
  double min_mesh_size = 0.0;
  double max_mesh_size = 0.0;
  std::string mesher = "occt";
  int element_order = 1;
  bool auto_refine = false;
  int refine_iters = 4;
  double min_jacobian = 0.10;
  int gmsh_algorithm_2d = 5;
  int gmsh_algorithm_3d = 10;
  int gmsh_threads = 4;
  bool volume_tets = false;
  std::size_t ray_samples = 1000;
  std::string output_h5m;
  std::string output_exo;
  std::string output_vtk;
  std::string output_vtu;
  std::string output_msh;
  std::string output_tet_h5m;
  std::string output_report_json;
};

bool is_gmsh_backend_available();
bool is_openmc_validator_available(std::string_view python_hint = "");

Result<Recipe> load_recipe_file(std::string_view filepath);
Status save_recipe_file(const Recipe& recipe, std::string_view filepath);
Result<VerifySummary> run_recipe(const Recipe& recipe,
                                 ProgressSink progress = {},
                                 CancelToken cancel = {});

// Standalone H5M verify and retag helpers for CLI/Python
Result<VerifySummary> verify_h5m_file(std::string_view h5m_path,
                                      std::size_t ray_samples = 1000,
                                      std::string_view report_json_path = "");
Result<OpenmcVerifySummary> verify_h5m_openmc(std::string_view h5m_path,
                                              std::size_t particles = 10000,
                                              std::size_t volume_samples = 50000,
                                              std::string_view python_hint = "");
Status retag_h5m_file(std::string_view in_path,
                      std::string_view out_path,
                      const std::map<std::string, std::string>& rename_materials,
                      const std::map<std::uint32_t, std::string>& volume_materials);

}  // namespace meshx::api
