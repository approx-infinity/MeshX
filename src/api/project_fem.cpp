// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/api/project.hpp"
#include "meshx/api/project_impl.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>

#include "meshx/dagmc/companion_io.hpp"
#include "meshx/facet/faceting.hpp"
#include "meshx/fem/exodus_io.hpp"
#include "meshx/fem/fem_mesh.hpp"
#include "meshx/geom/model.hpp"
#include "meshx/geom/queries.hpp"
#include "meshx/verify/fem_verify.hpp"

namespace meshx::api {
namespace detail {

FacetingSpec build_fem_faceting_spec(const ProjectImplData& impl, const FemMeshSpec& spec) {
  FacetingSpec fspec;
  fspec.backend = (spec.mesher == "occt") ? MesherBackend::Occt : MesherBackend::Gmsh;
  fspec.element_order = (spec.element_order == 2) ? 2 : 1;
  fspec.fast_order2 = spec.fast_order2;
  fspec.gmsh_algorithm_2d = spec.gmsh_algorithm_2d;
  fspec.gmsh_algorithm_3d = spec.gmsh_algorithm_3d;
  fspec.gmsh_threads = spec.gmsh_threads;
  fspec.generate_volume_tets = (fspec.backend == MesherBackend::Gmsh);
  fspec.curvature_sizing = spec.curvature_sizing;
  fspec.size_gradation = spec.size_gradation;
  fspec.optimize_mesh = spec.optimize_mesh;
  fspec.deflection = spec.deflection;
  fspec.angular_deg = spec.angular_deg;
  fspec.min_mesh_size = spec.min_mesh_size;
  fspec.max_mesh_size = spec.max_mesh_size;

  for (const auto& [vid, ov] : impl.vol_mesh_sizes) {
    fspec.per_volume[VolumeId{vid}] = FacetingOverride{0.0, 0.0, ov.min_size, ov.max_size};
  }
  for (const auto& [sid, ov] : impl.surf_mesh_sizes) {
    fspec.per_surface[SurfaceId{sid}] = FacetingOverride{0.0, 0.0, ov.min_size, ov.max_size};
  }
  for (const auto& [cid, ov] : impl.curve_mesh_sizes) {
    fspec.per_curve[CurveId{cid}] = FacetingOverride{0.0, 0.0, ov.min_size, ov.max_size};
  }
  for (const auto& ri : impl.refinement_regions) {
    RefinementRegion rr;
    rr.id = ri.id;
    rr.name = ri.name;
    rr.shape = static_cast<RefinementRegionShape>(std::clamp(ri.shape, 0, 3));
    rr.center = ri.center;
    rr.size = ri.size;
    rr.axis = ri.axis;
    rr.radius = ri.radius;
    rr.thickness = ri.thickness;
    rr.min_mesh_size = ri.min_mesh_size;
    rr.max_mesh_size = ri.max_mesh_size;
    rr.max_elements = ri.max_elements;
    rr.scoped_only = ri.scoped_only;
    rr.scope_volumes = ri.scope_volumes;
    rr.scope_surfaces = ri.scope_surfaces;
    rr.points = ri.points;
    fspec.regions.push_back(std::move(rr));
  }
  return fspec;
}

void apply_persistent_fem_sets(const ProjectImplData& impl, FacetModel& mesh) {
  for (auto& vol : mesh.volumes) {
    auto it = impl.vol_block_overrides.find(vol.global_id);
    if (it != impl.vol_block_overrides.end()) {
      if (it->second.first != 0) vol.block_id = it->second.first;
      if (!it->second.second.empty()) vol.name = it->second.second;
    } else if (vol.block_id == 0) {
      vol.block_id = vol.global_id;
    }
  }

  for (const auto& ss : impl.fem_sidesets) {
    auto it = std::find_if(mesh.sidesets.begin(), mesh.sidesets.end(),
                           [&](const SidesetDef& s) { return s.id == ss.id; });
    if (it != mesh.sidesets.end()) *it = ss;
    else mesh.sidesets.push_back(ss);
  }

  for (const auto& rule : impl.fem_nodeset_rules) {
    NodesetDef ns;
    ns.id = rule.id;
    ns.name = rule.name;
    if (!rule.surface_ids.empty()) {
      ns.node_indices = collect_surface_node_indices(mesh, rule.surface_ids);
    } else {
      ns.node_indices = rule.node_indices;
    }
    auto it = std::find_if(mesh.nodesets.begin(), mesh.nodesets.end(),
                           [&](const NodesetDef& n) { return n.id == ns.id; });
    if (it != mesh.nodesets.end()) *it = std::move(ns);
    else mesh.nodesets.push_back(std::move(ns));
  }

  for (const auto& ns : impl.fem_nodesets) {
    auto it = std::find_if(mesh.nodesets.begin(), mesh.nodesets.end(),
                           [&](const NodesetDef& n) { return n.id == ns.id; });
    if (it == mesh.nodesets.end()) mesh.nodesets.push_back(ns);
  }
  sync_fem_sets_from_mesh(mesh);
}

}  // namespace detail

namespace {

FemQualitySummary to_fem_quality_summary(const verify::FemVerifyReport& r) {
  FemQualitySummary out;
  out.passed = r.passed;
  out.conformal_boundary = r.conformal_boundary;
  out.elem_order = r.elem_order;
  out.total_blocks = r.total_blocks;
  out.total_tets = r.total_tets;
  out.total_tet10 = r.total_tet10;
  out.inverted_tets = r.inverted_tets;
  out.poor_tets = r.poor_tets;
  out.boundary_mismatches = r.boundary_mismatches;
  out.min_scaled_jacobian = r.min_scaled_jacobian;
  out.avg_scaled_jacobian = r.avg_scaled_jacobian;
  out.max_aspect_ratio = r.max_aspect_ratio;
  out.min_dihedral_deg = r.min_dihedral_deg;
  out.max_dihedral_deg = r.max_dihedral_deg;
  out.max_rel_volume_error = r.max_rel_volume_error;
  out.text_report = verify::format_fem_verify_report_text(r);
  for (const auto& b : r.blocks) {
    out.blocks.push_back(FemBlockInfo{
        b.vol_id, b.block_id, b.name, b.material, b.tet_count, b.tet10_count,
        b.min_scaled_jacobian, b.avg_scaled_jacobian, b.max_aspect_ratio,
        b.inverted_count, b.poor_count});
  }
  for (const auto& iss : r.issues) out.issues.push_back(to_issue_summary(iss));
  return out;
}

}  // namespace

std::size_t Project::set_volume_block(const std::vector<std::uint32_t>& volume_ids,
                                      std::uint32_t block_id,
                                      std::string_view block_name) {
  std::size_t updated = 0;
  for (std::uint32_t vid : volume_ids) {
    impl_->vol_block_overrides[vid] = {block_id, std::string(block_name)};
    if (!impl_->geom_model.empty()) {
      if (auto* v = impl_->geom_model.find_volume(VolumeId{vid})) {
        if (!block_name.empty()) v->name = std::string(block_name);
        ++updated;
      }
    }
    if (impl_->dagmc_model.has_value()) {
      for (auto& mv : impl_->dagmc_model->mesh.volumes) {
        if (mv.global_id == vid) {
          if (block_id != 0) mv.block_id = block_id;
          if (!block_name.empty()) mv.name = std::string(block_name);
          ++updated;
        }
      }
    }
  }
  return updated;
}

std::uint32_t Project::create_sideset(const std::vector<std::uint32_t>& surface_ids,
                                      std::uint32_t sideset_id,
                                      std::string_view name,
                                      std::string_view bc_type) {
  std::uint32_t next_id = sideset_id;
  if (next_id == 0) {
    next_id = 1;
    for (const auto& s : impl_->fem_sidesets) next_id = std::max(next_id, s.id + 1);
    if (impl_->dagmc_model.has_value()) {
      for (const auto& s : impl_->dagmc_model->mesh.sidesets) next_id = std::max(next_id, s.id + 1);
    }
  }
  SidesetDef ss;
  ss.id = next_id;
  ss.name = name.empty() ? ("sideset_" + std::to_string(next_id)) : std::string(name);
  ss.bc_type = bc_type.empty() ? ss.name : std::string(bc_type);
  ss.surface_ids = surface_ids;

  auto it = std::find_if(impl_->fem_sidesets.begin(), impl_->fem_sidesets.end(),
                         [&](const SidesetDef& s) { return s.id == ss.id; });
  if (it != impl_->fem_sidesets.end()) *it = ss;
  else impl_->fem_sidesets.push_back(ss);

  if (!ss.bc_type.empty()) set_surface_bc(surface_ids, ss.bc_type);
  if (impl_->dagmc_model.has_value()) {
    auto mit = std::find_if(impl_->dagmc_model->mesh.sidesets.begin(),
                            impl_->dagmc_model->mesh.sidesets.end(),
                            [&](const SidesetDef& s) { return s.id == ss.id; });
    if (mit != impl_->dagmc_model->mesh.sidesets.end()) *mit = ss;
    else impl_->dagmc_model->mesh.sidesets.push_back(ss);
  }
  return ss.id;
}

std::uint32_t Project::create_sideset_by_plane(Vec3 point,
                                               Vec3 normal,
                                               std::uint32_t sideset_id,
                                               std::string_view name,
                                               std::string_view bc_type,
                                               double tol) {
  const Vec3 n = normalized(normal);
  if (length_sq(n) <= 1e-24) return 0;
  std::vector<std::uint32_t> matched;
  if (!impl_->geom_model.empty()) {
    for (const auto& s : impl_->geom_model.surfaces()) {
      const Vec3 c = (s.bbox.lo + s.bbox.hi) * 0.5;
      const double dist = std::abs(dot(c - point, n));
      const double span = std::max(std::abs(dot(s.bbox.hi - s.bbox.lo, n)), 0.0);
      if (dist <= tol && span <= tol * 2.0) matched.push_back(s.id.value);
    }
  } else if (impl_->dagmc_model.has_value()) {
    const FacetModel& m = impl_->dagmc_model->mesh;
    for (const auto& s : m.surfaces) {
      if (s.tris.empty()) continue;
      bool all_on = true;
      for (const auto& t : s.tris) {
        if (std::abs(dot(m.nodes[t[0]] - point, n)) > tol ||
            std::abs(dot(m.nodes[t[1]] - point, n)) > tol ||
            std::abs(dot(m.nodes[t[2]] - point, n)) > tol) {
          all_on = false;
          break;
        }
      }
      if (all_on) matched.push_back(s.global_id);
    }
  }
  if (matched.empty()) return 0;
  return create_sideset(matched, sideset_id, name, bc_type);
}

std::uint32_t Project::create_nodeset(const std::vector<std::uint32_t>& node_indices,
                                      std::uint32_t nodeset_id,
                                      std::string_view name) {
  std::uint32_t next_id = nodeset_id;
  if (next_id == 0) {
    next_id = 1;
    for (const auto& n : impl_->fem_nodesets) next_id = std::max(next_id, n.id + 1);
    for (const auto& n : impl_->fem_nodeset_rules) next_id = std::max(next_id, n.id + 1);
  }
  NodesetDef ns;
  ns.id = next_id;
  ns.name = name.empty() ? ("nodeset_" + std::to_string(next_id)) : std::string(name);
  ns.node_indices = node_indices;
  impl_->fem_nodesets.push_back(ns);
  impl_->fem_nodeset_rules.push_back(FemNodesetRule{ns.id, ns.name, node_indices, {}});
  if (impl_->dagmc_model.has_value()) impl_->dagmc_model->mesh.nodesets.push_back(ns);
  return ns.id;
}

std::uint32_t Project::create_nodeset_by_surfaces(const std::vector<std::uint32_t>& surface_ids,
                                                  std::uint32_t nodeset_id,
                                                  std::string_view name) {
  std::uint32_t next_id = nodeset_id;
  if (next_id == 0) {
    next_id = 1;
    for (const auto& n : impl_->fem_nodesets) next_id = std::max(next_id, n.id + 1);
    for (const auto& n : impl_->fem_nodeset_rules) next_id = std::max(next_id, n.id + 1);
  }
  std::vector<std::uint32_t> nids;
  if (impl_->dagmc_model.has_value()) {
    nids = collect_surface_node_indices(impl_->dagmc_model->mesh, surface_ids);
  }
  const std::string nm = name.empty() ? ("nodeset_" + std::to_string(next_id)) : std::string(name);
  impl_->fem_nodeset_rules.push_back(FemNodesetRule{next_id, nm, nids, surface_ids});
  if (impl_->dagmc_model.has_value() && !nids.empty()) {
    NodesetDef ns{next_id, nm, std::move(nids)};
    impl_->fem_nodesets.push_back(ns);
    impl_->dagmc_model->mesh.nodesets.push_back(std::move(ns));
  }
  return next_id;
}

std::uint32_t Project::create_nodeset_by_plane(Vec3 point,
                                               Vec3 normal,
                                               std::uint32_t nodeset_id,
                                               std::string_view name,
                                               double tol) {
  if (!impl_->dagmc_model.has_value()) return 0;
  std::vector<std::uint32_t> nids = collect_plane_node_indices(impl_->dagmc_model->mesh, point, normal, tol);
  if (nids.empty()) return 0;
  return create_nodeset(nids, nodeset_id, name);
}

std::vector<FemSidesetRule> Project::sidesets() const {
  std::vector<FemSidesetRule> out;
  const auto& src = impl_->dagmc_model.has_value() ? impl_->dagmc_model->mesh.sidesets : impl_->fem_sidesets;
  for (const auto& s : src) out.push_back(FemSidesetRule{s.id, s.name, s.bc_type, s.surface_ids});
  return out;
}

std::vector<FemNodesetRule> Project::nodesets() const {
  if (impl_->dagmc_model.has_value() && !impl_->dagmc_model->mesh.nodesets.empty()) {
    std::vector<FemNodesetRule> out;
    for (const auto& n : impl_->dagmc_model->mesh.nodesets) {
      std::vector<std::uint32_t> sids;
      for (const auto& r : impl_->fem_nodeset_rules) {
        if (r.id == n.id) {
          sids = r.surface_ids;
          break;
        }
      }
      out.push_back(FemNodesetRule{n.id, n.name, n.node_indices, std::move(sids)});
    }
    return out;
  }
  return impl_->fem_nodeset_rules;
}

void Project::clear_fem_sets() {
  impl_->vol_block_overrides.clear();
  impl_->fem_sidesets.clear();
  impl_->fem_nodesets.clear();
  impl_->fem_nodeset_rules.clear();
  if (impl_->dagmc_model.has_value()) {
    impl_->dagmc_model->mesh.sidesets.clear();
    impl_->dagmc_model->mesh.nodesets.clear();
  }
}

Status Project::generate_fem_mesh(const FemMeshSpec& spec,
                                  ProgressSink progress,
                                  CancelToken cancel) {
  if (impl_->geom_model.empty()) {
    return Status::err(ErrorCode::InvalidArgument, "Import CAD geometry before generate_fem_mesh()");
  }
  FacetingSpec fspec = detail::build_fem_faceting_spec(*impl_, spec);
  fspec.progress = std::move(progress);
  fspec.cancel = std::move(cancel);

  auto fres = generate_fem_volume_mesh(impl_->geom_model, fspec);
  if (fres.is_err()) return Status::err(fres.error().code, fres.error().message);

  FacetModel mesh = std::move(fres.value().model);
  detail::apply_persistent_fem_sets(*impl_, mesh);
  ProvenanceInfo prov;
  prov.working_unit = std::string(unit_name(impl_->geom_model.working_unit()));
  prov.source_unit = std::string(unit_name(impl_->geom_model.source_unit()));
  prov.unit_scale = impl_->geom_model.unit_scale();
  impl_->dagmc_model = make_dagmc_model(std::move(mesh), std::move(prov));
  impl_->reset_verification();
  return Status::ok();
}

Result<FemQualitySummary> Project::verify_fem(double min_jacobian,
                                              double max_aspect_ratio,
                                              double max_rel_vol_error) {
  if (!impl_->dagmc_model.has_value()) {
    return Result<FemQualitySummary>::err(
        ErrorCode::InvalidArgument, "Generate FEM mesh before calling verify_fem()");
  }
  verify::FemVerifyOptions opts;
  opts.min_scaled_jacobian = min_jacobian;
  opts.max_aspect_ratio = max_aspect_ratio;
  opts.max_rel_volume_error = max_rel_vol_error;

  const geom::Model* cad = impl_->geom_model.empty() ? nullptr : &impl_->geom_model;
  impl_->last_fem_verify = verify::verify_fem_mesh(impl_->dagmc_model->mesh, cad, opts);
  return Result<FemQualitySummary>::ok(to_fem_quality_summary(*impl_->last_fem_verify));
}

Status Project::export_fem(std::string_view exo_path,
                           std::string_view msh_path,
                           std::string_view vtu_path,
                           std::string_view report_json_path) {
  if (!impl_->dagmc_model.has_value()) {
    return Status::err(ErrorCode::InvalidArgument, "Generate FEM mesh before calling export_fem()");
  }
  const FacetModel& mesh = impl_->dagmc_model->mesh;
  if (!exo_path.empty()) {
    Status st = write_exodus(mesh, exo_path);
    if (st.is_err()) return st;
  }
  if (!msh_path.empty()) {
    Status st = write_gmsh_msh(mesh, msh_path);
    if (st.is_err()) return st;
  }
  if (!vtu_path.empty()) {
    Status st = write_vtu(mesh, vtu_path);
    if (st.is_err()) return st;
  }
  if (!report_json_path.empty() && impl_->last_fem_verify.has_value()) {
    Status st = verify::write_fem_verify_report_json(*impl_->last_fem_verify, report_json_path);
    if (st.is_err()) return st;
  }
  return Status::ok();
}

MeshBuffer Project::mesh_buffer() const {
  MeshBuffer buf;
  if (!impl_->dagmc_model.has_value()) return buf;
  const FacetModel& mesh = impl_->dagmc_model->mesh;
  buf.nodes = mesh.nodes;
  for (const FacetSurface& s : mesh.surfaces) {
    std::uint32_t vid = 0;
    if (s.fwd_vol >= 0 && static_cast<std::size_t>(s.fwd_vol) < mesh.volumes.size()) vid = mesh.volumes[s.fwd_vol].global_id;
    else if (s.rev_vol >= 0 && static_cast<std::size_t>(s.rev_vol) < mesh.volumes.size()) vid = mesh.volumes[s.rev_vol].global_id;
    for (const auto& t : s.tris) {
      buf.triangles.push_back(t); buf.tri_volume_ids.push_back(vid); buf.tri_surface_ids.push_back(s.global_id);
    }
  }
  if (impl_->last_verify.has_value()) {
    const auto& rep = *impl_->last_verify;
    for (const auto& oe : rep.open_edge_coords) buf.open_edges.emplace_back(oe.a, oe.b);
    for (const auto& vv : rep.volumes) {
      if (vv.open_edges > 0 || vv.non_manifold_edges > 0 || vv.ray_parity_leaks > 0 || vv.signed_volume <= 0.0) {
        buf.issue_volume_ids.insert(vv.global_id);
      }
    }
    for (const auto& iss : rep.issues) {
      if (iss.code == "faceted_overlap") {
        if (iss.entity_id != 0) { buf.overlap_volume_ids.insert(iss.entity_id); buf.issue_volume_ids.insert(iss.entity_id); }
        buf.issue_markers.push_back(DiagnosticMarker{iss.location, 2, iss.entity_id});
      } else if (iss.code == "ray_parity_leak") {
        buf.issue_markers.push_back(DiagnosticMarker{iss.location, 1, iss.entity_id});
      }
    }
  } else if (buf.triangles.size() <= 250000) {
    buf.open_edges = collect_open_edge_segments(mesh);
    if (!buf.open_edges.empty()) {
      for (std::uint32_t vi = 0; vi < mesh.volumes.size(); ++vi) {
        if (count_volume_open_edges(mesh, vi) > 0) buf.issue_volume_ids.insert(mesh.volumes[vi].global_id);
      }
    }
  }
  for (const auto& iss : impl_->last_openmc_issues) {
    if (iss.code == "openmc_lost_particle") buf.issue_markers.push_back(DiagnosticMarker{iss.location, 1, iss.entity_id});
  }
  for (const auto& v : mesh.volumes) {
    const std::uint32_t bid = (v.block_id != 0) ? v.block_id : v.global_id;
    for (const auto& tet : v.tets) { buf.tets.push_back(tet); buf.tet_block_ids.push_back(bid); }
  }
  if (impl_->last_fem_verify.has_value()) {
    const auto& fr = *impl_->last_fem_verify;
    buf.surf_min_jacobians = fr.surf_min_jacobians;
    for (const auto& vsj : fr.vol_tet_scaled_jacobians) {
      buf.tet_scaled_jacobians.insert(buf.tet_scaled_jacobians.end(), vsj.begin(), vsj.end());
    }
    for (const auto& mk : fr.markers) buf.issue_markers.push_back(DiagnosticMarker{mk.centroid, 3, mk.block_id});
  }
  if (!impl_->geom_model.empty()) {
    for (const auto& seg : geom::discretize_curves(impl_->geom_model)) {
      buf.cad_edges.push_back(EdgeSegment{seg.curve_id.value, seg.a, seg.b});
    }
  }
  return buf;
}

bool Project::has_geometry() const { return !impl_->geom_model.empty(); }
bool Project::has_facets() const { return impl_->dagmc_model.has_value(); }
std::size_t Project::tetrahedra_count() const {
  return impl_->dagmc_model.has_value() ? total_tetrahedra(impl_->dagmc_model->mesh) : 0;
}

}  // namespace meshx::api
