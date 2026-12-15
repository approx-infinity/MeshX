// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/geom/imprint.hpp"
#include "meshx/geom/imprint_internal.hpp"

#include <BOPAlgo_Builder.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepTools_History.hxx>
#include <BRep_Builder.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS_Compound.hxx>

#include <algorithm>
#include <map>
#include <numeric>
#include <unordered_map>
#include <utility>
#include <vector>

#include "meshx/geom/progress_bridge.hpp"
#include "meshx/geom/shape_bvh.hpp"

namespace meshx::geom {
namespace {

std::size_t count_non_manifold_faces(const TopoDS_Shape& shape) {
  TopTools_IndexedDataMapOfShapeListOfShape face_to_solids;
  TopExp::MapShapesAndAncestors(shape, TopAbs_FACE, TopAbs_SOLID, face_to_solids);
  std::size_t bad = 0;
  for (int i = 1; i <= face_to_solids.Extent(); ++i) {
    if (face_to_solids(i).Extent() > 2) ++bad;
  }
  return bad;
}

struct FuseOutput {
  TopoDS_Shape fused;
  Handle(BRepTools_History) history;
  double used_fuzzy = 0.0;
};

Result<FuseOutput> run_general_fuse_subset(const std::vector<TopoDS_Shape>& solids_in,
                                           double base_fuzzy,
                                           const ImprintOptions& opts) {
  TopTools_ListOfShape args;
  for (const TopoDS_Shape& s : solids_in) args.Append(s);

  const double ladder[] = {
      base_fuzzy, std::max(base_fuzzy, 1e-7), std::max(base_fuzzy, 1e-6),
      std::max(base_fuzzy, 1e-5), std::max(base_fuzzy, 1e-4),
  };

  for (double fz : ladder) {
    if (opts.cancel.is_cancelled()) {
      return Result<FuseOutput>::err(ErrorCode::Cancelled, "Imprint cancelled");
    }
    BOPAlgo_Builder bop;
    bop.SetArguments(args);
    bop.SetFuzzyValue(fz);
    bop.SetRunParallel(opts.parallel ? Standard_True : Standard_False);
    bop.SetNonDestructive(Standard_True);
    bop.SetGlue(BOPAlgo_GlueOff);

    Handle(OcctProgressBridge) bridge = new OcctProgressBridge(opts.progress, opts.cancel);
    bop.Perform(bridge->Start());
    if (!bop.HasErrors() && !bop.Shape().IsNull()) {
      return Result<FuseOutput>::ok(FuseOutput{bop.Shape(), bop.History(), fz});
    }
  }
  return Result<FuseOutput>::err(ErrorCode::ImprintError,
                                 "OCCT general fuse failed across all fuzzy tolerances");
}

std::vector<OverlapIssue> extract_overlaps_from_fuse_subset(
    const std::vector<TopoDS_Shape>& old_solids,
    const std::vector<VolumeId>& old_ids,
    const TopoDS_Shape& fused,
    const Handle(BRepTools_History)& history,
    bool& incomplete,
    double min_overlap_vol = 1e-9) {
  incomplete = false;
  TopTools_IndexedMapOfShape new_solids;
  TopExp::MapShapes(fused, TopAbs_SOLID, new_solids);
  if (new_solids.Extent() == 0) {
    incomplete = true;
    return {};
  }

  std::vector<std::vector<std::size_t>> owners(static_cast<std::size_t>(new_solids.Extent()));
  for (std::size_t old_i = 0; old_i < old_solids.size(); ++old_i) {
    const TopoDS_Shape& old_solid = old_solids[old_i];
    if (!history.IsNull() && history->IsRemoved(old_solid)) {
      incomplete = true;
      continue;
    }
    bool mapped = false;
    if (!history.IsNull()) {
      for (TopTools_ListOfShape::Iterator it(history->Modified(old_solid)); it.More(); it.Next()) {
        const int ni = new_solids.FindIndex(it.Value());
        if (ni > 0) {
          owners[static_cast<std::size_t>(ni - 1)].push_back(old_i);
          mapped = true;
        }
      }
    }
    if (!mapped) {
      const int ni = new_solids.FindIndex(old_solid);
      if (ni > 0) {
        owners[static_cast<std::size_t>(ni - 1)].push_back(old_i);
        mapped = true;
      }
    }
    if (!mapped) incomplete = true;
  }

  std::map<std::pair<std::size_t, std::size_t>, double> pair_vols;
  for (int ni = 1; ni <= new_solids.Extent(); ++ni) {
    auto& own = owners[static_cast<std::size_t>(ni - 1)];
    if (own.size() < 2) continue;
    std::sort(own.begin(), own.end());
    own.erase(std::unique(own.begin(), own.end()), own.end());
    if (own.size() < 2) continue;
    const double cell_vol = detail::solid_volume(new_solids(ni));
    if (cell_vol <= min_overlap_vol) continue;
    for (std::size_t a = 0; a < own.size(); ++a) {
      for (std::size_t b = a + 1; b < own.size(); ++b) pair_vols[{own[a], own[b]}] += cell_vol;
    }
  }

  std::vector<OverlapIssue> out;
  out.reserve(pair_vols.size());
  for (const auto& [pair_idx, ov] : pair_vols) {
    if (ov > min_overlap_vol) {
      out.push_back(OverlapIssue{old_ids[pair_idx.first], old_ids[pair_idx.second], ov});
    }
  }
  return out;
}

std::vector<std::vector<std::size_t>> compute_solid_components(
    const Model& model, double proximity_tol) {
  const std::size_t n = model.volumes().size();
  std::vector<std::size_t> parent(n);
  std::iota(parent.begin(), parent.end(), 0);
  auto find_root = [&](std::size_t x) {
    while (parent[x] != x) {
      parent[x] = parent[parent[x]];
      x = parent[x];
    }
    return x;
  };
  for (const auto& [ia, ib] : find_candidate_solid_pairs(model, proximity_tol, true)) {
    const std::size_t ra = find_root(ia);
    const std::size_t rb = find_root(ib);
    if (ra != rb) parent[rb] = ra;
  }
  std::unordered_map<std::size_t, std::size_t> group_slot;
  std::vector<std::vector<std::size_t>> comps;
  for (std::size_t i = 0; i < n; ++i) {
    const std::size_t r = find_root(i);
    auto [it, inserted] = group_slot.emplace(r, comps.size());
    if (inserted) comps.emplace_back();
    comps[it->second].push_back(i);
  }
  return comps;
}

void compose_component_history(const std::vector<TopoDS_Shape>& orig_solids,
                               const Handle(BRepTools_History)& cut_hist,
                               const Handle(BRepTools_History)& fuse_hist,
                               const Handle(BRepTools_History)& dst_hist) {
  for (const TopoDS_Shape& os : orig_solids) {
    if (!cut_hist.IsNull() && cut_hist->IsRemoved(os)) {
      dst_hist->Remove(os);
      continue;
    }
    if (cut_hist.IsNull() || cut_hist->Modified(os).IsEmpty()) {
      if (!fuse_hist.IsNull() && fuse_hist->IsRemoved(os)) {
        dst_hist->Remove(os);
      } else if (!fuse_hist.IsNull()) {
        for (TopTools_ListOfShape::Iterator it(fuse_hist->Modified(os)); it.More(); it.Next()) {
          dst_hist->AddModified(os, it.Value());
        }
      }
      continue;
    }
    for (TopTools_ListOfShape::Iterator cit(cut_hist->Modified(os)); cit.More(); cit.Next()) {
      if (!fuse_hist.IsNull() && fuse_hist->IsRemoved(cit.Value())) continue;
      if (!fuse_hist.IsNull() && !fuse_hist->Modified(cit.Value()).IsEmpty()) {
        for (TopTools_ListOfShape::Iterator it(fuse_hist->Modified(cit.Value()));
             it.More(); it.Next()) {
          dst_hist->AddModified(os, it.Value());
        }
      } else {
        dst_hist->AddModified(os, cit.Value());
      }
    }
  }
}

}  // namespace

Result<ImprintReport> imprint_and_merge(Model& model, const ImprintOptions& opts) {
  if (model.empty()) {
    return Result<ImprintReport>::err(ErrorCode::InvalidArgument, "Cannot imprint an empty Model");
  }
  if (opts.cancel.is_cancelled()) {
    return Result<ImprintReport>::err(ErrorCode::Cancelled, "Imprint cancelled");
  }

  ImprintReport report;
  report.volumes_in = model.volumes().size();
  const double base_fuzzy = (opts.fuzzy > 0.0) ? opts.fuzzy : model.tolerances().fuzzy;
  if (model.volumes().size() < 2) {
    report.volumes_out = model.volumes().size();
    report.fuzzy_used = base_fuzzy;
    return Result<ImprintReport>::ok(std::move(report));
  }
  if (opts.interfaces == InterfaceMode::SplitContact) {
    return detail::run_split_contact(model, opts, base_fuzzy, std::move(report));
  }

  const double comp_tol = std::max({base_fuzzy, opts.gap_tol, 1e-3});
  const auto comps = compute_solid_components(model, comp_tol);
  const auto& vols = model.volumes();

  BRep_Builder builder;
  TopoDS_Compound fused_comp;
  builder.MakeCompound(fused_comp);
  Handle(BRepTools_History) combined_hist = new BRepTools_History();
  double max_used_fuzzy = base_fuzzy;

  for (std::size_t ci = 0; ci < comps.size(); ++ci) {
    const auto& comp = comps[ci];
    if (comp.size() == 1) {
      builder.Add(fused_comp, model.solid_shape(vols[comp[0]].id));
      continue;
    }

    report_progress(opts.progress, 0.2 + 0.65 * (static_cast<double>(ci) / comps.size()),
                    "Running component general fuse");
    std::vector<TopoDS_Shape> comp_solids;
    std::vector<VolumeId> comp_ids;
    comp_solids.reserve(comp.size());
    comp_ids.reserve(comp.size());
    for (std::size_t idx : comp) {
      comp_solids.push_back(model.solid_shape(vols[idx].id));
      comp_ids.push_back(vols[idx].id);
    }

    auto find_subset_overlaps = [&]() {
      std::vector<OverlapIssue> found;
      for (std::size_t a = 0; a < comp_solids.size(); ++a) {
        for (std::size_t b = a + 1; b < comp_solids.size(); ++b) {
          BRepAlgoAPI_Common common(comp_solids[a], comp_solids[b]);
          common.SetRunParallel(Standard_True);
          common.Build();
          if (!common.IsDone()) continue;
          const double v = detail::solid_volume(common.Shape());
          if (v > 1e-9) found.push_back(OverlapIssue{comp_ids[a], comp_ids[b], v});
        }
      }
      return found;
    };

    Handle(BRepTools_History) cut_hist;
    auto fuse_res = run_general_fuse_subset(comp_solids, base_fuzzy, opts);
    std::vector<OverlapIssue> comp_ov;
    if (fuse_res.is_err()) {
      if (opts.overlaps != OverlapPolicy::Priority) {
        return Result<ImprintReport>::err(fuse_res.error().code, fuse_res.error().message);
      }
      comp_ov = find_subset_overlaps();
      if (comp_ov.empty()) {
        return Result<ImprintReport>::err(fuse_res.error().code, fuse_res.error().message);
      }
    } else if (opts.overlaps == OverlapPolicy::Error || opts.overlaps == OverlapPolicy::Priority) {
      bool incomplete = false;
      comp_ov = extract_overlaps_from_fuse_subset(
          comp_solids, comp_ids, fuse_res.value().fused, fuse_res.value().history, incomplete);
      if (incomplete && comp_ov.empty()) comp_ov = find_subset_overlaps();
      if (!comp_ov.empty() && opts.overlaps == OverlapPolicy::Error) {
        return Result<ImprintReport>::err(
            ErrorCode::ImprintError,
            "Detected " + std::to_string(comp_ov.size()) +
                " overlapping volume pair(s); resolve overlaps or choose priority/split policy",
            comp_ov.front().vol_a.value);
      }
    }

    if (!comp_ov.empty() && opts.overlaps == OverlapPolicy::Priority) {
      report.overlaps.insert(report.overlaps.end(), comp_ov.begin(), comp_ov.end());
      cut_hist = new BRepTools_History();
      std::vector<TopoDS_Shape> cut_solids;
      Status cst = detail::cut_overlaps_on_shapes(
          comp_solids, comp_ids, comp_ov, base_fuzzy, cut_solids, cut_hist);
      if (cst.is_err()) return Result<ImprintReport>::err(cst.error().code, cst.error().message);
      fuse_res = run_general_fuse_subset(cut_solids, base_fuzzy, opts);
      if (fuse_res.is_err()) {
        return Result<ImprintReport>::err(fuse_res.error().code, fuse_res.error().message);
      }
    }

    max_used_fuzzy = std::max(max_used_fuzzy, fuse_res.value().used_fuzzy);
    const std::size_t bad = count_non_manifold_faces(fuse_res.value().fused);
    if (bad > 0) {
      report.non_manifold_surfaces += bad;
      return Result<ImprintReport>::err(
          ErrorCode::ImprintError,
          "General fuse produced " + std::to_string(bad) +
              " non-manifold surface(s) owned by > 2 volumes");
    }

    for (TopExp_Explorer exp(fuse_res.value().fused, TopAbs_SOLID); exp.More(); exp.Next()) {
      builder.Add(fused_comp, exp.Current());
    }
    compose_component_history(comp_solids, cut_hist, fuse_res.value().history, combined_hist);
  }

  Status ast = model.apply_operation(fused_comp, combined_hist);
  if (ast.is_err()) return Result<ImprintReport>::err(ast.error().code, ast.error().message);

  report.volumes_out = model.volumes().size();
  report.fuzzy_used = max_used_fuzzy;
  for (const SurfaceInfo& s : model.surfaces()) {
    if (s.fwd_vol.valid() && s.rev_vol.valid()) ++report.shared_surfaces;
  }

  report_progress(opts.progress, 0.9, "Checking near-miss gaps");
  report.near_miss_gaps = detect_near_miss_gaps(model, opts.gap_tol);
  report_progress(opts.progress, 1.0, "Imprint & merge complete");
  return Result<ImprintReport>::ok(std::move(report));
}

}  // namespace meshx::geom
