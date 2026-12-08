// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/facet/gmsh_facet.hpp"

#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <TopExp_Explorer.hxx>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <unordered_map>

namespace meshx {
namespace {

struct ClusteredSeeds {
  std::vector<Vec3> pts;
  double cover_radius = 0.0;
};

ClusteredSeeds cluster_painted_points(const std::vector<Vec3>& pts, double radius) {
  constexpr std::size_t kCap = 96;
  if (pts.size() <= kCap) return {pts, radius};
  double step = std::max(radius * 0.45, 1e-5);
  struct Cell { Vec3 sum{}; int n = 0; };
  std::map<std::tuple<long long, long long, long long>, Cell> grid;
  for (int pass = 0; pass < 14; ++pass) {
    grid.clear();
    for (const Vec3& p : pts) {
      auto& c = grid[{static_cast<long long>(std::llround(p.x / step)),
                      static_cast<long long>(std::llround(p.y / step)),
                      static_cast<long long>(std::llround(p.z / step))}];
      c.sum = c.sum + p;
      ++c.n;
    }
    if (grid.size() <= kCap) break;
    step *= 1.35;
  }
  ClusteredSeeds out;
  out.pts.reserve(grid.size());
  for (const auto& [_, c] : grid) out.pts.push_back(c.sum / static_cast<double>(c.n));
  // Only bump cover_radius slightly for huge patches without ballooning past selection
  out.cover_radius = std::max(radius, std::min(radius * 1.35, step * 0.60));
  return out;
}

}  // namespace

bool refinement_region_contains_point(const RefinementRegion& r, const Vec3& p) {
  const double pad = std::max(0.0, r.thickness);
  if (r.shape == RefinementRegionShape::Sphere) {
    return length(p - r.center) <= std::max(1e-9, r.radius) + pad;
  }
  if (r.shape == RefinementRegionShape::Box) {
    return std::abs(p.x - r.center.x) <= 0.5 * std::max(1e-9, r.size.x) + pad &&
           std::abs(p.y - r.center.y) <= 0.5 * std::max(1e-9, r.size.y) + pad &&
           std::abs(p.z - r.center.z) <= 0.5 * std::max(1e-9, r.size.z) + pad;
  }
  if (r.shape == RefinementRegionShape::Cylinder) {
    Vec3 ax = normalized(r.axis);
    if (length_sq(ax) < 1e-12) ax = Vec3{0.0, 0.0, 1.0};
    const Vec3 d = p - r.center;
    const double len = std::max(1e-9, r.size.y > 0.0 ? r.size.y : r.radius * 2.0);
    const double along = dot(d, ax);
    if (std::abs(along) > 0.5 * len + pad) return false;
    const Vec3 radial = d - ax * along;
    return length(radial) <= std::max(1e-9, r.radius) + pad;
  }
  const double rad = std::max(1e-9, r.radius) + pad;
  const double rad2 = rad * rad;
  for (const Vec3& q : r.points) {
    if (length_sq(p - q) <= rad2) return true;
  }
  return false;
}

BBox refinement_region_bbox(const RefinementRegion& r) {
  BBox rb;
  const double pad = std::max(0.0, r.thickness);
  if (r.shape == RefinementRegionShape::Sphere) {
    const double rad = std::max(1e-9, r.radius) + pad;
    rb.lo = r.center - Vec3{rad, rad, rad};
    rb.hi = r.center + Vec3{rad, rad, rad};
  } else if (r.shape == RefinementRegionShape::Box) {
    const Vec3 h{0.5 * std::max(1e-9, r.size.x) + pad,
                 0.5 * std::max(1e-9, r.size.y) + pad,
                 0.5 * std::max(1e-9, r.size.z) + pad};
    rb.lo = r.center - h;
    rb.hi = r.center + h;
  } else if (r.shape == RefinementRegionShape::Cylinder) {
    const double len = std::max(1e-9, r.size.y > 0.0 ? r.size.y : r.radius * 2.0);
    const double ex = std::max(r.radius, 0.5 * len) + pad;
    rb.lo = r.center - Vec3{ex, ex, ex};
    rb.hi = r.center + Vec3{ex, ex, ex};
  } else {
    const double rad = std::max(1e-9, r.radius) + pad;
    for (const Vec3& q : r.points) {
      rb.expand(q - Vec3{rad, rad, rad});
      rb.expand(q + Vec3{rad, rad, rad});
    }
  }
  return rb;
}

bool refinement_region_overlaps_bbox(const RefinementRegion& r, const BBox& bbox) {
  if (bbox.empty()) return false;
  return refinement_region_bbox(r).overlaps(bbox);
}

GmshSizingPlan plan_gmsh_sizing(const geom::Model& model, const FacetingSpec& spec) {
  GmshSizingPlan plan;
  const double diag = std::max(1e-6, model.bbox().diagonal());
  double min_feature = std::numeric_limits<double>::infinity();
  for (const auto& curve : model.curves()) {
    if (curve.length > model.tolerances().merge * 10.0) {
      min_feature = std::min(min_feature, curve.length);
    }
  }
  plan.global_max = spec.max_mesh_size;
  if (plan.global_max <= 0.0) {
    const double defl = (spec.deflection > 0.0) ? spec.deflection : diag * 0.002;
    plan.global_max = std::clamp(std::sqrt(std::max(1e-9, defl) * diag) * 2.0,
                                 diag * 0.025, diag * 0.25);
  }
  plan.global_min = (spec.min_mesh_size > 0.0) ? spec.min_mesh_size : (plan.global_max * 0.15);
  if (spec.min_mesh_size <= 0.0 && std::isfinite(min_feature)) {
    plan.global_min = std::min(plan.global_min, std::max(min_feature * 0.25, diag * 1e-4));
  }
  auto tighten_min = [&](const FacetingOverride& ov) {
    if (ov.min_mesh_size > 0.0) plan.global_min = std::min(plan.global_min, ov.min_mesh_size);
    if (ov.max_mesh_size > 0.0) plan.global_min = std::min(plan.global_min, ov.max_mesh_size * 0.5);
  };
  for (const auto& [_, ov] : spec.per_volume) tighten_min(ov);
  for (const auto& [_, ov] : spec.per_surface) tighten_min(ov);
  for (const auto& [_, ov] : spec.per_curve) tighten_min(ov);
  for (const auto& hs : spec.hotspots) {
    if (hs.mesh_size > 0.0) plan.global_min = std::min(plan.global_min, hs.mesh_size);
  }
  for (const auto& r : spec.regions) {
    if (r.min_mesh_size > 0.0) plan.global_min = std::min(plan.global_min, r.min_mesh_size);
    if (r.max_mesh_size > 0.0) plan.global_min = std::min(plan.global_min, r.max_mesh_size);
  }
  if (plan.global_min > plan.global_max) plan.global_min = plan.global_max;

  std::unordered_map<std::uint32_t, double> vol_areas;
  for (const auto& s : model.surfaces()) {
    if (s.fwd_vol.valid()) vol_areas[s.fwd_vol.value] += s.area;
    if (s.rev_vol.valid()) vol_areas[s.rev_vol.value] += s.area;
  }
  std::size_t valid_vols = 0;
  std::size_t ultra_thin_vols = 0;
  for (const auto& v : model.volumes()) {
    const double area = vol_areas[v.id.value], vdiag = v.bbox.diagonal();
    const double thick = (area > 0.0) ? (2.0 * v.volume / area) : 0.0;
    if (thick <= 0.0 || vdiag <= 0.0) continue;
    ++valid_vols;
    const double aspect = vdiag / thick;
    if (aspect > 100.0) {
      plan.has_ultra_thin = true;
      ++ultra_thin_vols;
    }
    if (aspect > 20.0 && spec.per_volume.count(v.id) == 0 &&
        (spec.generate_volume_tets || spec.max_mesh_size <= 0.0)) {
      double sv = std::clamp(0.38 * std::sqrt(vdiag * thick),
                             std::max(plan.global_min, vdiag * 0.004), plan.global_max);
      if (aspect > 25.0 && aspect < 55.0) sv = std::min(sv, std::max(thick * 0.65, vdiag * 0.015));
      if (sv < plan.global_max * 0.65) plan.thin_volume_max[v.id.value] = sv;
    }
  }
  plan.all_ultra_thin = (valid_vols > 0 && ultra_thin_vols == valid_vols);
  return plan;
}

namespace detail {

void emit_gmsh_sizing_fields(std::ostringstream& out,
                             const geom::Model& model,
                             const FacetingSpec& spec,
                             const GmshSizingPlan& plan,
                             bool safe_fallback) {
  const double diag = std::max(1e-6, model.bbox().diagonal());
  const double pad = std::max(1e-5, diag * 1e-5);
  int field_id = 1;
  bool has_fields = false;
  out << "c_fields() = {};\n";

  std::map<int, std::pair<double, std::string>> thin_buckets;
  if (!safe_fallback) {
    for (std::size_t vi = 0; vi < model.volumes().size(); ++vi) {
      auto it = plan.thin_volume_max.find(model.volumes()[vi].id.value);
      if (it == plan.thin_volume_max.end()) continue;
      const int bk = static_cast<int>(std::floor(std::log(it->second) / std::log(1.6)));
      auto& entry = thin_buckets[bk];
      entry.first = (entry.first <= 0.0) ? it->second : std::min(entry.first, it->second);
      if (!entry.second.empty()) entry.second += ",";
      entry.second += std::to_string(vi + 1);
    }
  }

  auto emit_math_restrict = [&](double vin, const std::string& vlist,
                                const std::string& slist, const std::string& clist) {
    has_fields = true;
    out << "Field[" << field_id << "] = MathEval;\nField[" << field_id << "].F = \"" << vin << "\";\n"
        << "Field[" << (field_id + 1) << "] = Restrict;\nField[" << (field_id + 1) << "].InField = " << field_id << ";\n";
    if (!vlist.empty()) out << "Field[" << (field_id + 1) << "].VolumesList = {" << vlist << "};\n";
    if (!slist.empty()) out << "Field[" << (field_id + 1) << "].SurfacesList = {" << slist << "};\n";
    if (!clist.empty()) out << "Field[" << (field_id + 1) << "].CurvesList = {" << clist << "};\n";
    out << "c_fields() += {" << (field_id + 1) << "};\n";
    field_id += 2;
  };
  const bool gradate_thin_volumes =
      !safe_fallback && spec.generate_volume_tets && spec.size_gradation > 0.0 &&
      model.volumes().size() > 1 && !plan.all_ultra_thin;
  auto emit_vol_restrict = [&](double vin, const std::string& vtags, bool smooth_grad) {
    const std::string sv = "rs_" + std::to_string(field_id);
    const std::string sc = "rc_" + std::to_string(field_id);
    out << sv << "() = Abs(Boundary{ Volume{" << vtags << "}; });\n"
        << sc << "() = Abs(Boundary{ Surface{" << sv << "()}; });\n";
    emit_math_restrict(vin, vtags, sv + "()", sc + "()");
    if (smooth_grad && vin < plan.global_max * 0.45) {
      const double dist_max =
          std::min(plan.global_max * 2.0, vin * (6.0 + 4.0 * std::clamp(spec.size_gradation, 0.0, 1.0)));
      out << "Field[" << field_id << "] = Distance;\n"
          << "Field[" << field_id << "].SurfacesList = {" << sv << "()};\n"
          << "Field[" << field_id << "].CurvesList = {" << sc << "()};\n"
          << "Field[" << field_id << "].Sampling = 24;\n"
          << "Field[" << (field_id + 1) << "] = Threshold;\n"
          << "Field[" << (field_id + 1) << "].InField = " << field_id << ";\n"
          << "Field[" << (field_id + 1) << "].SizeMin = " << vin << ";\n"
          << "Field[" << (field_id + 1) << "].SizeMax = " << plan.global_max << ";\n"
          << "Field[" << (field_id + 1) << "].DistMin = " << (vin * 0.5) << ";\n"
          << "Field[" << (field_id + 1) << "].DistMax = " << dist_max << ";\n"
          << "Field[" << (field_id + 1) << "].Sigmoid = 1;\n"
          << "c_fields() += {" << (field_id + 1) << "};\n";
      field_id += 2;
    }
  };
  const bool emit_dist_gradation =
      (spec.size_gradation > 0.0) && (spec.per_surface.size() + spec.per_curve.size() <= 12);
  auto emit_bbox_restrict = [&](const char* kind_fn, const std::string& var,
                                const BBox& box, const FacetingOverride& ov, bool is_surf) {
    if (ov.max_mesh_size <= 0.0 && ov.min_mesh_size <= 0.0) return;
    const double vin = (ov.max_mesh_size > 0.0) ? ov.max_mesh_size : ov.min_mesh_size;
    out << var << "() = " << kind_fn << " In BoundingBox{" << (box.lo.x - pad) << ", "
        << (box.lo.y - pad) << ", " << (box.lo.z - pad) << ", " << (box.hi.x + pad)
        << ", " << (box.hi.y + pad) << ", " << (box.hi.z + pad) << "};\nIf (#" << var << "() > 0)\n";
    emit_math_restrict(vin, "", is_surf ? (var + "()") : "",
                       is_surf ? ("Abs(Boundary{ Surface{" + var + "()}; })") : (var + "()"));
    if (emit_dist_gradation && vin < plan.global_max * 0.85) {
      out << "Field[" << field_id << "] = Distance;\n"
          << "Field[" << field_id << (is_surf ? "].SurfacesList = {" : "].CurvesList = {")
          << var << "()};\nField[" << field_id << "].Sampling = 12;\n"
          << "Field[" << (field_id + 1) << "] = Threshold;\n"
          << "Field[" << (field_id + 1) << "].InField = " << field_id << ";\n"
          << "Field[" << (field_id + 1) << "].SizeMin = " << vin << ";\n"
          << "Field[" << (field_id + 1) << "].SizeMax = " << plan.global_max << ";\n"
          << "Field[" << (field_id + 1) << "].DistMin = " << (vin * 0.5) << ";\n"
          << "Field[" << (field_id + 1) << "].DistMax = " << (vin * (2.0 + 4.0 * spec.size_gradation)) << ";\n"
          << "c_fields() += {" << (field_id + 1) << "};\n";
      field_id += 2;
    }
    out << "EndIf\n";
  };

  for (const auto& [vid, ov] : spec.per_volume) {
    if (ov.max_mesh_size <= 0.0 && ov.min_mesh_size <= 0.0) continue;
    const double vin = (ov.max_mesh_size > 0.0) ? ov.max_mesh_size : ov.min_mesh_size;
    for (std::size_t vi = 0; vi < model.volumes().size(); ++vi) {
      if (model.volumes()[vi].id == vid) { emit_vol_restrict(vin, std::to_string(vi + 1), false); break; }
    }
  }
  for (const auto& [_, b] : thin_buckets) emit_vol_restrict(b.first, b.second, gradate_thin_volumes);
  if (gradate_thin_volumes && !model.surfaces().empty()) {
    std::unordered_map<std::uint32_t, bool> is_ut_vol;
    for (const auto& v : model.volumes()) {
      const double area = [&] {
        double a = 0.0;
        for (const auto& s : model.surfaces()) {
          if (s.fwd_vol == v.id || s.rev_vol == v.id) a += s.area;
        }
        return a;
      }();
      const double thick = (area > 0.0) ? (2.0 * v.volume / area) : 0.0;
      if (thick > 0.0 && (v.bbox.diagonal() / thick) > 500.0) is_ut_vol[v.id.value] = true;
    }
    std::string narrow_tags;
    double min_w = std::numeric_limits<double>::infinity();
    const double w_lo = std::max(2.0, plan.global_max * 0.006);
    const double w_hi = std::min(8.0, plan.global_max * 0.15);
    for (std::size_t si = 0; si < model.surfaces().size(); ++si) {
      const auto& s = model.surfaces()[si];
      if ((s.fwd_vol.valid() && is_ut_vol[s.fwd_vol.value]) ||
          (s.rev_vol.valid() && is_ut_vol[s.rev_vol.value])) continue;
      const TopoDS_Face face = model.face_shape(s.id);
      if (face.IsNull()) continue;
      GProp_GProps lp;
      double perim = 0.0;
      for (TopExp_Explorer ex(face, TopAbs_EDGE); ex.More(); ex.Next()) {
        BRepGProp::LinearProperties(ex.Current(), lp);
        perim += lp.Mass();
      }
      const double w_est = (perim > 0.0) ? (2.0 * s.area / perim) : 0.0;
      if (w_est >= w_lo && w_est <= w_hi && (s.bbox.diagonal() / w_est) <= 600.0) {
        min_w = std::min(min_w, w_est);
        if (!narrow_tags.empty()) narrow_tags += ",";
        narrow_tags += std::to_string(si + 1);
      }
    }
    if (!narrow_tags.empty() && std::isfinite(min_w)) {
      has_fields = true;
      const double h_strip = std::clamp(min_w * 1.25, 4.8, 7.5);
      out << "Field[" << field_id << "] = Distance;\n"
          << "Field[" << field_id << "].SurfacesList = {" << narrow_tags << "};\n"
          << "Field[" << field_id << "].CurvesList = {Abs(Boundary{ Surface{" << narrow_tags << "}; })};\n"
          << "Field[" << field_id << "].Sampling = 20;\n"
          << "Field[" << (field_id + 1) << "] = Threshold;\n"
          << "Field[" << (field_id + 1) << "].InField = " << field_id << ";\n"
          << "Field[" << (field_id + 1) << "].SizeMin = " << h_strip << ";\n"
          << "Field[" << (field_id + 1) << "].SizeMax = " << plan.global_max << ";\n"
          << "Field[" << (field_id + 1) << "].DistMin = " << (h_strip * 0.5) << ";\n"
          << "Field[" << (field_id + 1) << "].DistMax = " << std::min(plan.global_max, h_strip * 3.0) << ";\n"
          << "Field[" << (field_id + 1) << "].Sigmoid = 1;\n"
          << "c_fields() += {" << (field_id + 1) << "};\n";
      field_id += 2;
    }
  }
  for (const auto& [sid, ov] : spec.per_surface) {
    if (const auto* s = model.find_surface(sid)) emit_bbox_restrict("Surface", "ms_" + std::to_string(field_id), s->bbox, ov, true);
  }
  for (const auto& [cid, ov] : spec.per_curve) {
    for (const auto& c : model.curves()) if (c.id == cid) { emit_bbox_restrict("Curve", "mc_" + std::to_string(field_id), c.bbox, ov, false); break; }
  }
  for (const auto& hs : spec.hotspots) {
    if (hs.radius <= 0.0 || hs.mesh_size <= 0.0) continue;
    has_fields = true;
    out << "Field[" << field_id << "] = Ball;\n"
        << "Field[" << field_id << "].VIn = " << hs.mesh_size << ";\n"
        << "Field[" << field_id << "].VOut = " << plan.global_max << ";\n"
        << "Field[" << field_id << "].Radius = " << hs.radius << ";\n"
        << "Field[" << field_id << "].Thickness = " << hs.radius << ";\n"
        << "Field[" << field_id << "].XCenter = " << hs.center.x << ";\n"
        << "Field[" << field_id << "].YCenter = " << hs.center.y << ";\n"
        << "Field[" << field_id << "].ZCenter = " << hs.center.z << ";\n"
        << "c_fields() += {" << field_id << "};\n";
    ++field_id;
  }
  for (const auto& r : spec.regions) {
    const double vin = (r.max_mesh_size > 0.0) ? r.max_mesh_size : r.min_mesh_size;
    if (vin <= 0.0) continue;
    const double thick = (r.thickness > 0.0) ? r.thickness
                                             : std::max(vin, std::max(r.radius, r.size.x) * 0.5);
    int shape_fid = -1;
    if (r.shape == RefinementRegionShape::Sphere && r.radius > 0.0) {
      shape_fid = field_id++;
      out << "Field[" << shape_fid << "] = Ball;\n"
          << "Field[" << shape_fid << "].VIn = " << vin << ";\n"
          << "Field[" << shape_fid << "].VOut = " << plan.global_max << ";\n"
          << "Field[" << shape_fid << "].Radius = " << r.radius << ";\n"
          << "Field[" << shape_fid << "].Thickness = " << thick << ";\n"
          << "Field[" << shape_fid << "].XCenter = " << r.center.x << ";\n"
          << "Field[" << shape_fid << "].YCenter = " << r.center.y << ";\n"
          << "Field[" << shape_fid << "].ZCenter = " << r.center.z << ";\n";
    } else if (r.shape == RefinementRegionShape::Box) {
      const double hx = 0.5 * std::max(1e-6, r.size.x);
      const double hy = 0.5 * std::max(1e-6, r.size.y);
      const double hz = 0.5 * std::max(1e-6, r.size.z);
      shape_fid = field_id++;
      out << "Field[" << shape_fid << "] = Box;\n"
          << "Field[" << shape_fid << "].VIn = " << vin << ";\n"
          << "Field[" << shape_fid << "].VOut = " << plan.global_max << ";\n"
          << "Field[" << shape_fid << "].Thickness = " << thick << ";\n"
          << "Field[" << shape_fid << "].XMin = " << (r.center.x - hx) << ";\n"
          << "Field[" << shape_fid << "].XMax = " << (r.center.x + hx) << ";\n"
          << "Field[" << shape_fid << "].YMin = " << (r.center.y - hy) << ";\n"
          << "Field[" << shape_fid << "].YMax = " << (r.center.y + hy) << ";\n"
          << "Field[" << shape_fid << "].ZMin = " << (r.center.z - hz) << ";\n"
          << "Field[" << shape_fid << "].ZMax = " << (r.center.z + hz) << ";\n";
    } else if (r.shape == RefinementRegionShape::Cylinder && r.radius > 0.0) {
      Vec3 ax = normalized(r.axis);
      if (length_sq(ax) < 1e-12) ax = Vec3{0.0, 0.0, 1.0};
      const double half_len = 0.5 * std::max(r.radius * 2.0, r.size.y > 0.0 ? r.size.y : r.radius * 2.0);
      const Vec3 a = ax * half_len;
      shape_fid = field_id++;
      out << "Field[" << shape_fid << "] = Cylinder;\n"
          << "Field[" << shape_fid << "].VIn = " << vin << ";\n"
          << "Field[" << shape_fid << "].VOut = " << plan.global_max << ";\n"
          << "Field[" << shape_fid << "].Radius = " << r.radius << ";\n"
          << "Field[" << shape_fid << "].XCenter = " << r.center.x << ";\n"
          << "Field[" << shape_fid << "].YCenter = " << r.center.y << ";\n"
          << "Field[" << shape_fid << "].ZCenter = " << r.center.z << ";\n"
          << "Field[" << shape_fid << "].XAxis = " << a.x << ";\n"
          << "Field[" << shape_fid << "].YAxis = " << a.y << ";\n"
          << "Field[" << shape_fid << "].ZAxis = " << a.z << ";\n";
    } else if (r.shape == RefinementRegionShape::Painted && !r.points.empty()) {
      const auto cl = cluster_painted_points(r.points, std::max(vin, r.radius));
      const double ball_r = std::max(1e-6, cl.cover_radius);
      const double ball_t = (r.thickness > 0.0) ? r.thickness : std::max(vin, ball_r * 0.35);
      std::string grp_list;
      for (const Vec3& q : cl.pts) {
        const int bf = field_id++;
        out << "Field[" << bf << "] = Ball;\n"
            << "Field[" << bf << "].VIn = " << vin << ";\n"
            << "Field[" << bf << "].VOut = " << plan.global_max << ";\n"
            << "Field[" << bf << "].Radius = " << ball_r << ";\n"
            << "Field[" << bf << "].Thickness = " << ball_t << ";\n"
            << "Field[" << bf << "].XCenter = " << q.x << ";\n"
            << "Field[" << bf << "].YCenter = " << q.y << ";\n"
            << "Field[" << bf << "].ZCenter = " << q.z << ";\n";
        if (!grp_list.empty()) grp_list += ",";
        grp_list += std::to_string(bf);
      }
      shape_fid = field_id++;
      out << "Field[" << shape_fid << "] = Min;\nField[" << shape_fid << "].FieldsList = {" << grp_list << "};\n";
    }
    if (shape_fid < 0) continue;
    has_fields = true;
    if (r.scoped_only && (!r.scope_volumes.empty() || !r.scope_surfaces.empty())) {
      std::string vtags;
      for (std::uint32_t vid : r.scope_volumes) {
        for (std::size_t vi = 0; vi < model.volumes().size(); ++vi) {
          if (model.volumes()[vi].id.value == vid) {
            if (!vtags.empty()) vtags += ",";
            vtags += std::to_string(vi + 1);
            break;
          }
        }
      }
      const std::string svar = "rs_reg_" + std::to_string(field_id);
      out << svar << "() = {};\n";
      if (!vtags.empty()) out << svar << "() += Abs(Boundary{ Volume{" << vtags << "}; });\n";
      for (std::uint32_t sid : r.scope_surfaces) {
        if (const auto* s = model.find_surface(SurfaceId{sid})) {
          out << svar << "() += Surface In BoundingBox{" << (s->bbox.lo.x - pad) << ", "
              << (s->bbox.lo.y - pad) << ", " << (s->bbox.lo.z - pad) << ", " << (s->bbox.hi.x + pad)
              << ", " << (s->bbox.hi.y + pad) << ", " << (s->bbox.hi.z + pad) << "};\n";
        }
      }
      const int rfid = field_id++;
      out << "If (!" << vtags.empty() << " || #" << svar << "() > 0)\n"
          << "  Field[" << rfid << "] = Restrict;\n"
          << "  Field[" << rfid << "].InField = " << shape_fid << ";\n";
      if (!vtags.empty()) out << "  Field[" << rfid << "].VolumesList = {" << vtags << "};\n";
      out << "  If (#" << svar << "() > 0)\n"
          << "    Field[" << rfid << "].SurfacesList = {" << svar << "()};\n"
          << "    Field[" << rfid << "].CurvesList = {Abs(Boundary{ Surface{" << svar << "()}; })};\n"
          << "  EndIf\n"
          << "  c_fields() += {" << rfid << "};\n"
          << "EndIf\n";
    } else {
      // Restrict overlapping-all regions to overlapping CAD volumes so unrelated solids skip Field eval
      std::string vtags;
      std::size_t n_ov = 0;
      RefinementRegion padded = r;
      padded.thickness = std::max(r.thickness, thick);
      for (std::size_t vi = 0; vi < model.volumes().size(); ++vi) {
        if (refinement_region_overlaps_bbox(padded, model.volumes()[vi].bbox)) {
          if (!vtags.empty()) vtags += ",";
          vtags += std::to_string(vi + 1);
          ++n_ov;
        }
      }
      if (!vtags.empty() && n_ov < model.volumes().size()) {
        const std::string svar = "rs_reg_" + std::to_string(field_id);
        const int rfid = field_id++;
        out << svar << "() = Abs(Boundary{ Volume{" << vtags << "}; });\n"
            << "Field[" << rfid << "] = Restrict;\n"
            << "Field[" << rfid << "].InField = " << shape_fid << ";\n"
            << "Field[" << rfid << "].VolumesList = {" << vtags << "};\n"
            << "Field[" << rfid << "].SurfacesList = {" << svar << "()};\n"
            << "Field[" << rfid << "].CurvesList = {Abs(Boundary{ Surface{" << svar << "()}; })};\n"
            << "c_fields() += {" << rfid << "};\n";
      } else {
        out << "c_fields() += {" << shape_fid << "};\n";
      }
    }
  }
  if (has_fields) {
    out << "If (#c_fields() > 0)\n  Field[" << field_id << "] = Min;\n  Field[" << field_id
        << "].FieldsList = {c_fields()};\n  Background Field = " << field_id << ";\nEndIf\n";
  }
}

}  // namespace detail
}  // namespace meshx
