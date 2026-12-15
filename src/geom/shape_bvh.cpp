// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/geom/shape_bvh.hpp"

#include <BRepBndLib.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <Poly_Triangulation.hxx>
#include <TopAbs_State.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Vertex.hxx>

#include <algorithm>
#include <cmath>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include "meshx/core/bvh.hpp"
#include "meshx/geom/model.hpp"

namespace meshx::geom {
namespace {

BBox shape_exact_bbox(const TopoDS_Shape& shape) {
  Bnd_Box bnd;
  BRepBndLib::AddOptimal(shape, bnd, Standard_False, Standard_False);
  if (bnd.IsVoid()) return BBox{};
  Standard_Real x0, y0, z0, x1, y1, z1;
  bnd.Get(x0, y0, z0, x1, y1, z1);
  return BBox{Vec3{x0, y0, z0}, Vec3{x1, y1, z1}};
}

bool bboxes_overlap(const BBox& a, const BBox& b) {
  return !(a.hi.x < b.lo.x || b.hi.x < a.lo.x ||
           a.hi.y < b.lo.y || b.hi.y < a.lo.y ||
           a.hi.z < b.lo.z || b.hi.z < a.lo.z);
}

bool bbox_contains(const BBox& outer, const BBox& inner, double tol) {
  return inner.lo.x >= outer.lo.x - tol && inner.hi.x <= outer.hi.x + tol &&
         inner.lo.y >= outer.lo.y - tol && inner.hi.y <= outer.hi.y + tol &&
         inner.lo.z >= outer.lo.z - tol && inner.hi.z <= outer.hi.z + tol;
}

double point_tri_dist_sq(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
  const Vec3 ab = b - a;
  const Vec3 ac = c - a;
  const Vec3 ap = p - a;
  const double d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0.0 && d2 <= 0.0) return length_sq(ap);

  const Vec3 bp = p - b;
  const double d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0.0 && d4 <= d3) return length_sq(bp);

  const double vc = d1 * d4 - d3 * d2;
  if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
    const double v = d1 / (d1 - d3);
    return length_sq(p - (a + ab * v));
  }

  const Vec3 cp = p - c;
  const double d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0.0 && d5 <= d6) return length_sq(cp);

  const double vb = d5 * d2 - d1 * d6;
  if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
    const double w = d2 / (d2 - d6);
    return length_sq(p - (a + ac * w));
  }

  const double va = d3 * d6 - d5 * d4;
  if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) {
    const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
    return length_sq(p - (b + (c - b) * w));
  }

  const double denom = 1.0 / (va + vb + vc);
  const Vec3 proj = a + ab * (vb * denom) + ac * (vc * denom);
  return length_sq(p - proj);
}

double seg_seg_dist_sq(const Vec3& p1, const Vec3& q1, const Vec3& p2, const Vec3& q2) {
  const Vec3 d1 = q1 - p1;
  const Vec3 d2 = q2 - p2;
  const Vec3 r = p1 - p2;
  const double a = length_sq(d1), e = length_sq(d2), f = dot(d2, r);
  double s = 0.0, t = 0.0;
  if (a <= 1e-30 && e <= 1e-30) return length_sq(r);
  if (a <= 1e-30) {
    t = std::clamp(f / e, 0.0, 1.0);
  } else {
    const double c = dot(d1, r);
    if (e <= 1e-30) {
      s = std::clamp(-c / a, 0.0, 1.0);
    } else {
      const double b = dot(d1, d2);
      const double denom = a * e - b * b;
      s = (denom != 0.0) ? std::clamp((b * f - c * e) / denom, 0.0, 1.0) : 0.0;
      t = (b * s + f) / e;
      if (t < 0.0) {
        t = 0.0;
        s = std::clamp(-c / a, 0.0, 1.0);
      } else if (t > 1.0) {
        t = 1.0;
        s = std::clamp((b - c) / a, 0.0, 1.0);
      }
    }
  }
  return length_sq((p1 + d1 * s) - (p2 + d2 * t));
}

