// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/api/c_api.h"

#include <sstream>
#include <string>
#include <vector>

#include "meshx/api/c_api_internal.hpp"
#include "meshx/api/inspect.hpp"
#include "meshx/api/python_cad.hpp"
#include "meshx/core/json.hpp"

namespace {

using meshx::c_api_detail::record_status;

void write_issues(std::ostringstream& out,
                  const std::vector<meshx::api::IssueSummary>& issues) {
  out << '[';
  for (std::size_t i = 0; i < issues.size(); ++i) {
    const auto& iss = issues[i];
    if (i > 0) out << ", ";
    out << "{\"severity\": ";
    meshx::core::write_json_str(out, iss.severity);
    out << ", \"code\": ";
    meshx::core::write_json_str(out, iss.code);
    out << ", \"entity_id\": " << iss.entity_id << ", \"location\": ";
    meshx::core::write_json_vec3(out, iss.location);
    out << ", \"message\": ";
    meshx::core::write_json_str(out, iss.message);
    out << '}';
  }
  out << ']';
}

void write_id_list(std::ostringstream& out,
                   const std::vector<std::uint32_t>& ids) {
  out << '[';
  for (std::size_t i = 0; i < ids.size(); ++i) {
    if (i > 0) out << ", ";
    out << ids[i];
  }
  out << ']';
}

void write_mesh_sizes(std::ostringstream& out,
                      const std::map<std::uint32_t, meshx::api::MeshSizeOverride>& sizes) {
  out << '{';
  bool first = true;
  for (const auto& [id, ov] : sizes) {
    if (!first) out << ", ";
    first = false;
    out << '"' << id << "\": {\"min_size\": ";
    meshx::core::write_json_num(out, ov.min_size);
    out << ", \"max_size\": ";
    meshx::core::write_json_num(out, ov.max_size);
    out << '}';
  }
  out << '}';
}

}  // namespace

