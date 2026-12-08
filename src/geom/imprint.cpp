// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/geom/imprint.hpp"

#include <BOPAlgo_Builder.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <BRepTools_History.hxx>
#include <BRep_Builder.hxx>
#include <GProp_GProps.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS_Compound.hxx>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

#include "meshx/core/bvh.hpp"
#include "meshx/geom/progress_bridge.hpp"

namespace meshx::geom {
namespace {

double solid_volume(const TopoDS_Shape& shape) {
  if (shape.IsNull()) {
    return 0.0;
  }
  double total = 0.0;
  for (TopExp_Explorer exp(shape, TopAbs_SOLID); exp.More(); exp.Next()) {
    GProp_GProps props;
    BRepGProp::VolumeProperties(exp.Current(), props);
    total += std::abs(props.Mass());
  }
  return total;
}

// Check if any face in the fused shape belongs to > 2 solids (non-manifold).
std::size_t count_non_manifold_faces(const TopoDS_Shape& shape) {
  TopTools_IndexedDataMapOfShapeListOfShape face_to_solids;
  TopExp::MapShapesAndAncestors(shape, TopAbs_FACE, TopAbs_SOLID, face_to_solids);
  std::size_t bad = 0;
  for (int i = 1; i <= face_to_solids.Extent(); ++i) {
    if (face_to_solids(i).Extent() > 2) {
      ++bad;
    }
  }
  return bad;
}

// Resolve overlaps by cutting higher-priority (earlier) solids out of later ones.
Status apply_priority_cuts(Model& model,
                           const std::vector<OverlapIssue>& overlaps,
                           double fuzzy) {
  if (overlaps.empty()) {
    return Status::ok();
  }

  // Copy current solids in volume order.
  const auto& vols = model.volumes();
  std::vector<TopoDS_Shape> solids(vols.size());
  for (std::size_t i = 0; i < vols.size(); ++i) {
    solids[i] = model.solid_shape(vols[i].id);
  }

  // Build index map VolumeId -> position in `vols`.
  std::unordered_map<VolumeId, std::size_t> pos_of;
  for (std::size_t i = 0; i < vols.size(); ++i) {
    pos_of[vols[i].id] = i;
  }

  Handle(BRepTools_History) combined_hist = new BRepTools_History();
  for (const OverlapIssue& ov : overlaps) {
    const std::size_t ia = pos_of[ov.vol_a];
    const std::size_t ib = pos_of[ov.vol_b];
    const std::size_t hi = std::min(ia, ib);
    const std::size_t lo = std::max(ia, ib);
    if (solids[hi].IsNull() || solids[lo].IsNull()) {
      continue;
    }

    BRepAlgoAPI_Cut cutter(solids[lo], solids[hi]);
    cutter.SetFuzzyValue(fuzzy);
    cutter.SetRunParallel(Standard_True);
    cutter.Build();
    if (!cutter.IsDone() || cutter.Shape().IsNull()) {
      return Status::err(ErrorCode::ImprintError,
                         "Priority overlap cut failed between volumes " +
                             std::to_string(vols[hi].id.value) + " and " +
                             std::to_string(vols[lo].id.value));
    }
    const TopoDS_Shape orig_solid = model.solid_shape(vols[lo].id);
    solids[lo] = cutter.Shape();
    int kept = 0;
    for (TopExp_Explorer exp(solids[lo], TopAbs_SOLID); exp.More(); exp.Next()) {
      combined_hist->AddModified(orig_solid, exp.Current());
      ++kept;
    }
    if (kept == 0) {
      combined_hist->Remove(orig_solid);
    }
  }

  BRep_Builder builder;
  TopoDS_Compound comp;
  builder.MakeCompound(comp);
  for (const TopoDS_Shape& s : solids) {
    for (TopExp_Explorer exp(s, TopAbs_SOLID); exp.More(); exp.Next()) {
      builder.Add(comp, exp.Current());
    }
  }
  return model.apply_operation(comp, combined_hist);
}

struct FuseOutput {
  TopoDS_Shape fused;
  Handle(BRepTools_History) history;
  double used_fuzzy = 0.0;
};

Result<FuseOutput> run_general_fuse(const Model& model,
                                    double base_fuzzy,
                                    const ImprintOptions& opts) {
  TopTools_ListOfShape args;
  for (int i = 1; i <= model.solid_map().Extent(); ++i) {
    args.Append(model.solid_map()(i));
  }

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

// Derive overlapping input volume pairs directly from BOPAlgo_Builder's history.
std::vector<OverlapIssue> extract_overlaps_from_fuse(
    const Model& model, const TopoDS_Shape& fused,
    const Handle(BRepTools_History)& history, bool& incomplete,
    double min_overlap_vol = 1e-9) {
  incomplete = false;
  TopTools_IndexedMapOfShape new_solids;
  TopExp::MapShapes(fused, TopAbs_SOLID, new_solids);
  if (new_solids.Extent() == 0) {
    incomplete = true;
    return {};
  }

  const auto& vols = model.volumes();
  std::vector<std::vector<std::size_t>> owners(static_cast<std::size_t>(new_solids.Extent()));

  for (int old_i = 1; old_i <= model.solid_map().Extent(); ++old_i) {
    const TopoDS_Shape& old_solid = model.solid_map()(old_i);
    if (!history.IsNull() && history->IsRemoved(old_solid)) {
      incomplete = true;
      continue;
    }
    bool mapped = false;
    if (!history.IsNull()) {
      for (TopTools_ListOfShape::Iterator it(history->Modified(old_solid)); it.More(); it.Next()) {
        const int ni = new_solids.FindIndex(it.Value());
        if (ni > 0) {
          owners[static_cast<std::size_t>(ni - 1)].push_back(static_cast<std::size_t>(old_i - 1));
          mapped = true;
        }
      }
    }
    if (!mapped) {
      const int ni = new_solids.FindIndex(old_solid);
      if (ni > 0) {
        owners[static_cast<std::size_t>(ni - 1)].push_back(static_cast<std::size_t>(old_i - 1));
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
    const double cell_vol = solid_volume(new_solids(ni));
    if (cell_vol <= min_overlap_vol) continue;
    for (std::size_t a = 0; a < own.size(); ++a) {
      for (std::size_t b = a + 1; b < own.size(); ++b) pair_vols[{own[a], own[b]}] += cell_vol;
    }
  }

  std::vector<OverlapIssue> out;
  out.reserve(pair_vols.size());
  for (const auto& [pair_idx, ov] : pair_vols) {
    if (ov > min_overlap_vol) {
      out.push_back(OverlapIssue{vols[pair_idx.first].id, vols[pair_idx.second].id, ov});
    }
  }
  return out;
}

}  // namespace

std::vector<OverlapIssue> detect_overlaps(const Model& model,
                                          double min_overlap_vol) {
  std::vector<OverlapIssue> issues;
  const auto& vols = model.volumes();
  if (vols.size() < 2) {
    return issues;
  }

  std::vector<BBox> boxes;
  boxes.reserve(vols.size());
  for (const auto& v : vols) {
    boxes.push_back(v.bbox);
  }

  Bvh bvh;
  bvh.build(boxes);
  const auto pairs = bvh.overlapping_pairs(boxes);

  for (const auto& [ia, ib] : pairs) {
    const TopoDS_Solid sa = model.solid_shape(vols[ia].id);
    const TopoDS_Solid sb = model.solid_shape(vols[ib].id);
    if (sa.IsNull() || sb.IsNull()) {
      continue;
    }
    BRepAlgoAPI_Common common(sa, sb);
    common.SetRunParallel(Standard_True);
    common.Build();
    if (!common.IsDone()) {
      continue;
    }
    const double ov_vol = solid_volume(common.Shape());
    if (ov_vol > min_overlap_vol) {
      issues.push_back(OverlapIssue{vols[ia].id, vols[ib].id, ov_vol});
    }
  }
  return issues;
}

std::vector<GapIssue> detect_near_miss_gaps(const Model& model, double gap_tol) {
  std::vector<GapIssue> gaps;
  if (gap_tol <= 0.0 || model.surfaces().size() < 2) {
    return gaps;
  }

  // Collect exterior (unmerged) surfaces with padded bounding boxes.
  std::vector<std::size_t> ext_indices;
  std::vector<BBox> padded_boxes;
  const auto& surfs = model.surfaces();
  for (std::size_t i = 0; i < surfs.size(); ++i) {
    const SurfaceInfo& s = surfs[i];
    if (s.fwd_vol.valid() && s.rev_vol.valid()) {
      continue;  // Already merged shared surface
    }
    ext_indices.push_back(i);
    BBox b = s.bbox;
    b.pad(gap_tol);
    padded_boxes.push_back(b);
  }

  if (ext_indices.size() < 2) {
    return gaps;
  }

  Bvh bvh;
  bvh.build(padded_boxes);
  const auto pairs = bvh.overlapping_pairs(padded_boxes);

  for (const auto& [pa, pb] : pairs) {
    const SurfaceInfo& sa = surfs[ext_indices[pa]];
    const SurfaceInfo& sb = surfs[ext_indices[pb]];
    const VolumeId va = sa.fwd_vol.valid() ? sa.fwd_vol : sa.rev_vol;
    const VolumeId vb = sb.fwd_vol.valid() ? sb.fwd_vol : sb.rev_vol;
    if (!va.valid() || !vb.valid() || va == vb) {
      continue;
    }
    BRepExtrema_DistShapeShape dist(model.face_shape(sa.id),
                                    model.face_shape(sb.id));
    if (!dist.IsDone()) {
      continue;
    }
    const double d = dist.Value();
    if (d > 1e-12 && d <= gap_tol) {
      gaps.push_back(GapIssue{sa.id, sb.id, va, vb, d});
    }
  }
  return gaps;
}

Result<ImprintReport> imprint_and_merge(Model& model,
                                        const ImprintOptions& opts) {
  if (model.empty()) {
    return Result<ImprintReport>::err(ErrorCode::InvalidArgument,
                                      "Cannot imprint an empty Model");
  }
  if (opts.cancel.is_cancelled()) {
    return Result<ImprintReport>::err(ErrorCode::Cancelled, "Imprint cancelled");
  }

  ImprintReport report;
  report.volumes_in = model.volumes().size();
  const double base_fuzzy =
      (opts.fuzzy > 0.0) ? opts.fuzzy : model.tolerances().fuzzy;

  // Single-volume model needs no boolean fuse.
  if (model.volumes().size() < 2) {
    report.volumes_out = model.volumes().size();
    report.fuzzy_used = base_fuzzy;
    return Result<ImprintReport>::ok(std::move(report));
  }

  // 1. Split-contact mode (Step F1.4): keep paired touching faces independent instead of merging.
  if (opts.interfaces == InterfaceMode::SplitContact) {
    report_progress(opts.progress, 0.1, "Checking overlaps");
    if (opts.overlaps != OverlapPolicy::Ignore) {
      report.overlaps = detect_overlaps(model);
      if (!report.overlaps.empty()) {
        if (opts.overlaps == OverlapPolicy::Error) {
          return Result<ImprintReport>::err(
              ErrorCode::ImprintError,
              "Detected " + std::to_string(report.overlaps.size()) +
                  " overlapping volume pair(s); resolve overlaps or choose "
                  "priority/split policy",
              report.overlaps.front().vol_a.value);
        }
        if (opts.overlaps == OverlapPolicy::Priority) {
          report_progress(opts.progress, 0.3, "Cutting priority overlaps");
          Status cst = apply_priority_cuts(model, report.overlaps, base_fuzzy);
          if (cst.is_err()) {
            return Result<ImprintReport>::err(cst.error().code, cst.error().message);
          }
        }
      }
    }
    report.volumes_out = model.volumes().size();
    report.fuzzy_used = base_fuzzy;
    const double contact_tol = std::max(base_fuzzy, model.tolerances().merge * 10.0);
    const auto& surfs = model.surfaces();
    std::vector<BBox> boxes;
    boxes.reserve(surfs.size());
    for (const auto& s : surfs) {
      BBox b = s.bbox;
      b.pad(contact_tol);
      boxes.push_back(b);
    }
    Bvh bvh;
    bvh.build(boxes);
    for (const auto& [ia, ib] : bvh.overlapping_pairs(boxes)) {
      const SurfaceInfo& sa = surfs[ia];
      const SurfaceInfo& sb = surfs[ib];
      const VolumeId va = sa.fwd_vol.valid() ? sa.fwd_vol : sa.rev_vol;
      const VolumeId vb = sb.fwd_vol.valid() ? sb.fwd_vol : sb.rev_vol;
      if (!va.valid() || !vb.valid() || va == vb) continue;
      BRepExtrema_DistShapeShape dist(model.face_shape(sa.id), model.face_shape(sb.id));
      if (!dist.IsDone() || dist.Value() > contact_tol) continue;
      // Require genuine 2D face-face overlap area (reject 0D vertex / 1D edge touches).
      BRepAlgoAPI_Common face_common(model.face_shape(sa.id), model.face_shape(sb.id));
      face_common.Build();
      if (!face_common.IsDone() || face_common.Shape().IsNull()) continue;
      GProp_GProps sprops;
      BRepGProp::SurfaceProperties(face_common.Shape(), sprops);
      if (std::abs(sprops.Mass()) > 1e-10) {
        report.contact_pairs.push_back(ContactPair{sa.id, sb.id, va, vb});
      }
    }
    report.near_miss_gaps = detect_near_miss_gaps(model, opts.gap_tol);
    report_progress(opts.progress, 1.0, "Split-contact check complete");
    return Result<ImprintReport>::ok(std::move(report));
  }

  // 2. Single-pass general fuse, deriving overlaps directly from shared output cells.
  report_progress(opts.progress, 0.25, "Running OCCT general fuse");
  auto fuse_res = run_general_fuse(model, base_fuzzy, opts);
  if (fuse_res.is_err()) {
    if (opts.overlaps == OverlapPolicy::Priority) {
      report.overlaps = detect_overlaps(model);
      if (!report.overlaps.empty()) {
        report_progress(opts.progress, 0.4, "Cutting priority overlaps");
        Status cst = apply_priority_cuts(model, report.overlaps, base_fuzzy);
        if (cst.is_err()) {
          return Result<ImprintReport>::err(cst.error().code, cst.error().message);
        }
        fuse_res = run_general_fuse(model, base_fuzzy, opts);
      }
    }
    if (fuse_res.is_err()) {
      return Result<ImprintReport>::err(fuse_res.error().code,
                                        fuse_res.error().message);
    }
  }

  if (opts.overlaps == OverlapPolicy::Error ||
      opts.overlaps == OverlapPolicy::Priority) {
    bool incomplete = false;
    report.overlaps = extract_overlaps_from_fuse(
        model, fuse_res.value().fused, fuse_res.value().history, incomplete);
    if (incomplete && report.overlaps.empty()) {
      report.overlaps = detect_overlaps(model);
    }
    if (!report.overlaps.empty()) {
      if (opts.overlaps == OverlapPolicy::Error) {
        return Result<ImprintReport>::err(
            ErrorCode::ImprintError,
            "Detected " + std::to_string(report.overlaps.size()) +
                " overlapping volume pair(s); resolve overlaps or choose "
                "priority/split policy",
            report.overlaps.front().vol_a.value);
      }
      report_progress(opts.progress, 0.55, "Cutting priority overlaps");
      Status cst = apply_priority_cuts(model, report.overlaps, base_fuzzy);
      if (cst.is_err()) {
        return Result<ImprintReport>::err(cst.error().code, cst.error().message);
      }
      fuse_res = run_general_fuse(model, base_fuzzy, opts);
      if (fuse_res.is_err()) {
        return Result<ImprintReport>::err(fuse_res.error().code,
                                          fuse_res.error().message);
      }
    }
  }

  const TopoDS_Shape& fused = fuse_res.value().fused;
  const Handle(BRepTools_History)& fuse_history = fuse_res.value().history;
  const double used_fuzzy = fuse_res.value().used_fuzzy;

  // 3. Merge verification
  report.non_manifold_surfaces = count_non_manifold_faces(fused);
  if (report.non_manifold_surfaces > 0) {
    return Result<ImprintReport>::err(
        ErrorCode::ImprintError,
        "General fuse produced " + std::to_string(report.non_manifold_surfaces) +
            " non-manifold surface(s) owned by > 2 volumes");
  }

  Status ast = model.apply_operation(fused, fuse_history);
  if (ast.is_err()) {
    return Result<ImprintReport>::err(ast.error().code, ast.error().message);
  }

  report.volumes_out = model.volumes().size();
  report.fuzzy_used = used_fuzzy;
  for (const SurfaceInfo& s : model.surfaces()) {
    if (s.fwd_vol.valid() && s.rev_vol.valid()) {
      ++report.shared_surfaces;
    }
  }

  // 4. Near-miss gap diagnostics
  report_progress(opts.progress, 0.85, "Checking near-miss gaps");
  report.near_miss_gaps = detect_near_miss_gaps(model, opts.gap_tol);
  report_progress(opts.progress, 1.0, "Imprint & merge complete");
  return Result<ImprintReport>::ok(std::move(report));
}

}  // namespace meshx::geom