bool seg_tri_intersects(const Vec3& p, const Vec3& q,
                        const Vec3& a, const Vec3& b, const Vec3& c) {
  const Vec3 dir = q - p;
  const Vec3 e1 = b - a, e2 = c - a;
  const Vec3 h = cross(dir, e2);
  const double det = dot(e1, h);
  if (std::abs(det) < 1e-24) return false;
  const double inv = 1.0 / det;
  const Vec3 s = p - a;
  const double u = dot(s, h) * inv;
  if (u < -1e-9 || u > 1.0 + 1e-9) return false;
  const Vec3 qv = cross(s, e1);
  const double v = dot(dir, qv) * inv;
  if (v < -1e-9 || u + v > 1.0 + 1e-9) return false;
  const double t = dot(e2, qv) * inv;
  return t >= -1e-9 && t <= 1.0 + 1e-9;
}

struct TriRec {
  Vec3 a, b, c;
  double pad = 0.0;
};

double tri_tri_dist_sq(const TriRec& x, const TriRec& y) {
  if (seg_tri_intersects(x.a, x.b, y.a, y.b, y.c) ||
      seg_tri_intersects(x.b, x.c, y.a, y.b, y.c) ||
      seg_tri_intersects(x.c, x.a, y.a, y.b, y.c) ||
      seg_tri_intersects(y.a, y.b, x.a, x.b, x.c) ||
      seg_tri_intersects(y.b, y.c, x.a, x.b, x.c) ||
      seg_tri_intersects(y.c, y.a, x.a, x.b, x.c)) {
    return 0.0;
  }
  double best = point_tri_dist_sq(x.a, y.a, y.b, y.c);
  best = std::min(best, point_tri_dist_sq(x.b, y.a, y.b, y.c));
  best = std::min(best, point_tri_dist_sq(x.c, y.a, y.b, y.c));
  best = std::min(best, point_tri_dist_sq(y.a, x.a, x.b, x.c));
  best = std::min(best, point_tri_dist_sq(y.b, x.a, x.b, x.c));
  best = std::min(best, point_tri_dist_sq(y.c, x.a, x.b, x.c));
  const Vec3 ex[3][2] = {{x.a, x.b}, {x.b, x.c}, {x.c, x.a}};
  const Vec3 ey[3][2] = {{y.a, y.b}, {y.b, y.c}, {y.c, y.a}};
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      best = std::min(best, seg_seg_dist_sq(ex[i][0], ex[i][1], ey[j][0], ey[j][1]));
    }
  }
  return best;
}

struct OwnerBvh {
  BBox overall;
  std::vector<TriRec> tris;
  std::vector<BBox> tri_boxes;
  std::vector<BBox> raw_face_boxes;
  Bvh bvh;

  void build(const TopoDS_Shape& shape, double half_tol) {
    for (TopExp_Explorer fexp(shape, TopAbs_FACE); fexp.More(); fexp.Next()) {
      const TopoDS_Face face = TopoDS::Face(fexp.Current());
      TopLoc_Location loc;
      Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
      const double ftol = BRep_Tool::Tolerance(face);
      if (tri.IsNull() || tri->NbTriangles() == 0) {
        BBox fb = shape_exact_bbox(face);
        fb.pad(ftol + half_tol);
        if (!fb.empty()) {
          raw_face_boxes.push_back(fb);
          overall.expand(fb.lo);
          overall.expand(fb.hi);
        }
        continue;
      }
      const double tri_pad = std::max(0.0, static_cast<double>(tri->Deflection())) + ftol;
      const gp_Trsf trsf = loc.Transformation();
      const int ntri = tri->NbTriangles();
      tris.reserve(tris.size() + static_cast<std::size_t>(ntri));
      tri_boxes.reserve(tri_boxes.size() + static_cast<std::size_t>(ntri));
      for (int ti = 1; ti <= ntri; ++ti) {
        int n1 = 0, n2 = 0, n3 = 0;
        tri->Triangle(ti).Get(n1, n2, n3);
        const gp_Pnt q1 = tri->Node(n1).Transformed(trsf);
        const gp_Pnt q2 = tri->Node(n2).Transformed(trsf);
        const gp_Pnt q3 = tri->Node(n3).Transformed(trsf);
        TriRec rec{Vec3{q1.X(), q1.Y(), q1.Z()},
                   Vec3{q2.X(), q2.Y(), q2.Z()},
                   Vec3{q3.X(), q3.Y(), q3.Z()},
                   tri_pad};
        BBox tb;
        tb.expand(rec.a);
        tb.expand(rec.b);
        tb.expand(rec.c);
        tb.pad(tri_pad + half_tol);
        tris.push_back(rec);
        tri_boxes.push_back(tb);
        overall.expand(tb.lo);
        overall.expand(tb.hi);
      }
    }
    if (!tri_boxes.empty()) bvh.build(tri_boxes);
  }
};