extern "C" {

const char* meshx_json_buffer(const meshx_project* p) {
  return p ? p->json_buf.c_str() : "";
}

int meshx_import_cad_ex(meshx_project* p,
                        const char* filepath,
                        const char* source_unit) {
  if (!p || !filepath) return 1;
  return record_status(
      p, p->proj.import_cad(filepath, source_unit ? source_unit : ""));
}

int meshx_import_python_script(meshx_project* p,
                               const char* script_path,
                               const char* python_executable,
                               const char* target_name,
                               const char* source_unit) {
  if (!p || !script_path) return 1;
  std::string log;
  const meshx::Status st = p->proj.import_python_script(
      script_path,
      python_executable ? python_executable : "",
      target_name ? target_name : "",
      source_unit ? source_unit : "",
      {}, {}, &log);
  std::ostringstream out;
  out << "{\"log\": ";
  meshx::core::write_json_str(out, log);
  out << ", \"volume_count\": " << p->proj.volumes().size() << '}';
  p->json_buf = out.str();
  return record_status(p, st);
}

size_t meshx_set_surface_bc(meshx_project* p,
                            const uint32_t* surface_ids,
                            size_t count,
                            const char* kind) {
  if (!p || !surface_ids || count == 0 || !kind) return 0;
  std::vector<uint32_t> vec(surface_ids, surface_ids + count);
  return p->proj.set_surface_bc(vec, kind);
}

void meshx_disable_graveyard(meshx_project* p) {
  if (p) p->proj.disable_graveyard();
}

void meshx_clear_mesh_sizes(meshx_project* p) {
  if (p) p->proj.clear_mesh_size_overrides();
}

int meshx_local_auto_refine_fem(meshx_project* p,
                                int max_iters,
                                double min_jacobian,
                                double max_rel_vol_error,
                                double max_size,
                                int order,
                                const uint32_t* target_vols,
                                size_t n_vols,
                                const uint32_t* target_surfs,
                                size_t n_surfs) {
  if (!p) return 1;
  meshx::api::FemAutoRefineSpec spec;
  spec.max_iters = max_iters;
  spec.min_scaled_jacobian = min_jacobian;
  spec.max_rel_volume_error = max_rel_vol_error;
  spec.mesh.max_mesh_size = max_size;
  spec.mesh.element_order = order;
  std::vector<uint32_t> vols;
  if (target_vols && n_vols > 0) vols.assign(target_vols, target_vols + n_vols);
  std::vector<uint32_t> surfs;
  if (target_surfs && n_surfs > 0) surfs.assign(target_surfs, target_surfs + n_surfs);
  return record_status(
      p, p->proj.local_auto_refine_fem(spec, vols, surfs));
}

size_t meshx_capture_checkpoint(meshx_project* p) {
  if (!p) return 0;
  auto cp = p->proj.capture_checkpoint();
  if (!cp) return 0;
  p->checkpoints.push_back(std::move(cp));
  return p->checkpoints.size();
}

int meshx_restore_checkpoint(meshx_project* p, size_t checkpoint_id) {
  if (!p || checkpoint_id == 0 || checkpoint_id > p->checkpoints.size()) return 1;
  const bool ok = p->proj.restore_checkpoint(p->checkpoints[checkpoint_id - 1]);
  if (!ok) p->last_error = "Failed to restore checkpoint";
  return ok ? 0 : 1;
}

int meshx_save_project(meshx_project* p, const char* project_dir) {
  if (!p || !project_dir) return 1;
  return record_status(p, p->proj.save(project_dir));
}

int meshx_load_project(meshx_project* p, const char* project_dir) {
  if (!p || !project_dir) return 1;
  return record_status(p, p->proj.load(project_dir));
}

int meshx_inspect_file_json(meshx_project* p, const char* filepath) {
  if (!p || !filepath) return 1;
  auto res = meshx::api::inspect_file(filepath);
  if (res.is_err()) {
    p->last_error = res.error().message;
    return 1;
  }
  p->last_error.clear();
  p->json_buf = meshx::api::inspect_to_json(res.value());
  return 0;
}

int meshx_project_state_json(meshx_project* p) {
  if (!p) return 1;
  const auto vols = p->proj.volumes();
  const auto surfs = p->proj.surfaces();
  const auto sides = p->proj.sidesets();
  const auto nodes = p->proj.nodesets();
  const auto vol_sizes = p->proj.volume_mesh_sizes();
  const auto surf_sizes = p->proj.surface_mesh_sizes();

  std::ostringstream out;
  out << "{\n"
      << "  \"has_geometry\": " << (p->proj.has_geometry() ? "true" : "false")
      << ",\n  \"has_facets\": " << (p->proj.has_facets() ? "true" : "false")
      << ",\n  \"source_unit\": ";
  meshx::core::write_json_str(out, meshx::unit_name(p->proj.source_unit()));
  out << ",\n  \"unit_scale\": ";
  meshx::core::write_json_num(out, p->proj.unit_scale());
  out << ",\n  \"tet_count\": " << p->proj.tetrahedra_count()
      << ",\n  \"bbox\": ";
  meshx::core::write_json_bbox(out, p->proj.bbox());

  out << ",\n  \"volumes\": [";
  for (std::size_t i = 0; i < vols.size(); ++i) {
    const auto& v = vols[i];
    if (i > 0) out << ", ";
    out << "{\"id\": " << v.id << ", \"name\": ";
    meshx::core::write_json_str(out, v.name);
    out << ", \"material\": ";
    meshx::core::write_json_str(out, v.material);
    out << ", \"volume\": ";
    meshx::core::write_json_num(out, v.volume);
    out << ", \"bbox\": ";
    meshx::core::write_json_bbox(out, v.bbox);
    out << '}';
  }
  out << "],\n  \"surfaces\": [";
  for (std::size_t i = 0; i < surfs.size(); ++i) {
    const auto& s = surfs[i];
    if (i > 0) out << ", ";
    out << "{\"id\": " << s.id
        << ", \"fwd_vol\": " << s.fwd_vol
        << ", \"rev_vol\": " << s.rev_vol
        << ", \"area\": ";
    meshx::core::write_json_num(out, s.area);
    out << ", \"bc\": ";
    meshx::core::write_json_str(out, s.bc);
    out << '}';
  }
  out << "],\n  \"sidesets\": [";
  for (std::size_t i = 0; i < sides.size(); ++i) {
    const auto& ss = sides[i];
    if (i > 0) out << ", ";
    out << "{\"id\": " << ss.id << ", \"name\": ";
    meshx::core::write_json_str(out, ss.name);
    out << ", \"bc_type\": ";
    meshx::core::write_json_str(out, ss.bc_type);
    out << ", \"surface_ids\": ";
    write_id_list(out, ss.surface_ids);
    out << '}';
  }
  out << "],\n  \"nodesets\": [";
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    const auto& ns = nodes[i];
    if (i > 0) out << ", ";
    out << "{\"id\": " << ns.id << ", \"name\": ";
    meshx::core::write_json_str(out, ns.name);
    out << ", \"surface_ids\": ";
    write_id_list(out, ns.surface_ids);
    out << ", \"node_count\": " << ns.node_indices.size() << '}';
  }
  out << "],\n  \"volume_mesh_sizes\": ";
  write_mesh_sizes(out, vol_sizes);
  out << ",\n  \"surface_mesh_sizes\": ";
  write_mesh_sizes(out, surf_sizes);
  out << "\n}\n";
  p->last_error.clear();
  p->json_buf = out.str();
  return 0;
}

