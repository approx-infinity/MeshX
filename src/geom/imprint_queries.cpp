// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/geom/imprint_internal.hpp"

#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <BRep_Builder.hxx>
#include <GProp_GProps.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Compound.hxx>

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "meshx/geom/progress_bridge.hpp"
#include "meshx/geom/shape_bvh.hpp"

namespace meshx::geom {
namespace detail {

double solid_volume(const TopoDS_Shape& shape) {
  if (shape.IsNull()) return 0.0;
  double total = 0.0;
  for (TopExp_Explorer exp(shape, TopAbs_SOLID); exp.More(); exp.Next()) {
    GProp_GProps props;
    BRepGProp::VolumeProperties(exp.Current(), props);
    total += std::abs(props.Mass());
  }
  return total;
}

Status cut_overlaps_on_shapes(const std::vector<TopoDS_Shape>& orig_solids,
                              const std::vector<VolumeId>& ids,
                              const std::vector<OverlapIssue>& overlaps,
                              double fuzzy,
                              std::vector<TopoDS_Shape>& out_solids,
                              const Handle(BRepTools_History)& cut_hist) {
  std::vector<TopoDS_Shape> working = orig_solids;
  std::unordered_map<VolumeId, std::size_t> pos_of;
  for (std::size_t i = 0; i < ids.size(); ++i) pos_of[ids[i]] = i;

  for (const OverlapIssue& ov : overlaps) {
    const std::size_t hi = std::min(pos_of[ov.vol_a], pos_of[ov.vol_b]);
    const std::size_t lo = std::max(pos_of[ov.vol_a], pos_of[ov.vol_b]);
    if (working[hi].IsNull() || working[lo].IsNull()) continue;
    BRepAlgoAPI_Cut cutter(working[lo], working[hi]);
    cutter.SetFuzzyValue(fuzzy);
    cutter.SetRunParallel(Standard_True);
    cutter.Build();
    if (!cutter.IsDone() || cutter.Shape().IsNull()) {
      return Status::err(ErrorCode::ImprintError,
                         "Priority overlap cut failed between volumes " +
                             std::to_string(ids[hi].value) + " and " +
                             std::to_string(ids[lo].value));
    }
    working[lo] = cutter.Shape();
  }

  out_solids.clear();
  for (std::size_t i = 0; i < orig_solids.size(); ++i) {
    if (working[i].IsSame(orig_solids[i])) {
      out_solids.push_back(orig_solids[i]);
      continue;
    }
    int kept = 0;
    for (TopExp_Explorer exp(working[i], TopAbs_SOLID); exp.More(); exp.Next()) {
      out_solids.push_back(exp.Current());
      cut_hist->AddModified(orig_solids[i], exp.Current());
      ++kept;
    }
    if (kept == 0) cut_hist->Remove(orig_solids[i]);
  }
  return Status::ok();
}

Status apply_priority_cuts(Model& model,
                           const std::vector<OverlapIssue>& overlaps,
                           double fuzzy) {
  if (overlaps.empty()) return Status::ok();
  const auto& vols = model.volumes();
  std::vector<TopoDS_Shape> orig(vols.size()), cut_solids;
  std::vector<VolumeId> ids(vols.size());
  for (std::size_t i = 0; i < vols.size(); ++i) {
    orig[i] = model.solid_shape(vols[i].id);
    ids[i] = vols[i].id;
  }
  Handle(BRepTools_History) hist = new BRepTools_History();
  Status st = cut_overlaps_on_shapes(orig, ids, overlaps, fuzzy, cut_solids, hist);
  if (st.is_err()) return st;
  BRep_Builder builder;
  TopoDS_Compound comp;
  builder.MakeCompound(comp);
  for (const TopoDS_Shape& s : cut_solids) builder.Add(comp, s);
  return model.apply_operation(comp, hist);
}

Result<ImprintReport> run_split_contact(Model& model,
                                        const ImprintOptions& opts,
                                        double base_fuzzy,
                                        ImprintReport report) {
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
        if (cst.is_err()) return Result<ImprintReport>::err(cst.error().code, cst.error().message);
      }
    }
  }
  report.volumes_out = model.volumes().size();
  report.fuzzy_used = base_fuzzy;
  const double contact_tol = std::max(base_fuzzy, model.tolerances().merge * 10.0);
  ensure_coarse_triangulation(model.compound());

  std::vector<TopoDS_Shape> ext_shapes;
  std::vector<SurfaceId> ext_ids;
  std::vector<VolumeId> ext_vols;
  for (const SurfaceInfo& s : model.surfaces()) {
    if (s.fwd_vol.valid() && s.rev_vol.valid()) continue;
    const VolumeId v = s.fwd_vol.valid() ? s.fwd_vol : s.rev_vol;
    if (!v.valid()) continue;
    ext_shapes.push_back(model.face_shape(s.id));
    ext_ids.push_back(s.id);
    ext_vols.push_back(v);
  }
  for (const auto& [pa, pb] : find_candidate_surface_pairs(ext_shapes, contact_tol)) {
    if (ext_vols[pa] == ext_vols[pb]) continue;
    BRepExtrema_DistShapeShape dist(ext_shapes[pa], ext_shapes[pb]);
    if (!dist.IsDone() || dist.Value() > contact_tol) continue;
    BRepAlgoAPI_Common face_common(ext_shapes[pa], ext_shapes[pb]);
    face_common.Build();
    if (!face_common.IsDone() || face_common.Shape().IsNull()) continue;
    GProp_GProps sprops;
    BRepGProp::SurfaceProperties(face_common.Shape(), sprops);
    if (std::abs(sprops.Mass()) > 1e-10) {
      report.contact_pairs.push_back(
          ContactPair{ext_ids[pa], ext_ids[pb], ext_vols[pa], ext_vols[pb]});
    }
  }
  report.near_miss_gaps = detect_near_miss_gaps(model, opts.gap_tol);
  report_progress(opts.progress, 1.0, "Split-contact check complete");
  return Result<ImprintReport>::ok(std::move(report));
}

}  // namespace detail

