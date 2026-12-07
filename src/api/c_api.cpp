// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/api/c_api.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "meshx/api/project.hpp"

struct meshx_project {
  meshx::api::Project proj;
  std::string last_error;

  explicit meshx_project(meshx::LengthUnit u) : proj(u) {}
};

namespace {

int record_status(meshx_project* p, const meshx::Status& st) {
  if (st.is_ok()) {
    p->last_error.clear();
    return 0;
  }
  p->last_error = st.error().message;
  return 1;
}

void copy_str(const std::string& src, char* dst, size_t cap) {
  if (!dst || cap == 0) return;
  const size_t n = std::min(cap - 1, src.size());
  std::memcpy(dst, src.data(), n);
  dst[n] = '\0';
}

void fill_verify(const meshx::api::VerifySummary& s, meshx_verify_result* out) {
  if (!out) return;
  out->passed = s.passed ? 1 : 0;
  out->watertight = s.watertight ? 1 : 0;
  out->total_volumes = s.total_volumes;
  out->total_surfaces = s.total_surfaces;
  out->total_triangles = s.total_triangles;
  out->total_open_edges = s.total_open_edges;
  out->total_ray_leaks = s.total_ray_leaks;
  out->total_faceted_overlaps = s.total_faceted_overlaps;
}

}  // namespace