int meshx_verify_json(meshx_project* p,
                      size_t ray_samples,
                      size_t overlap_samples,
                      int require_materials) {
  if (!p) return 1;
  auto res = p->proj.verify(ray_samples, overlap_samples, require_materials != 0);
  if (res.is_err()) {
    p->last_error = res.error().message;
    return 1;
  }
  const auto& s = res.value();
  std::ostringstream out;
  out << "{\"passed\": " << (s.passed ? "true" : "false")
      << ", \"watertight\": " << (s.watertight ? "true" : "false")
      << ", \"total_volumes\": " << s.total_volumes
      << ", \"total_surfaces\": " << s.total_surfaces
      << ", \"total_triangles\": " << s.total_triangles
      << ", \"total_open_edges\": " << s.total_open_edges
      << ", \"total_ray_leaks\": " << s.total_ray_leaks
      << ", \"total_faceted_overlaps\": " << s.total_faceted_overlaps
      << ", \"text_report\": ";
  meshx::core::write_json_str(out, s.text_report);
  out << ", \"issues\": ";
  write_issues(out, s.issues);
  out << '}';
  p->last_error.clear();
  p->json_buf = out.str();
  return 0;
}

int meshx_verify_openmc_json(meshx_project* p,
                             size_t particles,
                             size_t volume_samples,
                             const char* python_hint) {
  if (!p) return 1;
  auto res = p->proj.verify_openmc(
      particles, volume_samples, python_hint ? python_hint : "");
  if (res.is_err()) {
    p->last_error = res.error().message;
    return 1;
  }
  const auto& s = res.value();
  std::ostringstream out;
  out << "{\"openmc_available\": " << (s.openmc_available ? "true" : "false")
      << ", \"passed\": " << (s.passed ? "true" : "false")
      << ", \"openmc_version\": ";
  meshx::core::write_json_str(out, s.openmc_version);
  out << ", \"python_used\": ";
  meshx::core::write_json_str(out, s.python_used);
  out << ", \"particles_simulated\": " << s.particles_simulated
      << ", \"lost_particles\": " << s.lost_particles
      << ", \"volumes\": [";
  for (std::size_t i = 0; i < s.volumes.size(); ++i) {
    const auto& v = s.volumes[i];
    if (i > 0) out << ", ";
    out << "{\"material\": ";
    meshx::core::write_json_str(out, v.material);
    out << ", \"volume_cm3\": ";
    meshx::core::write_json_num(out, v.volume_cm3);
    out << ", \"uncertainty_cm3\": ";
    meshx::core::write_json_num(out, v.uncertainty_cm3);
    out << '}';
  }
  out << "], \"issues\": ";
  write_issues(out, s.issues);
  out << ", \"text_report\": ";
  meshx::core::write_json_str(out, s.text_report);
  out << '}';
  p->last_error.clear();
  p->json_buf = out.str();
  return 0;
}