std::vector<OverlapIssue> detect_overlaps(const Model& model, double min_overlap_vol) {
  std::vector<OverlapIssue> issues;
  const auto& vols = model.volumes();
  if (vols.size() < 2) return issues;

  for (const auto& [ia, ib] : find_candidate_solid_pairs(model, 1e-3, true)) {
    const TopoDS_Solid sa = model.solid_shape(vols[ia].id);
    const TopoDS_Solid sb = model.solid_shape(vols[ib].id);
    if (sa.IsNull() || sb.IsNull()) continue;
    BRepAlgoAPI_Common common(sa, sb);
    common.SetRunParallel(Standard_True);
    common.Build();
    if (!common.IsDone()) continue;
    const double ov_vol = detail::solid_volume(common.Shape());
    if (ov_vol > min_overlap_vol) {
      issues.push_back(OverlapIssue{vols[ia].id, vols[ib].id, ov_vol});
    }
  }
  return issues;
}

std::vector<GapIssue> detect_near_miss_gaps(const Model& model, double gap_tol) {
  std::vector<GapIssue> gaps;
  if (gap_tol <= 0.0 || model.surfaces().size() < 2) return gaps;
  ensure_coarse_triangulation(model.compound());

  std::vector<TopoDS_Shape> ext_shapes;
  std::vector<SurfaceId> ext_ids;
  std::vector<VolumeId> ext_vols;
  for (const SurfaceInfo& s : model.surfaces()) {
    if (s.fwd_vol.valid() && s.rev_vol.valid()) continue;
    const VolumeId v = s.fwd_vol.valid() ? s.fwd_vol : s.rev_vol;
    if (!v.valid()) continue;
    ext_shapes.push_back(model.face_shape(s.id));
    ext_ids.push_back(s.id);
    ext_vols.push_back(v);
  }
  if (ext_shapes.size() < 2) return gaps;

  for (const auto& [pa, pb] : find_candidate_surface_pairs(ext_shapes, gap_tol)) {
    if (ext_vols[pa] == ext_vols[pb]) continue;
    BRepExtrema_DistShapeShape dist(ext_shapes[pa], ext_shapes[pb]);
    if (!dist.IsDone()) continue;
    const double d = dist.Value();
    if (d > 1e-12 && d <= gap_tol) {
      gaps.push_back(GapIssue{ext_ids[pa], ext_ids[pb], ext_vols[pa], ext_vols[pb], d});
    }
  }
  return gaps;
}

}  // namespace meshx::geom

