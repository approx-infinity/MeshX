// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/api/project.hpp"
#include "meshx/api/project_impl.hpp"
#include "meshx/api/project_fem_splice.hpp"

#include <set>

#include "meshx/fem/fem_mesh.hpp"

namespace meshx::api {
namespace {

bool point_in_bbox(const Vec3& p, const BBox& bb, double margin) {
  return p.x >= bb.lo.x - margin && p.x <= bb.hi.x + margin &&
         p.y >= bb.lo.y - margin && p.y <= bb.hi.y + margin &&
         p.z >= bb.lo.z - margin && p.z <= bb.hi.z + margin;
}

std::vector<LocalMeshHotspot> filter_hotspots_for_targets(
    const geom::Model& cad,
    const std::vector<LocalMeshHotspot>& hotspots,
    const std::set<std::uint32_t>& target_vols) {
  if (target_vols.empty() || hotspots.empty()) return hotspots;
  std::vector<BBox> target_boxes;
  for (const auto& vol : cad.volumes()) {
    if (target_vols.count(vol.id.value) != 0) target_boxes.push_back(vol.bbox);
  }
  std::vector<LocalMeshHotspot> out;
  for (const auto& h : hotspots) {
    bool in_target = false;
    for (const auto& bb : target_boxes) {
      if (point_in_bbox(h.center, bb, h.radius * 0.25)) {
        in_target = true;
        break;
      }
    }
    if (!in_target) out.push_back(h);
  }
  return out;
}

void store_mesh_into_project(ProjectImplData& impl, FacetModel mesh) {
  detail::apply_persistent_fem_sets(impl, mesh);
  ProvenanceInfo prov;
  prov.working_unit = std::string(unit_name(impl.geom_model.working_unit()));
  prov.source_unit = std::string(unit_name(impl.geom_model.source_unit()));
  prov.unit_scale = impl.geom_model.unit_scale();
  impl.dagmc_model = make_dagmc_model(std::move(mesh), std::move(prov));
  impl.reset_verification();
}

}  // namespace

void Project::set_volume_max_elements(std::uint32_t volume_id, std::size_t max_elements) {
  if (max_elements == 0) {
    impl_->vol_max_elements.erase(volume_id);
  } else {
    impl_->vol_max_elements[volume_id] = max_elements;
    impl_->pending_local_vols.insert(volume_id);
  }
}

void Project::set_surface_max_elements(std::uint32_t surface_id, std::size_t max_elements) {
  if (max_elements == 0) {
    impl_->surf_max_elements.erase(surface_id);
  } else {
    impl_->surf_max_elements[surface_id] = max_elements;
    impl_->pending_local_surfs.insert(surface_id);
  }
}

std::map<std::uint32_t, std::size_t> Project::volume_max_elements() const {
  return impl_->vol_max_elements;
}

std::map<std::uint32_t, std::size_t> Project::surface_max_elements() const {
  return impl_->surf_max_elements;
}

std::map<std::uint32_t, std::size_t> Project::volume_tet_counts() const {
  std::map<std::uint32_t, std::size_t> out;
  if (!impl_->dagmc_model.has_value()) return out;
  for (const auto& v : impl_->dagmc_model->mesh.volumes) {
    out[v.global_id] = v.tet10.empty() ? v.tets.size() : v.tet10.size();
  }
  return out;
}

std::map<std::uint32_t, std::size_t> Project::surface_tri_counts() const {
  std::map<std::uint32_t, std::size_t> out;
  if (!impl_->dagmc_model.has_value()) return out;
  for (const auto& s : impl_->dagmc_model->mesh.surfaces) {
    out[s.global_id] = s.tri6.empty() ? s.tris.size() : s.tri6.size();
  }
  return out;
}

std::vector<std::uint32_t> Project::pending_local_refine_volumes() const {
  return std::vector<std::uint32_t>(impl_->pending_local_vols.begin(),
                                    impl_->pending_local_vols.end());
}

std::vector<std::uint32_t> Project::pending_local_refine_surfaces() const {
  return std::vector<std::uint32_t>(impl_->pending_local_surfs.begin(),
                                    impl_->pending_local_surfs.end());
}

std::vector<std::uint32_t> Project::pending_local_refine_regions() const {
  return std::vector<std::uint32_t>(impl_->pending_local_regions.begin(),
                                    impl_->pending_local_regions.end());
}

namespace {
RefinementRegion to_facet_region(const RefinementRegionInfo& ri) {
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
  return rr;
}
}  // namespace

std::uint32_t Project::add_refinement_region(const RefinementRegionInfo& region) {
  RefinementRegionInfo copy = region;
  if (copy.id == 0) copy.id = impl_->next_region_id++;
  else impl_->next_region_id = std::max(impl_->next_region_id, copy.id + 1);
  if (copy.name.empty()) copy.name = "Region #" + std::to_string(copy.id);
  impl_->refinement_regions.push_back(copy);
  impl_->pending_local_regions.insert(copy.id);
  impl_->refined_region_sizes.erase(copy.id);
  return copy.id;
}

bool Project::update_refinement_region(std::uint32_t region_id,
                                       const RefinementRegionInfo& region) {
  for (auto& r : impl_->refinement_regions) {
    if (r.id != region_id) continue;
    RefinementRegionInfo copy = region;
    copy.id = region_id;
    if (copy.name.empty()) copy.name = "Region #" + std::to_string(region_id);
    r = std::move(copy);
    impl_->pending_local_regions.insert(region_id);
    impl_->refined_region_sizes.erase(region_id);
    return true;
  }
  return false;
}

bool Project::remove_refinement_region(std::uint32_t region_id) {
  auto it = std::find_if(impl_->refinement_regions.begin(), impl_->refinement_regions.end(),
                         [&](const RefinementRegionInfo& r) { return r.id == region_id; });
  if (it == impl_->refinement_regions.end()) return false;
  impl_->refinement_regions.erase(it);
  impl_->pending_local_regions.erase(region_id);
  impl_->refined_region_sizes.erase(region_id);
  return true;
}

void Project::clear_refinement_regions() {
  impl_->refinement_regions.clear();
  impl_->pending_local_regions.clear();
  impl_->refined_region_sizes.clear();
}

std::vector<RefinementRegionInfo> Project::refinement_regions() const {
  return impl_->refinement_regions;
}

namespace {
std::size_t count_region_in_model(const FacetModel& fm, const RefinementRegionInfo& ri) {
  RefinementRegion fr = to_facet_region(ri);
  if (fr.shape == RefinementRegionShape::Painted && fr.points.size() > 48) {
    std::vector<Vec3> slim;
    slim.reserve(48);
    const std::size_t stride = std::max<std::size_t>(1, fr.points.size() / 48);
    for (std::size_t i = 0; i < fr.points.size() && slim.size() < 48; i += stride) slim.push_back(fr.points[i]);
    fr.points = std::move(slim);
  }
  const BBox rb = refinement_region_bbox(fr);
  if (rb.empty()) return 0;
  std::set<std::uint32_t> sv(ri.scope_volumes.begin(), ri.scope_volumes.end());
  std::set<std::uint32_t> ss(ri.scope_surfaces.begin(), ri.scope_surfaces.end());
  std::size_t cnt = 0;
  if (total_tetrahedra(fm) > 0) {
    for (const auto& v : fm.volumes) {
      if (ri.scoped_only && !sv.empty() && sv.count(v.global_id) == 0) continue;
      for (const auto& t : v.tets) {
        const Vec3 c = (fm.nodes[t[0]] + fm.nodes[t[1]] + fm.nodes[t[2]] + fm.nodes[t[3]]) * 0.25;
        if (c.x < rb.lo.x || c.x > rb.hi.x || c.y < rb.lo.y || c.y > rb.hi.y || c.z < rb.lo.z || c.z > rb.hi.z) continue;
        if (refinement_region_contains_point(fr, c)) ++cnt;
      }
    }
  } else {
    for (const auto& s : fm.surfaces) {
      if (ri.scoped_only && !ss.empty() && ss.count(s.global_id) == 0) continue;
      for (const auto& t : s.tris) {
        const Vec3 c = (fm.nodes[t[0]] + fm.nodes[t[1]] + fm.nodes[t[2]]) / 3.0;
        if (c.x < rb.lo.x || c.x > rb.hi.x || c.y < rb.lo.y || c.y > rb.hi.y || c.z < rb.lo.z || c.z > rb.hi.z) continue;
        if (refinement_region_contains_point(fr, c)) ++cnt;
      }
    }
  }
  return cnt;
}
}  // namespace

std::size_t Project::count_region_elements(const RefinementRegionInfo& region) const {
  if (!impl_->dagmc_model.has_value()) return 0;
  return count_region_in_model(impl_->dagmc_model->mesh, region);
}

std::map<std::uint32_t, std::size_t> Project::region_element_counts() const {
  std::map<std::uint32_t, std::size_t> out;
  if (!impl_->dagmc_model.has_value()) return out;
  for (const auto& ri : impl_->refinement_regions) {
    out[ri.id] = count_region_in_model(impl_->dagmc_model->mesh, ri);
  }
  return out;
}

Status Project::auto_refine_fem(const FemAutoRefineSpec& spec,
                                ProgressSink progress,
                                CancelToken cancel) {
  if (impl_->geom_model.empty()) {
    return Status::err(ErrorCode::InvalidArgument, "Import CAD geometry before auto_refine_fem()");
  }
  FacetingSpec fspec = detail::build_fem_faceting_spec(*impl_, spec.mesh);
  fspec.progress = std::move(progress);
  fspec.cancel = std::move(cancel);

  AutoRefineOptions aopts;
  aopts.max_iters = spec.max_iters;
  aopts.min_scaled_jacobian = spec.min_scaled_jacobian;
  aopts.max_rel_volume_error = spec.max_rel_volume_error;
  aopts.refine_factor = spec.refine_factor;
  aopts.min_size_floor = spec.min_size_floor;
  aopts.max_total_elements = spec.max_total_elements;
  if (impl_->dagmc_model.has_value() && impl_->pending_local_vols.empty() &&
      impl_->pending_local_surfs.empty() && impl_->pending_local_regions.empty()) {
    aopts.initial_mesh = &impl_->dagmc_model->mesh;
  }

  auto rres = auto_refine_geom_model(impl_->geom_model, fspec, aopts);
  if (rres.is_err()) return Status::err(rres.error().code, rres.error().message);

  impl_->pending_local_vols.clear();
  impl_->pending_local_surfs.clear();
  impl_->pending_local_regions.clear();
  impl_->refined_vol_sizes.clear();
  impl_->refined_surf_sizes.clear();
  impl_->refined_region_sizes.clear();
  for (const auto& [vid, ov] : rres.value().applied_spec.per_volume) {
    impl_->refined_vol_sizes[vid.value] = ov;
  }
  for (const auto& [sid, ov] : rres.value().applied_spec.per_surface) {
    impl_->refined_surf_sizes[sid.value] = ov;
  }
  for (const auto& reg : rres.value().applied_spec.regions) {
    if (reg.max_mesh_size > 0.0) impl_->refined_region_sizes[reg.id] = reg.max_mesh_size;
  }
  impl_->refined_hotspots = rres.value().applied_spec.hotspots;

  store_mesh_into_project(*impl_, std::move(rres.value().faceting.model));
  return Status::ok();
}

Status Project::local_auto_refine_fem(const FemAutoRefineSpec& spec,
                                      const std::vector<std::uint32_t>& target_volumes,
                                      const std::vector<std::uint32_t>& target_surfaces,
                                      ProgressSink progress,
                                      CancelToken cancel,
                                      const std::vector<std::uint32_t>& target_regions) {
  if (impl_->geom_model.empty()) {
    return Status::err(ErrorCode::InvalidArgument,
                       "Import CAD geometry before local_auto_refine_fem()");
  }

  std::set<std::uint32_t> target_vol_set(target_volumes.begin(), target_volumes.end());
  std::set<std::uint32_t> target_surf_set(target_surfaces.begin(), target_surfaces.end());
  std::set<std::uint32_t> target_reg_set(target_regions.begin(), target_regions.end());
  if (target_vol_set.empty() && target_surf_set.empty() && target_reg_set.empty()) {
    target_vol_set = impl_->pending_local_vols;
    target_surf_set = impl_->pending_local_surfs;
    target_reg_set = impl_->pending_local_regions;
  }
  if (target_vol_set.empty() && target_surf_set.empty() && target_reg_set.empty()) {
    for (const auto& [vid, _] : impl_->vol_mesh_sizes) target_vol_set.insert(vid);
    for (const auto& [sid, _] : impl_->surf_mesh_sizes) target_surf_set.insert(sid);
    for (const auto& r : impl_->refinement_regions) target_reg_set.insert(r.id);
  }
  if (target_vol_set.empty() && target_surf_set.empty() && target_reg_set.empty()) {
    return Status::err(ErrorCode::InvalidArgument,
                       "No target or modified volumes/surfaces/regions specified for local_auto_refine_fem()");
  }

  FacetingSpec fspec = detail::build_fem_faceting_spec(*impl_, spec.mesh);
  fspec.progress = std::move(progress);
  fspec.cancel = std::move(cancel);

  // Preserve converged auto-refined sizes on frozen (non-target) entities across incremental passes.
  for (const auto& [vid, ov] : impl_->refined_vol_sizes) {
    if (target_vol_set.count(vid) == 0) fspec.per_volume[VolumeId{vid}] = ov;
  }
  for (const auto& [sid, ov] : impl_->refined_surf_sizes) {
    if (target_surf_set.count(sid) == 0) fspec.per_surface[SurfaceId{sid}] = ov;
  }
  for (auto& rr : fspec.regions) {
    if (target_reg_set.count(rr.id) == 0) {
      if (auto rit = impl_->refined_region_sizes.find(rr.id); rit != impl_->refined_region_sizes.end()) {
        rr.max_mesh_size = rit->second;
      }
    }
  }
  fspec.hotspots = filter_hotspots_for_targets(
      impl_->geom_model, impl_->refined_hotspots, target_vol_set);

  AutoRefineOptions aopts;
  aopts.max_iters = spec.max_iters;
  aopts.min_scaled_jacobian = spec.min_scaled_jacobian;
  aopts.max_rel_volume_error = spec.max_rel_volume_error;
  aopts.refine_factor = spec.refine_factor;
  aopts.min_size_floor = spec.min_size_floor;
  aopts.max_total_elements = spec.max_total_elements;
  aopts.local_mode = true;
  if (impl_->dagmc_model.has_value() && impl_->pending_local_vols.empty() &&
      impl_->pending_local_surfs.empty() && impl_->pending_local_regions.empty()) {
    aopts.initial_mesh = &impl_->dagmc_model->mesh;
  }
  for (std::uint32_t vid : target_vol_set) aopts.target_volumes.push_back(VolumeId{vid});
  for (std::uint32_t sid : target_surf_set) aopts.target_surfaces.push_back(SurfaceId{sid});
  for (std::uint32_t rid : target_reg_set) aopts.target_regions.push_back(rid);
  for (const auto& [vid, cap] : impl_->vol_max_elements) {
    aopts.max_elements_per_volume[VolumeId{vid}] = cap;
  }
  for (const auto& [sid, cap] : impl_->surf_max_elements) {
    aopts.max_elements_per_surface[SurfaceId{sid}] = cap;
  }

  FacetModel spliced;
  AutoRefineResult rval;
  Status splice_status = Status::ok();
  const bool used_splice =
      impl_->dagmc_model.has_value() && fspec.generate_volume_tets &&
      detail::try_splice_local_component(impl_->geom_model, impl_->dagmc_model->mesh, fspec, aopts,
                                         target_vol_set, target_surf_set, target_reg_set,
                                         spliced, rval, splice_status);
  if (used_splice) {
    if (splice_status.is_err()) return splice_status;
  } else {
    auto rres = auto_refine_geom_model(impl_->geom_model, fspec, aopts);
    if (rres.is_err()) return Status::err(rres.error().code, rres.error().message);
    rval = std::move(rres.value());
    spliced = std::move(rval.faceting.model);
  }

  const FacetModel& applied_mesh = spliced; (void)applied_mesh;
  const FacetingSpec& applied = rval.applied_spec;
  for (std::uint32_t vid : target_vol_set) {
    auto it = applied.per_volume.find(VolumeId{vid});
    if (it != applied.per_volume.end()) impl_->refined_vol_sizes[vid] = it->second;
    impl_->pending_local_vols.erase(vid);
  }
  for (std::uint32_t sid : target_surf_set) {
    auto it = applied.per_surface.find(SurfaceId{sid});
    if (it != applied.per_surface.end()) impl_->refined_surf_sizes[sid] = it->second;
    impl_->pending_local_surfs.erase(sid);
  }
  for (std::uint32_t rid : target_reg_set) {
    for (const auto& reg : applied.regions) {
      if (reg.id == rid && reg.max_mesh_size > 0.0) impl_->refined_region_sizes[rid] = reg.max_mesh_size;
    }
    impl_->pending_local_regions.erase(rid);
  }
  for (VolumeId vid : rval.refined_volumes) {
    auto it = applied.per_volume.find(vid);
    if (it != applied.per_volume.end()) impl_->refined_vol_sizes[vid.value] = it->second;
    impl_->pending_local_vols.erase(vid.value);
  }
  for (SurfaceId sid : rval.refined_surfaces) {
    auto it = applied.per_surface.find(sid);
    if (it != applied.per_surface.end()) impl_->refined_surf_sizes[sid.value] = it->second;
    impl_->pending_local_surfs.erase(sid.value);
  }
  impl_->refined_hotspots = applied.hotspots;

  store_mesh_into_project(*impl_, std::move(spliced));
  return Status::ok();
}

}  // namespace meshx::api
