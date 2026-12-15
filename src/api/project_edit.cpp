// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/api/project.hpp"
#include "meshx/api/project_impl.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <unordered_set>
#include <utility>
#include <vector>

namespace meshx::api {
namespace {

void mark_used_nodes(const FacetModel& mesh, std::vector<std::uint8_t>& used) {
  for (const auto& s : mesh.surfaces) {
    for (const auto& t : s.tris) {
      for (std::uint32_t idx : t) {
        if (idx < used.size()) used[idx] = 1;
      }
    }
    for (const auto& t : s.tri6) {
      for (std::uint32_t idx : t) {
        if (idx < used.size()) used[idx] = 1;
      }
    }
  }
  for (const auto& v : mesh.volumes) {
    for (const auto& tet : v.tets) {
      for (std::uint32_t idx : tet) {
        if (idx < used.size()) used[idx] = 1;
      }
    }
    for (const auto& tet : v.tet10) {
      for (std::uint32_t idx : tet) {
        if (idx < used.size()) used[idx] = 1;
      }
    }
  }
}

void compact_unused_nodes(FacetModel& mesh, std::vector<NodesetDef>& ext_nodesets) {
  std::vector<std::uint8_t> used(mesh.nodes.size(), 0);
  mark_used_nodes(mesh, used);

  std::vector<std::int32_t> remap(mesh.nodes.size(), -1);
  std::vector<Vec3> new_nodes;
  new_nodes.reserve(mesh.nodes.size());
  for (std::size_t i = 0; i < mesh.nodes.size(); ++i) {
    if (used[i]) {
      remap[i] = static_cast<std::int32_t>(new_nodes.size());
      new_nodes.push_back(mesh.nodes[i]);
    }
  }
  if (new_nodes.size() == mesh.nodes.size()) return;
  mesh.nodes = std::move(new_nodes);

  auto remap_idx = [&](std::uint32_t& idx) {
    if (idx < remap.size() && remap[idx] >= 0) {
      idx = static_cast<std::uint32_t>(remap[idx]);
    }
  };
  for (auto& s : mesh.surfaces) {
    for (auto& t : s.tris) {
      for (std::uint32_t& i : t) remap_idx(i);
    }
    for (auto& t : s.tri6) {
      for (std::uint32_t& i : t) remap_idx(i);
    }
  }
  for (auto& v : mesh.volumes) {
    for (auto& tet : v.tets) {
      for (std::uint32_t& i : tet) remap_idx(i);
    }
    for (auto& tet : v.tet10) {
      for (std::uint32_t& i : tet) remap_idx(i);
    }
  }
  auto prune_ns = [&](std::vector<NodesetDef>& list) {
    for (auto& ns : list) {
      std::vector<std::uint32_t> kept;
      kept.reserve(ns.node_indices.size());
      for (std::uint32_t idx : ns.node_indices) {
        if (idx < remap.size() && remap[idx] >= 0) {
          kept.push_back(static_cast<std::uint32_t>(remap[idx]));
        }
      }
      ns.node_indices = std::move(kept);
    }
    list.erase(std::remove_if(list.begin(), list.end(),
                              [](const NodesetDef& n) { return n.node_indices.empty(); }),
               list.end());
  };
  prune_ns(mesh.nodesets);
  prune_ns(ext_nodesets);
}

std::size_t prune_facet_volumes(FacetModel& mesh,
                                const std::set<std::uint32_t>& drop_ids,
                                std::vector<NodesetDef>& ext_nodesets) {
  const std::size_t old_v_count = mesh.volumes.size();
  std::vector<std::int32_t> old_to_new_vol(old_v_count, -1);
  std::vector<FacetVolume> kept_vols;
  kept_vols.reserve(old_v_count);

  std::size_t removed = 0;
  for (std::size_t vi = 0; vi < old_v_count; ++vi) {
    if (drop_ids.count(mesh.volumes[vi].global_id) != 0) {
      ++removed;
      continue;
    }
    old_to_new_vol[vi] = static_cast<std::int32_t>(kept_vols.size());
    kept_vols.push_back(std::move(mesh.volumes[vi]));
  }
  if (removed == 0) return 0;
  if (kept_vols.empty()) {
    mesh = FacetModel{};
    return removed;
  }

  auto map_vol = [&](std::int32_t vi) -> std::int32_t {
    if (vi < 0 || static_cast<std::size_t>(vi) >= old_v_count) return -1;
    return old_to_new_vol[static_cast<std::size_t>(vi)];
  };

  std::vector<std::int32_t> old_to_new_surf(mesh.surfaces.size(), -1);
  std::vector<FacetSurface> kept_surfs;
  kept_surfs.reserve(mesh.surfaces.size());
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    FacetSurface s = std::move(mesh.surfaces[si]);
    s.fwd_vol = map_vol(s.fwd_vol);
    s.rev_vol = map_vol(s.rev_vol);
    if (s.fwd_vol < 0 && s.rev_vol < 0) continue;
    old_to_new_surf[si] = static_cast<std::int32_t>(kept_surfs.size());
    kept_surfs.push_back(std::move(s));
  }