extern "C" {

meshx_project* meshx_project_new(const char* working_unit) {
  const auto u = working_unit
                     ? meshx::parse_unit(working_unit).value_or(
                           meshx::LengthUnit::Centimeter)
                     : meshx::LengthUnit::Centimeter;
  return new meshx_project(u);
}

void meshx_project_free(meshx_project* p) { delete p; }

const char* meshx_last_error(const meshx_project* p) {
  return p ? p->last_error.c_str() : "";
}

int meshx_import_cad(meshx_project* p, const char* filepath) {
  if (!p || !filepath) return 1;
  return record_status(p, p->proj.import_cad(filepath));
}

int meshx_import_brep(meshx_project* p, const char* data, size_t len) {
  if (!p || !data) return 1;
  return record_status(p, p->proj.import_brep_bytes(std::string_view(data, len)));
}

int meshx_import_brep_ex(meshx_project* p, const char* data, size_t len, const char* source_unit) {
  if (!p || !data) return 1;
  return record_status(
      p, p->proj.import_brep_bytes(std::string_view(data, len),
                                   source_unit ? source_unit : ""));
}

int meshx_rename_volume(meshx_project* p, uint32_t volume_id, const char* new_name) {
  if (!p || !new_name) return 1;
  return p->proj.rename_volume(volume_id, new_name) ? 0 : 1;
}

int meshx_set_volume_color(meshx_project* p, uint32_t volume_id, float r, float g, float b) {
  if (!p) return 1;
  return p->proj.set_volume_color(volume_id, meshx::Rgb{r, g, b}) ? 0 : 1;
}

size_t meshx_delete_volumes(meshx_project* p, const uint32_t* ids, size_t count) {
  if (!p || !ids || count == 0) return 0;
  std::vector<uint32_t> vec(ids, ids + count);
  return p->proj.delete_volumes(vec);
}

int meshx_heal(meshx_project* p, double tolerance, int unify_faces) {
  if (!p) return 1;
  return record_status(p, p->proj.heal(tolerance, unify_faces != 0));
}

int meshx_imprint(meshx_project* p, double fuzzy, const char* overlaps_policy) {
  if (!p) return 1;
  return record_status(
      p, p->proj.imprint(fuzzy, overlaps_policy ? overlaps_policy : "error"));
}

size_t meshx_assign_from_cad_names(meshx_project* p) {
  return p ? p->proj.assign_from_cad_names() : 0;
}

size_t meshx_assign_material_glob(meshx_project* p,
                                const char* pattern,
                                const char* material,
                                int overwrite) {
  if (!p || !pattern || !material) return 0;
  return p->proj.assign_material_by_glob(pattern, material, overwrite != 0);
}

size_t meshx_assign_material_ids(meshx_project* p,
                               const uint32_t* ids,
                               size_t count,
                               const char* material,
                               int overwrite) {
  if (!p || !ids || !material) return 0;
  std::vector<uint32_t> vec(ids, ids + count);
  return p->proj.assign_material(vec, material, overwrite != 0);
}

size_t meshx_assign_bc_plane(meshx_project* p,
                           double px, double py, double pz,
                           double nx, double ny, double nz,
                           const char* kind,
                           double tol) {
  if (!p || !kind) return 0;
  return p->proj.assign_bc_by_plane({px, py, pz}, {nx, ny, nz}, kind, tol);
}

void meshx_enable_graveyard(meshx_project* p,
                          double margin_fraction,
                          double margin_abs,
                          double thickness) {
  if (p) p->proj.enable_graveyard(margin_fraction, margin_abs, thickness);
}

int meshx_facet(meshx_project* p, double deflection, double angular_deg) {
  if (!p) return 1;
  return record_status(p, p->proj.facet(deflection, angular_deg));
}

int meshx_facet_with_mesher(meshx_project* p,
                          double deflection,
                          double angular_deg,
                          double min_size,
                          double max_size,
                          const char* mesher) {
  return meshx_facet_mesh(p, deflection, angular_deg, min_size, max_size, mesher, 0);
}

int meshx_facet_mesh(meshx_project* p,
                   double deflection,
                   double angular_deg,
                   double min_size,
                   double max_size,
                   const char* mesher,
                   int volume_tets) {
  return meshx_facet_mesh_algo(p, deflection, angular_deg, min_size, max_size,
                             mesher, volume_tets, 5, 10);
}

int meshx_facet_mesh_algo(meshx_project* p,
                        double deflection,
                        double angular_deg,
                        double min_size,
                        double max_size,
                        const char* mesher,
                        int volume_tets,
                        int gmsh_algorithm_2d,
                        int gmsh_algorithm_3d) {
  return meshx_facet_mesh_algo_threads(p, deflection, angular_deg, min_size,
                                       max_size, mesher, volume_tets,
                                       gmsh_algorithm_2d, gmsh_algorithm_3d, 4);
}

int meshx_facet_mesh_algo_threads(meshx_project* p,
                        double deflection,
                        double angular_deg,
                        double min_size,
                        double max_size,
                        const char* mesher,
                        int volume_tets,
                        int gmsh_algorithm_2d,
                        int gmsh_algorithm_3d,
                        int gmsh_threads) {
  if (!p) return 1;
  return record_status(
      p, p->proj.facet(deflection, angular_deg, {}, {}, min_size, max_size,
                       mesher ? mesher : "occt", volume_tets != 0,
                       gmsh_algorithm_2d, gmsh_algorithm_3d, gmsh_threads));
}

int meshx_is_gmsh_available(void) {
  return meshx::api::is_gmsh_backend_available() ? 1 : 0;
}

size_t meshx_tet_count(const meshx_project* p) {
  return p ? p->proj.tetrahedra_count() : 0;
}

int meshx_verify(meshx_project* p,
               size_t ray_samples,
               size_t overlap_samples,
               int require_materials,
               meshx_verify_result* out) {
  if (!p) return 1;
  auto res = p->proj.verify(ray_samples, overlap_samples, require_materials != 0);
  if (res.is_err()) {
    p->last_error = res.error().message;
    return 1;
  }
  p->last_error.clear();
  fill_verify(res.value(), out);
  return 0;
}

int meshx_export_dagmc(meshx_project* p,
                     const char* h5m_path,
                     const char* vtk_path,
                     const char* report_json_path) {
  return meshx_export_dagmc_ex(p, h5m_path, vtk_path, report_json_path, nullptr);
}

int meshx_export_dagmc_ex(meshx_project* p,
                        const char* h5m_path,
                        const char* vtk_path,
                        const char* report_json_path,
                        const char* msh_path) {
  if (!p) return 1;
  return record_status(
      p, p->proj.export_dagmc(h5m_path ? h5m_path : "",
                              vtk_path ? vtk_path : "",
                              report_json_path ? report_json_path : "",
                              msh_path ? msh_path : ""));
}

int meshx_export_tet_h5m(meshx_project* p, const char* tet_h5m_path) {
  if (!p) return 1;
  return record_status(p, p->proj.export_dagmc("", "", "", "", tet_h5m_path ? tet_h5m_path : ""));
}

size_t meshx_set_volume_block(meshx_project* p,
                              const uint32_t* ids,
                              size_t count,
                              uint32_t block_id,
                              const char* block_name) {
  if (!p || !ids) return 0;
  std::vector<uint32_t> vec(ids, ids + count);
  return p->proj.set_volume_block(vec, block_id, block_name ? block_name : "");
}

uint32_t meshx_create_sideset(meshx_project* p,
                              const uint32_t* surface_ids,
                              size_t count,
                              uint32_t sideset_id,
                              const char* name,
                              const char* bc_type) {
  if (!p || !surface_ids) return 0;
  std::vector<uint32_t> vec(surface_ids, surface_ids + count);
  return p->proj.create_sideset(vec, sideset_id, name ? name : "", bc_type ? bc_type : "");
}

uint32_t meshx_create_sideset_plane(meshx_project* p,
                                    double px, double py, double pz,
                                    double nx, double ny, double nz,
                                    uint32_t sideset_id,
                                    const char* name,
                                    const char* bc_type,
                                    double tol) {
  if (!p) return 0;
  return p->proj.create_sideset_by_plane({px, py, pz}, {nx, ny, nz}, sideset_id,
                                         name ? name : "", bc_type ? bc_type : "", tol);
}

uint32_t meshx_create_nodeset(meshx_project* p,
                              const uint32_t* node_indices,
                              size_t count,
                              uint32_t nodeset_id,
                              const char* name) {
  if (!p || !node_indices) return 0;
  std::vector<uint32_t> vec(node_indices, node_indices + count);
  return p->proj.create_nodeset(vec, nodeset_id, name ? name : "");
}

uint32_t meshx_create_nodeset_surfaces(meshx_project* p,
                                       const uint32_t* surface_ids,
                                       size_t count,
                                       uint32_t nodeset_id,
                                       const char* name) {
  if (!p || !surface_ids) return 0;
  std::vector<uint32_t> vec(surface_ids, surface_ids + count);
  return p->proj.create_nodeset_by_surfaces(vec, nodeset_id, name ? name : "");
}

void meshx_set_volume_mesh_size(meshx_project* p, uint32_t volume_id, double min_size, double max_size) {
  if (p) p->proj.set_volume_mesh_size(volume_id, min_size, max_size);
}

void meshx_set_surface_mesh_size(meshx_project* p, uint32_t surface_id, double min_size, double max_size) {
  if (p) p->proj.set_surface_mesh_size(surface_id, min_size, max_size);
}

void meshx_set_curve_mesh_size(meshx_project* p, uint32_t curve_id, double min_size, double max_size) {
  if (p) p->proj.set_curve_mesh_size(curve_id, min_size, max_size);
}

int meshx_generate_fem_mesh(meshx_project* p,
                            double max_size,
                            double min_size,
                            int element_order,
                            const char* mesher,
                            int curvature_sizing,
                            double size_gradation) {
  return meshx_generate_fem_mesh_threads(p, max_size, min_size, element_order,
                                           mesher, curvature_sizing,
                                           size_gradation, 2);
}

int meshx_generate_fem_mesh_threads(meshx_project* p,
                            double max_size,
                            double min_size,
                            int element_order,
                            const char* mesher,
                            int curvature_sizing,
                            double size_gradation,
                            int gmsh_threads) {
  if (!p) return 1;
  meshx::api::FemMeshSpec spec;
  spec.max_mesh_size = max_size;
  spec.min_mesh_size = min_size;
  spec.element_order = (element_order == 2) ? 2 : 1;
  spec.mesher = mesher ? mesher : "gmsh";
  spec.curvature_sizing = (curvature_sizing != 0);
  spec.size_gradation = size_gradation;
  spec.gmsh_threads = gmsh_threads;
  return record_status(p, p->proj.generate_fem_mesh(spec));
}

int meshx_auto_refine_fem(meshx_project* p,
                          int max_iters,
                          double min_jacobian,
                          double max_rel_vol_error,
                          double max_size,
                          int element_order) {
  if (!p) return 1;
  meshx::api::FemAutoRefineSpec spec;
  spec.mesh.max_mesh_size = max_size;
  spec.mesh.element_order = (element_order == 2) ? 2 : 1;
  spec.max_iters = max_iters;
  spec.min_scaled_jacobian = min_jacobian;
  spec.max_rel_volume_error = max_rel_vol_error;
  return record_status(p, p->proj.auto_refine_fem(spec));
}

int meshx_verify_fem(meshx_project* p,
                     double min_jacobian,
                     meshx_fem_verify_result* out) {
  if (!p) return 1;
  auto res = p->proj.verify_fem(min_jacobian);
  if (res.is_err()) {
    p->last_error = res.error().message;
    return 1;
  }
  p->last_error.clear();
  if (out) {
    const auto& r = res.value();
    out->passed = r.passed ? 1 : 0;
    out->conformal_boundary = r.conformal_boundary ? 1 : 0;
    out->elem_order = r.elem_order;
    out->total_blocks = r.total_blocks;
    out->total_tets = r.total_tets;
    out->total_tet10 = r.total_tet10;
    out->inverted_tets = r.inverted_tets;
    out->poor_tets = r.poor_tets;
    out->boundary_mismatches = r.boundary_mismatches;
    out->min_scaled_jacobian = r.min_scaled_jacobian;
    out->avg_scaled_jacobian = r.avg_scaled_jacobian;
    out->max_aspect_ratio = r.max_aspect_ratio;
    out->min_dihedral_deg = r.min_dihedral_deg;
    out->max_dihedral_deg = r.max_dihedral_deg;
    out->max_rel_volume_error = r.max_rel_volume_error;
  }
  return 0;
}

int meshx_export_exodus(meshx_project* p,
                        const char* exo_path,
                        const char* msh_path,
                        const char* vtu_path,
                        const char* report_json_path) {
  if (!p) return 1;
  return record_status(
      p, p->proj.export_fem(exo_path ? exo_path : "",
                            msh_path ? msh_path : "",
                            vtu_path ? vtu_path : "",
                            report_json_path ? report_json_path : ""));
}

size_t meshx_volume_count(const meshx_project* p) {
  return p ? p->proj.volumes().size() : 0;
}

int meshx_volume_info(const meshx_project* p,
                    size_t index,
                    uint32_t* out_id,
                    char* name_buf, size_t name_cap,
                    char* mat_buf, size_t mat_cap,
                    double* out_volume) {
  if (!p) return 1;
  const auto vols = p->proj.volumes();
  if (index >= vols.size()) return 1;
  const auto& v = vols[index];
  if (out_id) *out_id = v.id;
  copy_str(v.name, name_buf, name_cap);
  copy_str(v.material, mat_buf, mat_cap);
  if (out_volume) *out_volume = v.volume;
  return 0;
}

void meshx_mesh_counts(const meshx_project* p,
                     size_t* out_nodes,
                     size_t* out_tris) {
  if (!p) return;
  const auto buf = p->proj.mesh_buffer();
  if (out_nodes) *out_nodes = buf.nodes.size();
  if (out_tris) *out_tris = buf.triangles.size();
}

int meshx_mesh_copy(const meshx_project* p,
                  double* nodes_xyz,
                  uint32_t* tri_indices) {
  if (!p || !nodes_xyz || !tri_indices) return 1;
  const auto buf = p->proj.mesh_buffer();
  for (size_t i = 0; i < buf.nodes.size(); ++i) {
    nodes_xyz[i * 3 + 0] = buf.nodes[i].x;
    nodes_xyz[i * 3 + 1] = buf.nodes[i].y;
    nodes_xyz[i * 3 + 2] = buf.nodes[i].z;
  }
  for (size_t i = 0; i < buf.triangles.size(); ++i) {
    tri_indices[i * 3 + 0] = buf.triangles[i][0];
    tri_indices[i * 3 + 1] = buf.triangles[i][1];
    tri_indices[i * 3 + 2] = buf.triangles[i][2];
  }
  return 0;
}

int meshx_verify_h5m(const char* h5m_path,
                   size_t ray_samples,
                   const char* report_json_path,
                   meshx_verify_result* out) {
  if (!h5m_path) return 1;
  auto res = meshx::api::verify_h5m_file(
      h5m_path, ray_samples, report_json_path ? report_json_path : "");
  if (res.is_err()) return 1;
  fill_verify(res.value(), out);
  return 0;
}

int meshx_retag_h5m(const char* in_path,
                  const char* out_path,
                  const char* old_mat,
                  const char* new_mat) {
  if (!in_path || !out_path || !old_mat || !new_mat) return 1;
  std::map<std::string, std::string> renames = {{old_mat, new_mat}};
  return meshx::api::retag_h5m_file(in_path, out_path, renames, {}).is_ok()
             ? 0
             : 1;
}

int meshx_run_recipe_file(const char* recipe_path, meshx_verify_result* out) {
  if (!recipe_path) return 1;
  auto r = meshx::api::load_recipe_file(recipe_path);
  if (r.is_err()) return 1;
  auto v = meshx::api::run_recipe(r.value());
  if (v.is_err()) return 1;
  fill_verify(v.value(), out);
  return 0;
}

}  // extern "C"
