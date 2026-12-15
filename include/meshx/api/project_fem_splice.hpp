// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>

#include <limits>
#include <queue>
#include <set>
#include <unordered_map>

#include "meshx/fem/fem_mesh.hpp"

namespace meshx::api::detail {

// Remeshes only the topological connected component of volumes/surfaces touched by local targets,
// splicing results back into the existing mesh so unrelated volumes (e.g. EU DEMO coils) stay intact.
inline bool try_splice_local_component(const geom::Model& model,
                                       const FacetModel& prev_mesh,
                                       const FacetingSpec& fspec,
                                       const AutoRefineOptions& aopts,
                                       const std::set<std::uint32_t>& target_vol_set,
                                       const std::set<std::uint32_t>& target_surf_set,
                                       const std::set<std::uint32_t>& target_reg_set,
                                       FacetModel& merged_out,
                                       AutoRefineResult& rres_out,
                                       Status& err_out) {
  if (prev_mesh.elem_order != (fspec.element_order == 2 ? 2 : 1) ||
      prev_mesh.volumes.size() != model.volumes().size() ||
      prev_mesh.surfaces.size() != model.surfaces().size()) {
    return false;
  }
  std::set<std::size_t> comp_vols;
  std::unordered_map<std::uint32_t, std::size_t> vid_to_idx;
  for (std::size_t vi = 0; vi < model.volumes().size(); ++vi) {
    vid_to_idx[model.volumes()[vi].id.value] = vi;
    if (target_vol_set.count(model.volumes()[vi].id.value) != 0) comp_vols.insert(vi);
  }
  for (const auto& s : model.surfaces()) {
    if (target_surf_set.count(s.id.value) == 0) continue;
    if (s.fwd_vol.valid()) comp_vols.insert(vid_to_idx[s.fwd_vol.value]);
    if (s.rev_vol.valid()) comp_vols.insert(vid_to_idx[s.rev_vol.value]);
  }
  for (const auto& r : fspec.regions) {
    if (target_reg_set.count(r.id) == 0) continue;
    if (r.scoped_only && (!r.scope_volumes.empty() || !r.scope_surfaces.empty())) {
      for (std::uint32_t vid : r.scope_volumes) {
        if (auto it = vid_to_idx.find(vid); it != vid_to_idx.end()) comp_vols.insert(it->second);
      }
      for (std::uint32_t sid : r.scope_surfaces) {
        if (const auto* s = model.find_surface(SurfaceId{sid})) {
          if (s->fwd_vol.valid()) comp_vols.insert(vid_to_idx[s->fwd_vol.value]);
          if (s->rev_vol.valid()) comp_vols.insert(vid_to_idx[s->rev_vol.value]);
        }
      }
    } else {
      for (std::size_t vi = 0; vi < model.volumes().size(); ++vi) {
        if (refinement_region_overlaps_bbox(r, model.volumes()[vi].bbox)) comp_vols.insert(vi);
      }
    }
  }
  std::queue<std::size_t> q;
  for (std::size_t vi : comp_vols) q.push(vi);
  while (!q.empty()) {
    const std::size_t vi = q.front();
    q.pop();
    const VolumeId vid = model.volumes()[vi].id;
    for (const auto& s : model.surfaces()) {
      if (s.fwd_vol == vid && s.rev_vol.valid() && comp_vols.insert(vid_to_idx[s.rev_vol.value]).second) {
        q.push(vid_to_idx[s.rev_vol.value]);
      } else if (s.rev_vol == vid && s.fwd_vol.valid() && comp_vols.insert(vid_to_idx[s.fwd_vol.value]).second) {
        q.push(vid_to_idx[s.fwd_vol.value]);
      }
    }
  }
  if (comp_vols.empty() || comp_vols.size() >= model.volumes().size()) return false;

  BRep_Builder builder;
  TopoDS_Compound sub_comp;
  builder.MakeCompound(sub_comp);
  for (std::size_t vi : comp_vols) {
    const auto solid = model.solid_shape(model.volumes()[vi].id);
    if (solid.IsNull()) return false;
    builder.Add(sub_comp, solid);
  }
  geom::Model sub_gm(model.working_unit());
  sub_gm.set_tolerances(model.tolerances());
  // model.solid_shape() is already in working_unit(); passing source_unit() would scale a second time!
  if (sub_gm.set_shape(sub_comp, model.working_unit()).is_err() ||
      sub_gm.volumes().size() != comp_vols.size()) {
    return false;
  }
  sub_gm.set_source_unit_info(model.source_unit());

  std::vector<std::size_t> sub_to_orig_vol(sub_gm.volumes().size(), 0);
  std::unordered_map<std::uint32_t, std::uint32_t> orig_to_sub_vid, sub_to_orig_vid;
  for (std::size_t svi = 0; svi < sub_gm.volumes().size(); ++svi) {
    const auto& sshape = sub_gm.solid_shape(sub_gm.volumes()[svi].id);
    bool matched = false;
    for (std::size_t vi : comp_vols) {
      if (sshape.IsSame(model.solid_shape(model.volumes()[vi].id))) {
        sub_to_orig_vol[svi] = vi;
        orig_to_sub_vid[model.volumes()[vi].id.value] = sub_gm.volumes()[svi].id.value;
        sub_to_orig_vid[sub_gm.volumes()[svi].id.value] = model.volumes()[vi].id.value;
        sub_gm.volumes_mut()[svi].name = model.volumes()[vi].name;
        sub_gm.volumes_mut()[svi].material = model.volumes()[vi].material;
        sub_gm.volumes_mut()[svi].color = model.volumes()[vi].color;
        matched = true;
        break;
      }
    }
    if (!matched) return false;
  }
  std::vector<std::size_t> sub_to_orig_surf(sub_gm.surfaces().size(), 0);
  std::set<std::size_t> comp_surf_indices;
  std::unordered_map<std::uint32_t, std::uint32_t> orig_to_sub_sid, sub_to_orig_sid;
  for (std::size_t ssi = 0; ssi < sub_gm.surfaces().size(); ++ssi) {
    const auto& fshape = sub_gm.face_shape(sub_gm.surfaces()[ssi].id);
    bool matched = false;
    for (std::size_t si = 0; si < model.surfaces().size(); ++si) {
      if (fshape.IsSame(model.face_shape(model.surfaces()[si].id))) {
        sub_to_orig_surf[ssi] = si;
        comp_surf_indices.insert(si);
        orig_to_sub_sid[model.surfaces()[si].id.value] = sub_gm.surfaces()[ssi].id.value;
        sub_to_orig_sid[sub_gm.surfaces()[ssi].id.value] = model.surfaces()[si].id.value;
        sub_gm.surfaces_mut()[ssi].bc = model.surfaces()[si].bc;
        matched = true;
        break;
      }
    }
    if (!matched) return false;
  }
  FacetingSpec sub_spec = fspec;
  sub_spec.per_volume.clear();
  for (const auto& [vid, ov] : fspec.per_volume) {
    if (orig_to_sub_vid.count(vid.value)) sub_spec.per_volume[VolumeId{orig_to_sub_vid[vid.value]}] = ov;
  }
  sub_spec.per_surface.clear();
  for (const auto& [sid, ov] : fspec.per_surface) {
    if (orig_to_sub_sid.count(sid.value)) sub_spec.per_surface[SurfaceId{orig_to_sub_sid[sid.value]}] = ov;
  }
  for (auto& r : sub_spec.regions) {
    std::vector<std::uint32_t> sv, ss;
    for (auto v : r.scope_volumes) if (orig_to_sub_vid.count(v)) sv.push_back(orig_to_sub_vid[v]);
    for (auto s : r.scope_surfaces) if (orig_to_sub_sid.count(s)) ss.push_back(orig_to_sub_sid[s]);
    r.scope_volumes = std::move(sv);
    r.scope_surfaces = std::move(ss);
  }
  AutoRefineOptions sub_opts = aopts;
  sub_opts.initial_mesh = nullptr;
  sub_opts.target_volumes.clear();
  for (auto v : aopts.target_volumes) {
    if (orig_to_sub_vid.count(v.value)) sub_opts.target_volumes.push_back(VolumeId{orig_to_sub_vid[v.value]});
  }
  sub_opts.target_surfaces.clear();
  for (auto s : aopts.target_surfaces) {
    if (orig_to_sub_sid.count(s.value)) sub_opts.target_surfaces.push_back(SurfaceId{orig_to_sub_sid[s.value]});
  }
  sub_opts.max_elements_per_volume.clear();
  for (const auto& [v, c] : aopts.max_elements_per_volume) {
    if (orig_to_sub_vid.count(v.value)) sub_opts.max_elements_per_volume[VolumeId{orig_to_sub_vid[v.value]}] = c;
  }
  sub_opts.max_elements_per_surface.clear();
  for (const auto& [s, c] : aopts.max_elements_per_surface) {
    if (orig_to_sub_sid.count(s.value)) sub_opts.max_elements_per_surface[SurfaceId{orig_to_sub_sid[s.value]}] = c;
  }

  auto res = auto_refine_geom_model(sub_gm, sub_spec, sub_opts);
  if (res.is_err()) { err_out = Status::err(res.error().code, res.error().message); return true; }
  rres_out = std::move(res.value());
  FacetModel sub_m = std::move(rres_out.faceting.model);
  merged_out = prev_mesh;
  std::vector<Vec3> new_nodes;
  std::vector<std::uint32_t> remap(prev_mesh.nodes.size(), std::numeric_limits<std::uint32_t>::max());
  auto copy_kept = [&](std::uint32_t& idx) {
    if (remap[idx] == std::numeric_limits<std::uint32_t>::max()) {
      remap[idx] = static_cast<std::uint32_t>(new_nodes.size());
      new_nodes.push_back(prev_mesh.nodes[idx]);
    }
    idx = remap[idx];
  };
  for (std::size_t si = 0; si < merged_out.surfaces.size(); ++si) {
    if (comp_surf_indices.count(si)) continue;
    for (auto& t : merged_out.surfaces[si].tris) for (auto& x : t) copy_kept(x);
    for (auto& t : merged_out.surfaces[si].tri6) for (auto& x : t) copy_kept(x);
  }
  for (std::size_t vi = 0; vi < merged_out.volumes.size(); ++vi) {
    if (comp_vols.count(vi)) continue;
    for (auto& t : merged_out.volumes[vi].tets) for (auto& x : t) copy_kept(x);
    for (auto& t : merged_out.volumes[vi].tet10) for (auto& x : t) copy_kept(x);
  }
  const std::uint32_t base = static_cast<std::uint32_t>(new_nodes.size());
  new_nodes.insert(new_nodes.end(), sub_m.nodes.begin(), sub_m.nodes.end());
  for (std::size_t ssi = 0; ssi < sub_m.surfaces.size() && ssi < sub_to_orig_surf.size(); ++ssi) {
    const std::size_t si = sub_to_orig_surf[ssi];
    merged_out.surfaces[si].tris = std::move(sub_m.surfaces[ssi].tris);
    merged_out.surfaces[si].tri6 = std::move(sub_m.surfaces[ssi].tri6);
    for (auto& t : merged_out.surfaces[si].tris) for (auto& x : t) x += base;
    for (auto& t : merged_out.surfaces[si].tri6) for (auto& x : t) x += base;
  }
  for (std::size_t svi = 0; svi < sub_m.volumes.size() && svi < sub_to_orig_vol.size(); ++svi) {
    const std::size_t vi = sub_to_orig_vol[svi];
    merged_out.volumes[vi].tets = std::move(sub_m.volumes[svi].tets);
    merged_out.volumes[vi].tet10 = std::move(sub_m.volumes[svi].tet10);
    for (auto& t : merged_out.volumes[vi].tets) for (auto& x : t) x += base;
    for (auto& t : merged_out.volumes[vi].tet10) for (auto& x : t) x += base;
  }
  merged_out.nodes = std::move(new_nodes);
  sync_fem_sets_from_mesh(merged_out);
  for (auto& v : rres_out.refined_volumes) if (sub_to_orig_vid.count(v.value)) v = VolumeId{sub_to_orig_vid[v.value]};
  for (auto& s : rres_out.refined_surfaces) if (sub_to_orig_sid.count(s.value)) s = SurfaceId{sub_to_orig_sid[s.value]};
  FacetingSpec remapped = fspec;
  for (const auto& [sv, ov] : rres_out.applied_spec.per_volume) {
    if (sub_to_orig_vid.count(sv.value)) remapped.per_volume[VolumeId{sub_to_orig_vid[sv.value]}] = ov;
  }
  for (const auto& [ss, ov] : rres_out.applied_spec.per_surface) {
    if (sub_to_orig_sid.count(ss.value)) remapped.per_surface[SurfaceId{sub_to_orig_sid[ss.value]}] = ov;
  }
  for (std::size_t ri = 0; ri < remapped.regions.size() && ri < rres_out.applied_spec.regions.size(); ++ri) {
    remapped.regions[ri].max_mesh_size = rres_out.applied_spec.regions[ri].max_mesh_size;
  }
  rres_out.applied_spec = std::move(remapped);
  err_out = Status::ok();
  return true;
}

}  // namespace meshx::api::detail
