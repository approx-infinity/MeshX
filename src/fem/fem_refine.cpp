// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/fem/fem_mesh.hpp"
#include "meshx/facet/gmsh_facet.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <set>
#include <unordered_map>

namespace meshx {

std::pair<double, std::size_t> volume_tet4_scaled_jacobian(const FacetModel& mesh,
                                                           std::uint32_t vol_idx) {
  if (vol_idx >= mesh.volumes.size() || mesh.volumes[vol_idx].tets.empty()) return {1.0, 0};
  double min_sj = std::numeric_limits<double>::infinity();
  std::size_t inverted = 0;
  for (const auto& t : mesh.volumes[vol_idx].tets) {
    if (t[0] >= mesh.nodes.size() || t[1] >= mesh.nodes.size() ||
        t[2] >= mesh.nodes.size() || t[3] >= mesh.nodes.size()) continue;
    const double sj = tet4_scaled_jacobian(mesh.nodes[t[0]], mesh.nodes[t[1]], mesh.nodes[t[2]], mesh.nodes[t[3]]);
    if (sj <= 0.0) ++inverted;
    min_sj = std::min(min_sj, sj);
  }
  return {std::isfinite(min_sj) ? min_sj : 1.0, inverted};
}

std::vector<double> compute_cad_aspect_ratios(const geom::Model& model) {
  std::vector<double> cad_aspect(model.volumes().size(), 0.0);
  std::unordered_map<std::uint32_t, double> cad_area;
  for (const auto& s : model.surfaces()) {
    if (s.fwd_vol.valid()) cad_area[s.fwd_vol.value] += s.area;
    if (s.rev_vol.valid()) cad_area[s.rev_vol.value] += s.area;
  }
  for (std::size_t vi = 0; vi < model.volumes().size(); ++vi) {
    const auto& gv = model.volumes()[vi];
    const double a = cad_area[gv.id.value];
    const double thick = (a > 0.0) ? (2.0 * gv.volume / a) : 0.0;
    if (thick > 0.0) cad_aspect[vi] = gv.bbox.diagonal() / thick;
  }
  return cad_aspect;
}

void promote_fem_mesh_to_order2(FacetModel& mesh) {
  std::size_t edge_est = 0;
  for (const auto& s : mesh.surfaces) edge_est += s.tris.size() * 2;
  for (const auto& v : mesh.volumes) edge_est += v.tets.size() * 2;
  std::unordered_map<std::uint64_t, std::uint32_t> mid_map;
  mid_map.reserve(edge_est);
  mesh.nodes.reserve(mesh.nodes.size() + edge_est / 2);

  auto mid_of = [&](std::uint32_t a, std::uint32_t b) -> std::uint32_t {
    const std::uint64_t lo = std::min(a, b);
    const std::uint64_t hi = std::max(a, b);
    const std::uint64_t key = (lo << 32) | hi;
    auto [it, ins] = mid_map.emplace(key, static_cast<std::uint32_t>(mesh.nodes.size()));
    if (ins) {
      mesh.nodes.push_back((mesh.nodes[a] + mesh.nodes[b]) * 0.5);
    }
    return it->second;
  };

  for (auto& s : mesh.surfaces) {
    s.tri6.clear();
    s.tri6.reserve(s.tris.size());
    for (const auto& t : s.tris) {
      s.tri6.push_back({t[0], t[1], t[2],
                        mid_of(t[0], t[1]), mid_of(t[1], t[2]), mid_of(t[2], t[0])});
    }
  }
  for (auto& v : mesh.volumes) {
    v.tet10.clear();
    v.tet10.reserve(v.tets.size());
    for (const auto& t : v.tets) {
      // Gmsh TET10 edge order: [4]=0-1, [5]=1-2, [6]=2-0, [7]=0-3, [8]=2-3, [9]=1-3
      v.tet10.push_back({
          t[0], t[1], t[2], t[3],
          mid_of(t[0], t[1]), mid_of(t[1], t[2]), mid_of(t[2], t[0]),
          mid_of(t[0], t[3]), mid_of(t[2], t[3]), mid_of(t[1], t[3]),
      });
    }
  }
  mesh.elem_order = 2;
  sync_fem_sets_from_mesh(mesh);
}

Result<FacetingResult> generate_fem_volume_mesh(const geom::Model& model,
                                                const FacetingSpec& spec,
                                                const std::set<std::size_t>* optimize_vols) {
  const bool fast_promote = (spec.element_order == 2 && spec.fast_order2 &&
                             spec.generate_volume_tets && spec.backend == MesherBackend::Gmsh);
  FacetingSpec run_spec = spec;
  if (fast_promote) run_spec.element_order = 1;

  auto fres = facet_geom_model(model, run_spec);
  if (fres.is_err()) return fres;
  FacetingResult out = std::move(fres.value());
  bool modified = false;
  if (spec.generate_volume_tets && spec.optimize_mesh) {
    report_progress(spec.progress, 0.85, "Optimizing 3D volume blocks");
    if (optimize_fem_blocks(out.model, &model, 0.25, optimize_vols, false) > 0) {
      out.flipped_volumes += orient_volumes_outward(out.model);
      modified = true;
    }
    // Guarded linear cavity repair on non-thin blocks (0 CAD surface mutations, 0 slow projections).
    const std::vector<double> cad_aspect = compute_cad_aspect_ratios(model);
    std::set<std::size_t> bad_non_thin;
    for (std::size_t vi = 0; vi < out.model.volumes.size() && vi < model.volumes().size(); ++vi) {
      if (optimize_vols && optimize_vols->count(vi) == 0) continue;
      if (cad_aspect[vi] <= 500.0) bad_non_thin.insert(vi);
    }
    if (!bad_non_thin.empty() &&
        repair_poor_tets_cavity(out.model, &model, 0.15, &bad_non_thin) > 0) {
      optimize_fem_blocks(out.model, &model, 0.25, &bad_non_thin, false);
      modified = true;
    }
  }
  if (fast_promote) {
    report_progress(spec.progress, 0.94, "Promoting TET4 to fast straight-edged TET10");
    promote_fem_mesh_to_order2(out.model);
    modified = true;
  }
  if (modified) {
    sync_fem_sets_from_mesh(out.model);
    out.quality = compute_facet_quality(out.model);
    out.quality.total_tetrahedra = total_tetrahedra(out.model);
    out.accuracy = audit_faceting_accuracy(model, out.model);
    report_progress(spec.progress, 1.0, "FEM volume mesh complete");
  }
  return Result<FacetingResult>::ok(std::move(out));
}

Result<AutoRefineResult> auto_refine_geom_model(const geom::Model& model,
                                                const FacetingSpec& base_spec,
                                                const AutoRefineOptions& opts) {
  if (model.empty()) {
    return Result<AutoRefineResult>::err(ErrorCode::InvalidArgument,
                                         "Cannot auto-refine an empty geom::Model");
  }
  const int max_iters = std::max(1, opts.max_iters);
  const double diag = std::max(1e-6, model.bbox().diagonal());
  const double factor = std::clamp(opts.refine_factor, 0.15, 0.85);
  const double size_floor = (opts.min_size_floor > 0.0) ? opts.min_size_floor : (diag * 1e-4);
  const double defl_floor = std::max(1e-9, diag * 1e-5);

  FacetingSpec cur_spec = base_spec;
  const GmshSizingPlan init_plan = (cur_spec.backend == MesherBackend::Gmsh)
                                       ? plan_gmsh_sizing(model, cur_spec)
                                       : GmshSizingPlan{};
  double base_max_size = (cur_spec.max_mesh_size > 0.0)
                             ? cur_spec.max_mesh_size
                             : (cur_spec.backend == MesherBackend::Gmsh ? init_plan.global_max : diag * 0.15);
  double base_defl = (cur_spec.deflection > 0.0)
                         ? cur_spec.deflection
                         : std::max(model.tolerances().deflection, diag * 1e-3);

  const std::vector<double> cad_aspect = compute_cad_aspect_ratios(model);
  std::set<std::size_t> scoped_vols;
  std::set<std::size_t> scoped_surfs;
  std::set<std::uint32_t> active_region_ids(opts.target_regions.begin(), opts.target_regions.end());
  auto add_vol_id = [&](std::uint32_t vid) {
    for (std::size_t vi = 0; vi < model.volumes().size(); ++vi)
      if (model.volumes()[vi].id.value == vid) scoped_vols.insert(vi);
  };
  auto add_surf_id = [&](std::uint32_t sid, bool record_surf) {
    for (std::size_t si = 0; si < model.surfaces().size(); ++si) {
      if (model.surfaces()[si].id.value != sid) continue;
      if (record_surf) scoped_surfs.insert(si);
      add_vol_id(model.surfaces()[si].fwd_vol.value);
      add_vol_id(model.surfaces()[si].rev_vol.value);
    }
  };
  if (opts.local_mode) {
    for (const VolumeId vid : opts.target_volumes) add_vol_id(vid.value);
    for (const SurfaceId sid : opts.target_surfaces) add_surf_id(sid.value, true);
    if (active_region_ids.empty() && opts.target_volumes.empty() && opts.target_surfaces.empty()) {
      for (const auto& r : cur_spec.regions) active_region_ids.insert(r.id);
    }
    for (const auto& r : cur_spec.regions) {
      if (active_region_ids.count(r.id) == 0) continue;
      if (r.scoped_only && (!r.scope_volumes.empty() || !r.scope_surfaces.empty())) {
        for (std::uint32_t vid : r.scope_volumes) add_vol_id(vid);
        for (std::uint32_t sid : r.scope_surfaces) add_surf_id(sid, false);
      } else {
        for (std::size_t vi = 0; vi < model.volumes().size(); ++vi)
          if (refinement_region_overlaps_bbox(r, model.volumes()[vi].bbox)) scoped_vols.insert(vi);
      }
    }
  } else {
    for (const auto& v : model.volumes()) if (base_spec.per_volume.count(v.id)) add_vol_id(v.id.value);
    for (const auto& s : model.surfaces()) if (base_spec.per_surface.count(s.id)) add_surf_id(s.id.value, false);
  }
  const bool has_scoped_targets = opts.local_mode || !scoped_vols.empty();
  const int final_order = base_spec.element_order;
  const bool final_fast_order2 = base_spec.fast_order2;
  cur_spec.element_order = 1;

  AutoRefineResult out;
  std::set<VolumeId> touched_vols;
  std::set<SurfaceId> touched_surfs;

  auto evaluate_mesh = [&](const FacetModel& fm, const AccuracyReport& acc) {
    std::set<std::size_t> bad;
    out.total_open_edges = 0;
    out.min_scaled_jacobian = 1.0;
    out.inverted_tets = 0;
    for (std::size_t vi = 0; vi < fm.volumes.size(); ++vi) {
      if (opts.local_mode && scoped_vols.count(vi) == 0) continue;
      if (opts.local_mode && vi < model.volumes().size()) {
        auto bit = opts.max_elements_per_volume.find(model.volumes()[vi].id);
        if (bit != opts.max_elements_per_volume.end() && bit->second > 0 &&
            fm.volumes[vi].tets.size() >= bit->second) {
          continue;
        }
      }
      const std::size_t oe = count_volume_open_edges(fm, static_cast<std::uint32_t>(vi));
      out.total_open_edges += oe;
      if (oe > 0) bad.insert(vi);
      if (vi < acc.volumes.size() && acc.volumes[vi].rel_volume_error > opts.max_rel_volume_error) {
        bad.insert(vi);
      }
      if (cur_spec.generate_volume_tets) {
        const auto [sj, inv] = volume_tet4_scaled_jacobian(fm, static_cast<std::uint32_t>(vi));
        out.min_scaled_jacobian = std::min(out.min_scaled_jacobian, sj);
        out.inverted_tets += inv;
        const bool is_thin_shell = (vi < cad_aspect.size() && cad_aspect[vi] > 500.0);
        const bool monitor_sj = !is_thin_shell && (opts.local_mode || !has_scoped_targets || scoped_vols.count(vi) != 0);
        if (inv > 0 || (monitor_sj && sj < opts.min_scaled_jacobian)) bad.insert(vi);
      }
    }
    return bad;
  };

  auto tighten_step = [&](const FacetModel& fm, const AccuracyReport& acc,
                          const std::set<std::size_t>& bad_vol_indices) -> bool {
    bool any_tightened = false;
    double step_factor = factor;
    if (acc.max_rel_volume_error > opts.max_rel_volume_error && opts.max_rel_volume_error > 0.0) {
      step_factor = std::min(
          factor, std::max(0.25, 0.5 * opts.max_rel_volume_error / acc.max_rel_volume_error));
      const double cur_ang = (cur_spec.angular_deg > 0.0) ? cur_spec.angular_deg : 15.0;
      const double next_ang = std::max(5.0, cur_ang * 0.72);
      if (next_ang < cur_ang - 1e-6) {
        cur_spec.angular_deg = next_ang;
        any_tightened = true;
      }
    }
    if (cur_spec.generate_volume_tets && total_tetrahedra(fm) > 100000) {
      step_factor = std::max(step_factor, 0.72);
    }

    for (std::size_t vi : bad_vol_indices) {
      if (vi >= model.volumes().size()) continue;
      const VolumeId vid = model.volumes()[vi].id;
      double vol_floor = size_floor;
      if (auto bit = base_spec.per_volume.find(vid); bit != base_spec.per_volume.end() &&
          bit->second.min_mesh_size > 0.0) {
        vol_floor = std::max(vol_floor, bit->second.min_mesh_size);
      }
      double initial_vmax = base_max_size;
      if (auto tit = init_plan.thin_volume_max.find(vid.value); tit != init_plan.thin_volume_max.end()) {
        initial_vmax = std::min(initial_vmax, tit->second);
      }
      if (opts.local_mode && !active_region_ids.empty() &&
          opts.target_volumes.empty() && opts.target_surfaces.empty()) {
        for (auto& reg : cur_spec.regions) {
          if (active_region_ids.count(reg.id) == 0) continue;
          if (!refinement_region_overlaps_bbox(reg, model.volumes()[vi].bbox)) continue;
          if (reg.max_elements > 0 && vi < fm.volumes.size()) {
            std::size_t in_reg = 0;
            for (const auto& t : fm.volumes[vi].tets) {
              const Vec3 c = (fm.nodes[t[0]] + fm.nodes[t[1]] + fm.nodes[t[2]] + fm.nodes[t[3]]) * 0.25;
              if (refinement_region_contains_point(reg, c)) ++in_reg;
            }
            if (in_reg >= reg.max_elements) continue;
          }
          const double r_floor = (reg.min_mesh_size > 0.0) ? std::max(size_floor, reg.min_mesh_size) : size_floor;
          const double cur_r = (reg.max_mesh_size > 0.0) ? reg.max_mesh_size : initial_vmax;
          const double next_r = std::max(r_floor, cur_r * step_factor);
          if (next_r < cur_r - 1e-12) {
            reg.max_mesh_size = next_r;
            any_tightened = true;
          }
        }
        touched_vols.insert(vid);
        continue;
      }
      FacetingOverride& vov = cur_spec.per_volume[vid];
      const double cur_v_max = (vov.max_mesh_size > 0.0) ? vov.max_mesh_size : initial_vmax;
      const double next_v_max = std::max(vol_floor, cur_v_max * step_factor);
      if (next_v_max < cur_v_max - 1e-12) {
        vov.max_mesh_size = next_v_max;
        any_tightened = true;
      }
      if (cur_spec.generate_volume_tets && cur_spec.backend == MesherBackend::Gmsh &&
          vi < fm.volumes.size() && cur_spec.hotspots.size() < 16) {
        struct Cand { double sj; double min_edge; Vec3 center; };
        std::vector<Cand> cands;
        for (const auto& t : fm.volumes[vi].tets) {
          if (t[0] >= fm.nodes.size() || t[1] >= fm.nodes.size() ||
              t[2] >= fm.nodes.size() || t[3] >= fm.nodes.size()) continue;
          const Vec3& a = fm.nodes[t[0]], b = fm.nodes[t[1]], c = fm.nodes[t[2]], d = fm.nodes[t[3]];
          const double sj = tet4_scaled_jacobian(a, b, c, d);
          if (sj >= opts.min_scaled_jacobian) continue;
          const double me = std::min({length(b - a), length(c - a), length(d - a),
                                      length(c - b), length(d - b), length(d - c)});
          cands.push_back({sj, me, (a + b + c + d) * 0.25});
        }
        std::sort(cands.begin(), cands.end(), [](const Cand& x, const Cand& y) { return x.sj < y.sj; });
        const double h_rad = std::clamp(cur_v_max * 0.55, vol_floor * 3.0, diag * 0.05);
        int added_hs = 0;
        for (const auto& cd : cands) {
          if (added_hs >= 4 || cur_spec.hotspots.size() >= 16) break;
          bool near = false;
          for (const auto& ex : cur_spec.hotspots) {
            if (length(ex.center - cd.center) < h_rad * 0.9) { near = true; break; }
          }
          if (near) continue;
          const double h_sz = std::max(vol_floor, std::min(next_v_max, std::max(vol_floor, cd.min_edge) * step_factor));
          cur_spec.hotspots.push_back(LocalMeshHotspot{cd.center, h_rad, h_sz});
          any_tightened = true;
          ++added_hs;
        }
      }
      const double cur_v_def = (vov.deflection > 0.0) ? vov.deflection : base_defl;
      const double next_v_def = std::max(defl_floor, cur_v_def * step_factor);
      if (next_v_def < cur_v_def - 1e-12) {
        vov.deflection = next_v_def;
        any_tightened = true;
      }
      touched_vols.insert(vid);

      if (opts.local_mode && !scoped_surfs.empty()) {
        for (std::size_t si : scoped_surfs) {
          if (si >= model.surfaces().size() || si >= fm.surfaces.size()) continue;
          const SurfaceId sid = model.surfaces()[si].id;
          auto sit = opts.max_elements_per_surface.find(sid);
          if (sit != opts.max_elements_per_surface.end() && sit->second > 0 &&
              fm.surfaces[si].tris.size() >= sit->second) {
            continue;
          }
          FacetingOverride& sov = cur_spec.per_surface[sid];
          const double cur_s = (sov.max_mesh_size > 0.0) ? sov.max_mesh_size : cur_v_max;
          const double next_s = std::max(vol_floor, cur_s * step_factor);
          if (next_s < cur_s - 1e-12) {
            sov.max_mesh_size = next_s;
            any_tightened = true;
          }
          touched_surfs.insert(sid);
        }
      }
      if (vi < fm.volumes.size()) {
        for (std::uint32_t si : fm.volumes[vi].surf_indices) {
          if (si >= model.surfaces().size()) continue;
          const SurfaceId sid = model.surfaces()[si].id;
          // In Gmsh mode, per_volume already restricts the volume's boundary surfaces
          // and curves directly; skip redundant Surface In BoundingBox fields.
          if (cur_spec.backend == MesherBackend::Occt) {
            FacetingOverride& sov = cur_spec.per_surface[sid];
            const double cur_s_max = (sov.max_mesh_size > 0.0) ? sov.max_mesh_size : cur_v_max;
            const double next_s_max = std::max(size_floor, cur_s_max * step_factor);
            if (next_s_max < cur_s_max - 1e-12) {
              sov.max_mesh_size = next_s_max;
              any_tightened = true;
            }
            const double cur_s_def = (sov.deflection > 0.0) ? sov.deflection : cur_v_def;
            const double next_s_def = std::max(defl_floor, cur_s_def * step_factor);
            if (next_s_def < cur_s_def - 1e-12) {
              sov.deflection = next_s_def;
              any_tightened = true;
            }
          }
          touched_surfs.insert(sid);
        }
      }
    }

    if (cur_spec.backend == MesherBackend::Occt) {
      double min_d = base_defl;
      for (const auto& [_, ov] : cur_spec.per_volume) {
        if (ov.deflection > 0.0) min_d = std::min(min_d, ov.deflection);
      }
      cur_spec.deflection = min_d;
    }
    return any_tightened;
  };

  bool skip_to_converged = false;
  if (opts.initial_mesh != nullptr &&
      opts.initial_mesh->volumes.size() == model.volumes().size() &&
      !opts.initial_mesh->volumes.empty() &&
      (!cur_spec.generate_volume_tets || total_tetrahedra(*opts.initial_mesh) > 0)) {
    report_progress(cur_spec.progress, 0.05, "Running adaptive conformal repair");
    auto accept_mesh = [&](FacetModel m, const AccuracyReport& a, int iters) {
      out.faceting.model = std::move(m);
      out.faceting.accuracy = a;
      out.faceting.quality = compute_facet_quality(out.faceting.model);
      out.faceting.quality.total_tetrahedra = total_tetrahedra(out.faceting.model);
      out.converged = true; out.iterations_run = iters; skip_to_converged = true;
    };
    const AccuracyReport acc0 = audit_faceting_accuracy(model, *opts.initial_mesh);
    std::set<std::size_t> bad = evaluate_mesh(*opts.initial_mesh, acc0);
    if (bad.empty()) {
      accept_mesh(*opts.initial_mesh, acc0, 0);
    } else if (cur_spec.generate_volume_tets && out.total_open_edges == 0) {
      FacetModel opt_m = *opts.initial_mesh;
      if (opt_m.elem_order == 2) {
        for (auto& s : opt_m.surfaces) s.tri6.clear();
        for (auto& v : opt_m.volumes) v.tet10.clear();
        opt_m.elem_order = 1;
      }
      for (std::size_t vi : bad) if (vi < model.volumes().size()) touched_vols.insert(model.volumes()[vi].id);
      if (cur_spec.optimize_mesh) {
        optimize_fem_blocks(opt_m, &model, std::max(0.20, opts.min_scaled_jacobian + 0.05), &bad, true);
      }
      AccuracyReport acc_c = audit_faceting_accuracy(model, opt_m);
      bad = evaluate_mesh(opt_m, acc_c);
      for (int p = 0; p < 2 && !bad.empty(); ++p) {
        if (adaptive_conformal_refine_fem(opt_m, &model, bad, opts) == 0) break;
        acc_c = audit_faceting_accuracy(model, opt_m);
        bad = evaluate_mesh(opt_m, acc_c);
        if (bad.empty() && out.total_open_edges == 0 && out.inverted_tets == 0) break;
      }
      if (bad.empty() && out.total_open_edges == 0 && out.inverted_tets == 0) {
        accept_mesh(std::move(opt_m), acc_c, 1);
      } else {
        tighten_step(opt_m, acc_c, bad);
      }
    } else {
      tighten_step(*opts.initial_mesh, acc0, bad);
    }
  }

  for (int iter = 0; !skip_to_converged && iter < max_iters; ++iter) {
    if (cur_spec.cancel.is_cancelled()) {
      return Result<AutoRefineResult>::err(ErrorCode::Cancelled, "Auto-refine cancelled");
    }
    auto fres = generate_fem_volume_mesh(model, cur_spec, opts.local_mode ? &scoped_vols : nullptr);
    if (fres.is_err()) {
      if (iter > 0 && !out.faceting.model.volumes.empty()) break;
      return Result<AutoRefineResult>::err(fres.error().code, fres.error().message);
    }
    out.faceting = std::move(fres.value());
    out.iterations_run = iter + 1;
    std::set<std::size_t> bad_vol_indices = evaluate_mesh(out.faceting.model, out.faceting.accuracy);
    if (bad_vol_indices.empty()) {
      out.converged = true;
      break;
    }
    bool explicit_region_pass = opts.local_mode && !active_region_ids.empty() &&
                                opts.target_volumes.empty() && opts.target_surfaces.empty();
    if (explicit_region_pass) {
      for (const auto& r : cur_spec.regions) {
        if (active_region_ids.count(r.id) != 0 && r.max_mesh_size <= 0.0 && r.min_mesh_size <= 0.0) {
          explicit_region_pass = false;
          break;
        }
      }
    }
    if (explicit_region_pass && out.total_open_edges == 0 && out.inverted_tets == 0) {
      out.converged = true;
      break;
    }
    if (cur_spec.generate_volume_tets && out.total_open_edges == 0 && out.inverted_tets == 0 &&
        opts.max_total_elements > 0 &&
        out.faceting.quality.total_tetrahedra >= opts.max_total_elements) {
      break;
    }
    if (!tighten_step(out.faceting.model, out.faceting.accuracy, bad_vol_indices)) break;
  }

  if (final_order == 2 && !out.faceting.model.volumes.empty()) {
    cur_spec.element_order = 2;
    if (final_fast_order2) {
      if (out.faceting.model.elem_order != 2) {
        promote_fem_mesh_to_order2(out.faceting.model);
        out.faceting.quality = compute_facet_quality(out.faceting.model);
        out.faceting.quality.total_tetrahedra = total_tetrahedra(out.faceting.model);
      }
    } else if (out.faceting.model.elem_order != 2) {
      auto o2 = generate_fem_volume_mesh(model, cur_spec, opts.local_mode ? &scoped_vols : nullptr);
      if (o2.is_ok()) out.faceting = std::move(o2.value());
    }
  }

  if (!out.faceting.model.volumes.empty()) {
    out.faceting.quality.total_tetrahedra = total_tetrahedra(out.faceting.model);
  }
  out.applied_spec = std::move(cur_spec);
  out.refined_volumes.assign(touched_vols.begin(), touched_vols.end());
  out.refined_surfaces.assign(touched_surfs.begin(), touched_surfs.end());
  return Result<AutoRefineResult>::ok(std::move(out));
}

}  // namespace meshx