  for (auto& v : kept_vols) {
    std::vector<std::uint32_t> kept_sidx;
    kept_sidx.reserve(v.surf_indices.size());
    for (std::uint32_t si : v.surf_indices) {
      if (si < old_to_new_surf.size() && old_to_new_surf[si] >= 0) {
        kept_sidx.push_back(static_cast<std::uint32_t>(old_to_new_surf[si]));
      }
    }
    v.surf_indices = std::move(kept_sidx);
  }

  mesh.volumes = std::move(kept_vols);
  mesh.surfaces = std::move(kept_surfs);
  compact_unused_nodes(mesh, ext_nodesets);
  return removed;
}

std::map<std::uint32_t, std::uint32_t> match_old_surfs_to_new(
    const std::vector<geom::SurfaceInfo>& old_surfs,
    const std::vector<geom::SurfaceInfo>& new_surfs,
    const std::set<std::uint32_t>& drop_vols) {
  std::map<std::uint32_t, std::uint32_t> remap;
  std::vector<bool> used(new_surfs.size(), false);
  for (const auto& os : old_surfs) {
    const std::uint32_t f = drop_vols.count(os.fwd_vol.value) ? 0 : os.fwd_vol.value;
    const std::uint32_t r = drop_vols.count(os.rev_vol.value) ? 0 : os.rev_vol.value;
    if (f == 0 && r == 0) continue;
    std::size_t best_idx = new_surfs.size();
    double best_err = 1e30;
    for (std::size_t i = 0; i < new_surfs.size(); ++i) {
      if (used[i]) continue;
      const auto& ns = new_surfs[i];
      const bool same_pair = (ns.fwd_vol.value == f && ns.rev_vol.value == r) ||
                             (ns.fwd_vol.value == r && ns.rev_vol.value == f);
      if (!same_pair) continue;
      const double err = length(ns.bbox.lo - os.bbox.lo) + length(ns.bbox.hi - os.bbox.hi) +
                         std::abs(ns.area - os.area);
      if (err < best_err) {
        best_err = err;
        best_idx = i;
      }
    }
    if (best_idx < new_surfs.size()) {
      used[best_idx] = true;
      remap[os.id.value] = new_surfs[best_idx].id.value;
    }
  }
  return remap;
}

template <typename MapT>
void erase_keys(MapT& m, const std::set<std::uint32_t>& drop) {
  for (std::uint32_t id : drop) m.erase(id);
}

template <typename MapT>
void remap_and_prune_surf_map(MapT& m, const std::map<std::uint32_t, std::uint32_t>& surf_remap) {
  MapT updated;
  for (const auto& [old_id, val] : m) {
    auto it = surf_remap.find(old_id);
    if (it != surf_remap.end()) updated[it->second] = val;
  }
  m = std::move(updated);
}

void remap_and_prune_surface_sets(ProjectImplData& d,
                                  const std::map<std::uint32_t, std::uint32_t>& surf_remap) {
  auto remap_ids = [&](std::vector<std::uint32_t>& sids) {
    std::vector<std::uint32_t> out;
    out.reserve(sids.size());
    for (std::uint32_t id : sids) {
      auto it = surf_remap.find(id);
      if (it != surf_remap.end()) out.push_back(it->second);
    }
    sids = std::move(out);
  };
  for (auto& ss : d.fem_sidesets) remap_ids(ss.surface_ids);
  d.fem_sidesets.erase(
      std::remove_if(d.fem_sidesets.begin(), d.fem_sidesets.end(),
                     [](const SidesetDef& s) { return s.surface_ids.empty(); }),
      d.fem_sidesets.end());

  for (auto it = d.fem_nodeset_rules.begin(); it != d.fem_nodeset_rules.end();) {
    if (!it->surface_ids.empty()) {
      remap_ids(it->surface_ids);
      if (it->surface_ids.empty()) {
        it = d.fem_nodeset_rules.erase(it);
        continue;
      }
    }
    ++it;
  }
}

}  // namespace