int meshx_verify_fem_json(meshx_project* p,
                          double min_jacobian,
                          double max_aspect_ratio,
                          double max_rel_vol_error) {
  if (!p) return 1;
  auto res = p->proj.verify_fem(min_jacobian, max_aspect_ratio, max_rel_vol_error);
  if (res.is_err()) {
    p->last_error = res.error().message;
    return 1;
  }
  const auto& s = res.value();
  std::ostringstream out;
  out << "{\"passed\": " << (s.passed ? "true" : "false")
      << ", \"conformal_boundary\": " << (s.conformal_boundary ? "true" : "false")
      << ", \"elem_order\": " << s.elem_order
      << ", \"total_blocks\": " << s.total_blocks
      << ", \"total_tets\": " << s.total_tets
      << ", \"total_tet10\": " << s.total_tet10
      << ", \"inverted_tets\": " << s.inverted_tets
      << ", \"poor_tets\": " << s.poor_tets
      << ", \"boundary_mismatches\": " << s.boundary_mismatches
      << ", \"min_scaled_jacobian\": ";
  meshx::core::write_json_num(out, s.min_scaled_jacobian);
  out << ", \"avg_scaled_jacobian\": ";
  meshx::core::write_json_num(out, s.avg_scaled_jacobian);
  out << ", \"max_aspect_ratio\": ";
  meshx::core::write_json_num(out, s.max_aspect_ratio);
  out << ", \"min_dihedral_deg\": ";
  meshx::core::write_json_num(out, s.min_dihedral_deg);
  out << ", \"max_dihedral_deg\": ";
  meshx::core::write_json_num(out, s.max_dihedral_deg);
  out << ", \"max_rel_volume_error\": ";
  meshx::core::write_json_num(out, s.max_rel_volume_error);
  out << ", \"text_report\": ";
  meshx::core::write_json_str(out, s.text_report);
  out << ", \"blocks\": [";
  for (std::size_t i = 0; i < s.blocks.size(); ++i) {
    const auto& b = s.blocks[i];
    if (i > 0) out << ", ";
    out << "{\"vol_id\": " << b.vol_id
        << ", \"block_id\": " << b.block_id
        << ", \"name\": ";
    meshx::core::write_json_str(out, b.name);
    out << ", \"material\": ";
    meshx::core::write_json_str(out, b.material);
    out << ", \"tet_count\": " << b.tet_count
        << ", \"tet10_count\": " << b.tet10_count
        << ", \"min_scaled_jacobian\": ";
    meshx::core::write_json_num(out, b.min_scaled_jacobian);
    out << ", \"avg_scaled_jacobian\": ";
    meshx::core::write_json_num(out, b.avg_scaled_jacobian);
    out << ", \"max_aspect_ratio\": ";
    meshx::core::write_json_num(out, b.max_aspect_ratio);
    out << ", \"inverted_count\": " << b.inverted_count
        << ", \"poor_count\": " << b.poor_count << '}';
  }
  out << "], \"issues\": ";
  write_issues(out, s.issues);
  out << '}';
  p->last_error.clear();
  p->json_buf = out.str();
  return 0;
}

int meshx_python_cad_envs_json(meshx_project* p) {
  if (!p) return 1;
  const auto envs = meshx::api::discover_cad_python_envs();
  std::ostringstream out;
  out << "{\"envs\": [";
  for (std::size_t i = 0; i < envs.size(); ++i) {
    const auto& e = envs[i];
    if (i > 0) out << ", ";
    out << "{\"python_path\": ";
    meshx::core::write_json_str(out, e.python_path);
    out << ", \"version\": ";
    meshx::core::write_json_str(out, e.version);
    out << ", \"has_cadquery\": " << (e.has_cadquery ? "true" : "false")
        << ", \"has_paramak\": " << (e.has_paramak ? "true" : "false")
        << ", \"has_build123d\": " << (e.has_build123d ? "true" : "false")
        << ", \"has_parastell\": " << (e.has_parastell ? "true" : "false") << '}';
  }
  out << "]}";
  p->last_error.clear();
  p->json_buf = out.str();
  return 0;
}

}  // extern "C"