bool owners_within_tol(const OwnerBvh& a, const OwnerBvh& b, double tol) {
  if (a.overall.empty() || b.overall.empty() || !bboxes_overlap(a.overall, b.overall)) {
    return false;
  }
  for (const BBox& ra : a.raw_face_boxes) {
    for (const BBox& rb : b.raw_face_boxes) {
      if (bboxes_overlap(ra, rb)) return true;
    }
    std::vector<std::uint32_t> hits;
    b.bvh.query_box(ra, hits);
    if (!hits.empty()) return true;
  }
  for (const BBox& rb : b.raw_face_boxes) {
    std::vector<std::uint32_t> hits;
    a.bvh.query_box(rb, hits);
    if (!hits.empty()) return true;
  }
  const bool a_smaller = a.tris.size() <= b.tris.size();
  const OwnerBvh& small = a_smaller ? a : b;
  const OwnerBvh& big = a_smaller ? b : a;
  std::vector<std::uint32_t> hits;
  for (std::size_t i = 0; i < small.tris.size(); ++i) {
    hits.clear();
    big.bvh.query_box(small.tri_boxes[i], hits);
    const TriRec& ta = small.tris[i];
    for (std::uint32_t hi : hits) {
      const TriRec& tb = big.tris[hi];
      const double lim = ta.pad + tb.pad + tol;
      if (tri_tri_dist_sq(ta, tb) <= lim * lim) return true;
    }
  }
  return false;
}

bool pick_point_on_solid(const TopoDS_Solid& solid, gp_Pnt& out_pt) {
  for (TopExp_Explorer vexp(solid, TopAbs_VERTEX); vexp.More(); vexp.Next()) {
    out_pt = BRep_Tool::Pnt(TopoDS::Vertex(vexp.Current()));
    return true;
  }
  return false;
}

bool point_strictly_inside_solid(const TopoDS_Solid& container,
                                 const gp_Pnt& pt,
                                 double tol) {
  BRepClass3d_SolidClassifier clf(container, pt, std::max(1e-7, tol));
  return clf.State() == TopAbs_IN;
}