std::size_t Project::delete_volumes(const std::vector<std::uint32_t>& volume_ids) {
  std::set<std::uint32_t> drop;
  for (std::uint32_t id : volume_ids) {
    if (id != 0) drop.insert(id);
  }
  if (drop.empty()) return 0;

  std::size_t geom_removed = 0;
  std::map<std::uint32_t, std::uint32_t> surf_remap;
  const bool had_geom = !impl_->geom_model.empty();
  if (had_geom) {
    const auto old_surfs = impl_->geom_model.surfaces();
    std::vector<VolumeId> vids;
    vids.reserve(drop.size());
    for (std::uint32_t id : drop) vids.push_back(VolumeId{id});
    geom_removed = impl_->geom_model.remove_volumes(vids);
    if (geom_removed > 0 && !impl_->geom_model.empty()) {
      surf_remap = match_old_surfs_to_new(old_surfs, impl_->geom_model.surfaces(), drop);
    }
  }

  std::size_t mesh_removed = 0;
  if (impl_->dagmc_model.has_value()) {
    FacetModel pruned = impl_->dagmc_model->mesh;
    mesh_removed = prune_facet_volumes(pruned, drop, impl_->fem_nodesets);
    if (mesh_removed > 0) {
      if (pruned.volumes.empty()) {
        impl_->dagmc_model.reset();
      } else {
        if (!had_geom) {
          for (const auto& s : pruned.surfaces) surf_remap[s.global_id] = s.global_id;
        } else {
          for (auto& s : pruned.surfaces) {
            auto it = surf_remap.find(s.global_id);
            if (it != surf_remap.end()) s.global_id = it->second;
          }
        }
        for (auto& ss : pruned.sidesets) {
          std::vector<std::uint32_t> out;
          for (std::uint32_t id : ss.surface_ids) {
            auto it = surf_remap.find(id);
            if (it != surf_remap.end()) out.push_back(it->second);
          }
          ss.surface_ids = std::move(out);
        }
        pruned.sidesets.erase(
            std::remove_if(pruned.sidesets.begin(), pruned.sidesets.end(),
                           [](const SidesetDef& s) { return s.surface_ids.empty(); }),
            pruned.sidesets.end());
        impl_->dagmc_model = make_dagmc_model(std::move(pruned), impl_->dagmc_model->provenance);
      }
    }
  }

  const std::size_t removed = std::max(geom_removed, mesh_removed);
  if (removed == 0) return 0;

  erase_keys(impl_->vol_mesh_sizes, drop);
  erase_keys(impl_->vol_max_elements, drop);
  for (std::uint32_t id : drop) impl_->pending_local_vols.erase(id);
  erase_keys(impl_->refined_vol_sizes, drop);
  erase_keys(impl_->vol_block_overrides, drop);
  for (auto& reg : impl_->refinement_regions) {
    reg.scope_volumes.erase(
        std::remove_if(reg.scope_volumes.begin(), reg.scope_volumes.end(),
                       [&](std::uint32_t id) { return drop.count(id) != 0; }),
        reg.scope_volumes.end());
  }

  remap_and_prune_surf_map(impl_->surf_mesh_sizes, surf_remap);
  remap_and_prune_surf_map(impl_->surf_max_elements, surf_remap);
  remap_and_prune_surf_map(impl_->refined_surf_sizes, surf_remap);
  std::set<std::uint32_t> new_pending_surfs;
  for (std::uint32_t sid : impl_->pending_local_surfs) {
    auto it = surf_remap.find(sid);
    if (it != surf_remap.end()) new_pending_surfs.insert(it->second);
  }
  impl_->pending_local_surfs = std::move(new_pending_surfs);
  for (auto& reg : impl_->refinement_regions) {
    std::vector<std::uint32_t> mapped;
    mapped.reserve(reg.scope_surfaces.size());
    for (std::uint32_t sid : reg.scope_surfaces) {
      auto it = surf_remap.find(sid);
      if (it != surf_remap.end()) mapped.push_back(it->second);
    }
    reg.scope_surfaces = std::move(mapped);
  }
  remap_and_prune_surface_sets(*impl_, surf_remap);

  if (!impl_->dagmc_model.has_value() && impl_->geom_model.empty()) {
    impl_->fem_nodesets.clear();
  }
  impl_->reset_verification();
  return removed;
}

std::shared_ptr<const void> Project::capture_checkpoint() const {
  return std::make_shared<Project::Impl>(*impl_);
}

bool Project::restore_checkpoint(const std::shared_ptr<const void>& checkpoint) {
  if (!checkpoint) return false;
  const auto snap = std::static_pointer_cast<const Project::Impl>(checkpoint);
  *impl_ = *snap;
  return true;
}

}  // namespace meshx::api