std::vector<std::pair<std::size_t, std::size_t>> collect_owner_pairs(
    const std::vector<OwnerBvh>& owners, double tol) {
  std::vector<BBox> outer_boxes;
  outer_boxes.reserve(owners.size());
  for (const auto& o : owners) outer_boxes.push_back(o.overall);
  Bvh outer_bvh;
  outer_bvh.build(outer_boxes);
  std::vector<std::pair<std::size_t, std::size_t>> out;
  for (const auto& [ia, ib] : outer_bvh.overlapping_pairs(outer_boxes)) {
    if (owners_within_tol(owners[ia], owners[ib], tol)) {
      out.emplace_back(std::min<std::size_t>(ia, ib), std::max<std::size_t>(ia, ib));
    }
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

}  // namespace

void ensure_coarse_triangulation(const TopoDS_Shape& shape, double deflection) {
  if (shape.IsNull()) return;
  BRep_Builder builder;
  TopoDS_Compound missing;
  builder.MakeCompound(missing);
  std::size_t missing_count = 0;

  for (TopExp_Explorer fexp(shape, TopAbs_FACE); fexp.More(); fexp.Next()) {
    const TopoDS_Face face = TopoDS::Face(fexp.Current());
    TopLoc_Location loc;
    Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
    if (tri.IsNull() || tri->NbTriangles() == 0) {
      builder.Add(missing, face);
      ++missing_count;
    }
  }
  if (missing_count == 0) return;

  double defl = deflection;
  if (defl <= 0.0) {
    const double diag = shape_exact_bbox(shape).diagonal();
    defl = std::clamp(diag * 0.0004, 0.1, 0.5);
  }
  BRepMesh_IncrementalMesh mesher(missing, defl, Standard_False, 0.5, Standard_True);
  mesher.Perform();
}

std::vector<std::pair<std::size_t, std::size_t>> find_candidate_surface_pairs(
    const std::vector<TopoDS_Shape>& shapes, double proximity_tol) {
  if (shapes.size() < 2) return {};
  const double tol = std::max(0.0, proximity_tol);
  const double half_tol = tol * 0.5;
  std::vector<OwnerBvh> owners(shapes.size());
  for (std::size_t i = 0; i < shapes.size(); ++i) {
    if (!shapes[i].IsNull()) owners[i].build(shapes[i], half_tol);
  }
  return collect_owner_pairs(owners, tol);
}

std::vector<std::pair<std::size_t, std::size_t>> find_candidate_solid_pairs(
    const Model& model, double proximity_tol, bool check_containment) {
  const auto& vols = model.volumes();
  if (vols.size() < 2) return {};
  ensure_coarse_triangulation(model.compound());

  const double tol = std::max(0.0, proximity_tol);
  const double half_tol = tol * 0.5;
  std::vector<OwnerBvh> owners(vols.size());
  for (std::size_t i = 0; i < vols.size(); ++i) {
    const TopoDS_Solid s = model.solid_shape(vols[i].id);
    if (!s.IsNull()) owners[i].build(s, half_tol);
  }

  auto surface_pairs = collect_owner_pairs(owners, tol);
  if (!check_containment) return surface_pairs;

  std::vector<BBox> solid_boxes;
  solid_boxes.reserve(vols.size());
  for (const auto& v : vols) {
    BBox b = v.bbox;
    b.pad(half_tol);
    solid_boxes.push_back(b);
  }
  Bvh coarse_bvh;
  coarse_bvh.build(solid_boxes);

  std::vector<std::pair<std::size_t, std::size_t>> extra;
  for (const auto& [ia_raw, ib_raw] : coarse_bvh.overlapping_pairs(solid_boxes)) {
    const std::pair<std::size_t, std::size_t> key{
        std::min<std::size_t>(ia_raw, ib_raw),
        std::max<std::size_t>(ia_raw, ib_raw)};
    if (std::binary_search(surface_pairs.begin(), surface_pairs.end(), key)) continue;
    const BBox& ba = vols[key.first].bbox;
    const BBox& bb = vols[key.second].bbox;
    const bool a_in_b = bbox_contains(bb, ba, tol);
    const bool b_in_a = bbox_contains(ba, bb, tol);
    if (!a_in_b && !b_in_a) continue;

    const TopoDS_Solid sa = model.solid_shape(vols[key.first].id);
    const TopoDS_Solid sb = model.solid_shape(vols[key.second].id);
    if (sa.IsNull() || sb.IsNull()) continue;
    bool contained = false;
    gp_Pnt pt;
    if (a_in_b && pick_point_on_solid(sa, pt)) {
      contained = point_strictly_inside_solid(sb, pt, tol);
    }
    if (!contained && b_in_a && pick_point_on_solid(sb, pt)) {
      contained = point_strictly_inside_solid(sa, pt, tol);
    }
    if (contained) extra.push_back(key);
  }
  if (!extra.empty()) {
    surface_pairs.insert(surface_pairs.end(), extra.begin(), extra.end());
    std::sort(surface_pairs.begin(), surface_pairs.end());
    surface_pairs.erase(std::unique(surface_pairs.begin(), surface_pairs.end()),
                        surface_pairs.end());
  }
  return surface_pairs;
}

}  // namespace meshx::geom
