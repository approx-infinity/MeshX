// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/fem/fem_mesh.hpp"
#include "meshx/facet/faceting.hpp"

#include <BRep_Tool.hxx>
#include <GeomAPI_ProjectPointOnCurve.hxx>
#include <GeomAPI_ProjectPointOnSurf.hxx>
#include <Geom_Curve.hxx>
#include <Geom_Surface.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <gp_Pnt.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace meshx {
namespace {

std::uint64_t edge_key(std::uint32_t a, std::uint32_t b) {
  return (static_cast<std::uint64_t>(std::min(a, b)) << 32) | std::max(a, b);
}

double tet_det(const std::vector<Vec3>& nodes,
               std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
  return dot(nodes[b] - nodes[a], cross(nodes[c] - nodes[a], nodes[d] - nodes[a]));
}

constexpr int kTetEdgeVerts[6][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}};

// Valid directly-splittable 6-bit edge masks: 0, 1, all 2-edge, 3-face, 3-star, and 6-all.
bool is_valid_tet_mask(int mask) {
  const int cnt = __builtin_popcount(static_cast<unsigned>(mask));
  if (cnt <= 2 || cnt == 6) return true;
  if (cnt != 3) return false;
  // 4 face masks: (0,1,3), (0,2,4), (1,2,5), (3,4,5)
  // 4 star masks: (0,1,2), (0,3,4), (1,3,5), (2,4,5)
  constexpr int kValid3[8] = {
      (1 << 0) | (1 << 1) | (1 << 3), (1 << 0) | (1 << 2) | (1 << 4),
      (1 << 1) | (1 << 2) | (1 << 5), (1 << 3) | (1 << 4) | (1 << 5),
      (1 << 0) | (1 << 1) | (1 << 2), (1 << 0) | (1 << 3) | (1 << 4),
      (1 << 1) | (1 << 3) | (1 << 5), (1 << 2) | (1 << 4) | (1 << 5),
  };
  for (int m : kValid3) if (mask == m) return true;
  return false;
}

// Canonical split of a triangle (a, b, c) matching volume tet faces unconditionally.
void split_tri_canonical(const std::array<std::uint32_t, 3>& t,
                         const std::unordered_map<std::uint64_t, std::uint32_t>& mids,
                         std::vector<std::array<std::uint32_t, 3>>& out) {
  auto find_mid = [&](std::uint32_t u, std::uint32_t v) -> std::int64_t {
    auto it = mids.find(edge_key(u, v));
    return (it != mids.end()) ? static_cast<std::int64_t>(it->second) : -1;
  };
  const std::uint32_t a = t[0], b = t[1], c = t[2];
  const std::int64_t m0 = find_mid(a, b), m1 = find_mid(b, c), m2 = find_mid(c, a);
  const int mask = (m0 >= 0 ? 1 : 0) | (m1 >= 0 ? 2 : 0) | (m2 >= 0 ? 4 : 0);
  if (mask == 0) { out.push_back(t); return; }
  if (mask == 7) {
    const auto p0 = static_cast<std::uint32_t>(m0);
    const auto p1 = static_cast<std::uint32_t>(m1);
    const auto p2 = static_cast<std::uint32_t>(m2);
    out.push_back({a, p0, p2}); out.push_back({p0, b, p1});
    out.push_back({p2, p1, c}); out.push_back({p0, p1, p2});
    return;
  }
  if (mask == 1 || mask == 2 || mask == 4) {
    const std::uint32_t v0 = (mask == 1) ? a : ((mask == 2) ? b : c);
    const std::uint32_t v1 = (mask == 1) ? b : ((mask == 2) ? c : a);
    const std::uint32_t v2 = (mask == 1) ? c : ((mask == 2) ? a : b);
    const auto m = static_cast<std::uint32_t>((mask == 1) ? m0 : ((mask == 2) ? m1 : m2));
    out.push_back({v0, m, v2}); out.push_back({m, v1, v2});
    return;
  }
  // 2 split edges: rotate so unsplit base edge is (q, r) with shared apex p.
  std::uint32_t p = a, q = b, r = c;
  std::uint32_t mpq = 0, mpr = 0;
  if (mask == 3) { p = b; q = c; r = a; mpq = static_cast<std::uint32_t>(m1); mpr = static_cast<std::uint32_t>(m0); }
  else if (mask == 6) { p = c; q = a; r = b; mpq = static_cast<std::uint32_t>(m2); mpr = static_cast<std::uint32_t>(m1); }
  else { p = a; q = b; r = c; mpq = static_cast<std::uint32_t>(m0); mpr = static_cast<std::uint32_t>(m2); }
  out.push_back({p, mpq, mpr});
  if (q < r) { out.push_back({mpq, q, mpr}); out.push_back({q, r, mpr}); }
  else       { out.push_back({mpq, q, r});   out.push_back({mpq, r, mpr}); }
}

void emit_pos_tet(const std::vector<Vec3>& nodes,
                  std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d,
                  std::vector<std::array<std::uint32_t, 4>>& out) {
  if (tet_det(nodes, a, b, c, d) < 0.0) std::swap(b, c);
  out.push_back({a, b, c, d});
}

void split_tet_conformal(const std::array<std::uint32_t, 4>& tet,
                         int mask,
                         const std::unordered_map<std::uint64_t, std::uint32_t>& mids,
                         const std::vector<Vec3>& nodes,
                         std::vector<std::array<std::uint32_t, 4>>& out) {
  if (mask == 0) { out.push_back(tet); return; }
  std::uint32_t em[6]{};
  for (int e = 0; e < 6; ++e) {
    if (mask & (1 << e)) em[e] = mids.at(edge_key(tet[kTetEdgeVerts[e][0]], tet[kTetEdgeVerts[e][1]]));
  }
  const int cnt = __builtin_popcount(static_cast<unsigned>(mask));
  if (cnt == 1) {
    for (int e = 0; e < 6; ++e) {
      if (!(mask & (1 << e))) continue;
      const int u = kTetEdgeVerts[e][0], v = kTetEdgeVerts[e][1];
      int opp[2]{}, oi = 0;
      for (int i = 0; i < 4; ++i) if (i != u && i != v) opp[oi++] = i;
      emit_pos_tet(nodes, tet[u], em[e], tet[opp[0]], tet[opp[1]], out);
      emit_pos_tet(nodes, em[e], tet[v], tet[opp[0]], tet[opp[1]], out);
      return;
    }
  }
  if (cnt == 2) {
    // Opposite pairs: (0,5), (1,4), (2,3)
    constexpr int kOpp[3][2] = {{0, 5}, {1, 4}, {2, 3}};
    for (const auto& op : kOpp) {
      if (mask == ((1 << op[0]) | (1 << op[1]))) {
        const std::uint32_t a = tet[kTetEdgeVerts[op[0]][0]], b = tet[kTetEdgeVerts[op[0]][1]];
        const std::uint32_t c = tet[kTetEdgeVerts[op[1]][0]], d = tet[kTetEdgeVerts[op[1]][1]];
        const std::uint32_t mab = em[op[0]], mcd = em[op[1]];
        emit_pos_tet(nodes, a, mab, c, mcd, out);
        emit_pos_tet(nodes, a, mab, mcd, d, out);
        emit_pos_tet(nodes, mab, b, c, mcd, out);
        emit_pos_tet(nodes, mab, b, mcd, d, out);
        return;
      }
    }
    // Otherwise 2 adjacent edges lie on 1 face; extrude canonical 2-edge face split to apex.
    constexpr int kFaces[4][4] = {{0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 3, 1}, {1, 2, 3, 0}};
    constexpr int kFaceEdges[4] = {
        (1 << 0) | (1 << 1) | (1 << 3), (1 << 0) | (1 << 2) | (1 << 4),
        (1 << 1) | (1 << 2) | (1 << 5), (1 << 3) | (1 << 4) | (1 << 5)};
    for (int fi = 0; fi < 4; ++fi) {
      if ((mask & kFaceEdges[fi]) == mask) {
        std::vector<std::array<std::uint32_t, 3>> ftris;
        split_tri_canonical({tet[kFaces[fi][0]], tet[kFaces[fi][1]], tet[kFaces[fi][2]]}, mids, ftris);
        const std::uint32_t apex = tet[kFaces[fi][3]];
        for (const auto& ft : ftris) emit_pos_tet(nodes, ft[0], ft[1], ft[2], apex, out);
        return;
      }
    }
  }
  if (cnt == 3) {
    constexpr int kFaces[4][4] = {{0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 3, 1}, {1, 2, 3, 0}};
    constexpr int kFaceEdges[4] = {
        (1 << 0) | (1 << 1) | (1 << 3), (1 << 0) | (1 << 2) | (1 << 4),
        (1 << 1) | (1 << 2) | (1 << 5), (1 << 3) | (1 << 4) | (1 << 5)};
    for (int fi = 0; fi < 4; ++fi) {
      if (mask == kFaceEdges[fi]) {
        std::vector<std::array<std::uint32_t, 3>> ftris;
        split_tri_canonical({tet[kFaces[fi][0]], tet[kFaces[fi][1]], tet[kFaces[fi][2]]}, mids, ftris);
        const std::uint32_t apex = tet[kFaces[fi][3]];
        for (const auto& ft : ftris) emit_pos_tet(nodes, ft[0], ft[1], ft[2], apex, out);
        return;
      }
    }
    // Star at corner v_top: edges to 3 base vertices sorted by global ID.
    for (int ci = 0; ci < 4; ++ci) {
      int star_mask = 0;
      for (int e = 0; e < 6; ++e) {
        if (kTetEdgeVerts[e][0] == ci || kTetEdgeVerts[e][1] == ci) star_mask |= (1 << e);
      }
      if (mask != star_mask) continue;
      struct Pair { std::uint32_t q, p; };
      std::array<Pair, 3> pr{};
      int pi = 0;
      for (int j = 0; j < 4; ++j) {
        if (j == ci) continue;
        pr[pi++] = {tet[j], mids.at(edge_key(tet[ci], tet[j]))};
      }
      std::sort(pr.begin(), pr.end(), [](const Pair& x, const Pair& y) { return x.q < y.q; });
      emit_pos_tet(nodes, tet[ci], pr[0].p, pr[1].p, pr[2].p, out);
      emit_pos_tet(nodes, pr[0].q, pr[0].p, pr[1].p, pr[2].p, out);
      emit_pos_tet(nodes, pr[0].q, pr[1].q, pr[1].p, pr[2].p, out);
      emit_pos_tet(nodes, pr[0].q, pr[1].q, pr[2].q, pr[2].p, out);
      return;
    }
  }
  // k == 6 (Red 1:8 with shortest internal octahedral diagonal)
  const std::uint32_t m01 = em[0], m02 = em[1], m03 = em[2], m12 = em[3], m13 = em[4], m23 = em[5];
  emit_pos_tet(nodes, tet[0], m01, m02, m03, out);
  emit_pos_tet(nodes, m01, tet[1], m12, m13, out);
  emit_pos_tet(nodes, m02, m12, tet[2], m23, out);
  emit_pos_tet(nodes, m03, m13, m23, tet[3], out);
  const double d0 = length_sq(nodes[m01] - nodes[m23]);
  const double d1 = length_sq(nodes[m02] - nodes[m13]);
  const double d2 = length_sq(nodes[m03] - nodes[m12]);
  if (d0 <= d1 && d0 <= d2) {
    emit_pos_tet(nodes, m01, m23, m02, m03, out); emit_pos_tet(nodes, m01, m23, m03, m13, out);
    emit_pos_tet(nodes, m01, m23, m13, m12, out); emit_pos_tet(nodes, m01, m23, m12, m02, out);
  } else if (d1 <= d2) {
    emit_pos_tet(nodes, m02, m13, m01, m03, out); emit_pos_tet(nodes, m02, m13, m03, m23, out);
    emit_pos_tet(nodes, m02, m13, m23, m12, out); emit_pos_tet(nodes, m02, m13, m12, m01, out);
  } else {
    emit_pos_tet(nodes, m03, m12, m01, m02, out); emit_pos_tet(nodes, m03, m12, m02, m23, out);
    emit_pos_tet(nodes, m03, m12, m23, m13, out); emit_pos_tet(nodes, m03, m12, m13, m01, out);
  }
}

Vec3 snap_edge_midpoint(const Vec3& pu, const Vec3& pv, const Vec3& flat_mid,
                        const std::vector<std::size_t>& inc_surfs,
                        const FacetModel& mesh, const geom::Model* cad) {
  if (!cad || inc_surfs.empty()) return flat_mid;
  if (inc_surfs.size() >= 2) {
    // Boundary curve edge: project onto closest TopoDS_Edge of the first incident face.
    const TopoDS_Face f0 = cad->face_shape(SurfaceId{mesh.surfaces[inc_surfs[0]].global_id});
    if (!f0.IsNull()) {
      double best_score = std::numeric_limits<double>::infinity();
      Vec3 best_pt = flat_mid;
      for (TopExp_Explorer ex(f0, TopAbs_EDGE); ex.More(); ex.Next()) {
        const TopoDS_Edge edge = TopoDS::Edge(ex.Current());
        if (BRep_Tool::Degenerated(edge)) continue;
        Standard_Real f = 0.0, l = 0.0;
        Handle(Geom_Curve) gc = BRep_Tool::Curve(edge, f, l);
        if (gc.IsNull()) continue;
        GeomAPI_ProjectPointOnCurve pu_p(gp_Pnt(pu.x, pu.y, pu.z), gc);
        GeomAPI_ProjectPointOnCurve pv_p(gp_Pnt(pv.x, pv.y, pv.z), gc);
        GeomAPI_ProjectPointOnCurve pm_p(gp_Pnt(flat_mid.x, flat_mid.y, flat_mid.z), gc);
        if (pu_p.NbPoints() == 0 || pv_p.NbPoints() == 0 || pm_p.NbPoints() == 0) continue;
        const double sc = pu_p.LowerDistance() + pv_p.LowerDistance();
        if (sc < best_score) {
          best_score = sc;
          const gp_Pnt np = pm_p.NearestPoint();
          best_pt = Vec3{np.X(), np.Y(), np.Z()};
        }
      }
      if (best_score < length(pv - pu) * 0.35) return best_pt;
    }
  }
  const TopoDS_Face face = cad->face_shape(SurfaceId{mesh.surfaces[inc_surfs[0]].global_id});
  if (face.IsNull()) return flat_mid;
  Handle(Geom_Surface) gs = BRep_Tool::Surface(face);
  if (gs.IsNull()) return flat_mid;
  GeomAPI_ProjectPointOnSurf proj(gp_Pnt(flat_mid.x, flat_mid.y, flat_mid.z), gs);
  if (!proj.IsDone() || proj.NbPoints() == 0) return flat_mid;
  const gp_Pnt np = proj.NearestPoint();
  return Vec3{np.X(), np.Y(), np.Z()};
}

}  // namespace

std::size_t adaptive_conformal_refine_fem(FacetModel& mesh,
                                          const geom::Model* cad,
                                          const std::set<std::size_t>& target_vols,
                                          const AutoRefineOptions& opts) {
  if (target_vols.empty() || mesh.volumes.empty() || mesh.nodes.empty()) return 0;
  const bool had_order2 = (mesh.elem_order == 2);
  if (had_order2) {
    for (auto& s : mesh.surfaces) s.tri6.clear();
    for (auto& v : mesh.volumes) v.tet10.clear();
    mesh.elem_order = 1;
  }

  double max_diag = 1.0;
  if (cad) max_diag = std::max(1e-6, cad->bbox().diagonal());
  const double floor_len = (opts.min_size_floor > 0.0) ? opts.min_size_floor : (max_diag * 1e-4);

  std::unordered_map<std::uint64_t, std::vector<std::size_t>> edge_surfs;
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    for (const auto& t : mesh.surfaces[si].tris) {
      for (int e = 0; e < 3; ++e) {
        auto& vec = edge_surfs[edge_key(t[e], t[(e + 1) % 3])];
        if (std::find(vec.begin(), vec.end(), si) == vec.end()) vec.push_back(si);
      }
    }
  }

  std::unordered_set<std::uint64_t> marked;
  std::size_t cur_tets = total_tetrahedra(mesh);
  for (std::size_t vi : target_vols) {
    if (vi >= mesh.volumes.size()) continue;
    const auto& vol = mesh.volumes[vi];
    double vol_floor = floor_len;
    bool high_vol_err = false;
    const geom::VolumeInfo* gv = cad ? cad->find_volume(VolumeId{vol.global_id}) : nullptr;
    double cad_aspect = 0.0;
    if (gv != nullptr) {
      const double cad_v = gv->volume;
      const double fac_v = volume_signed_volume(mesh, static_cast<std::uint32_t>(vi));
      if (cad_v > 1e-15 && std::abs(fac_v - cad_v) / cad_v > opts.max_rel_volume_error) high_vol_err = true;
      double s_area = 0.0;
      for (std::uint32_t si : vol.surf_indices) {
        if (si < mesh.surfaces.size()) {
          if (const auto* gs = cad->find_surface(SurfaceId{mesh.surfaces[si].global_id})) s_area += gs->area;
        }
      }
      const double thick = (s_area > 0.0) ? (2.0 * cad_v / s_area) : 0.0;
      if (thick > 0.0) cad_aspect = gv->bbox.diagonal() / thick;
    }
    const bool skip_poor_sj = (cad_aspect > 500.0);
    for (const auto& t : vol.tets) {
      if (skip_poor_sj) break;
      if (opts.max_total_elements > 0 && cur_tets + marked.size() * 4 >= opts.max_total_elements) break;
      if (t[0] >= mesh.nodes.size() || t[1] >= mesh.nodes.size() ||
          t[2] >= mesh.nodes.size() || t[3] >= mesh.nodes.size()) continue;
      const Vec3& a = mesh.nodes[t[0]], &b = mesh.nodes[t[1]], &c = mesh.nodes[t[2]], &d = mesh.nodes[t[3]];
      const double sj = tet4_scaled_jacobian(a, b, c, d);
      if (sj >= opts.min_scaled_jacobian && sj > 0.0) {
        const double emin = std::min({length(b - a), length(c - a), length(d - a),
                                      length(c - b), length(d - b), length(d - c)});
        const double emax = std::max({length(b - a), length(c - a), length(d - a),
                                      length(c - b), length(d - b), length(d - c)});
        if (emax <= emin * 14.0) continue;
      }
      double best_l2 = 0.0;
      std::uint64_t best_ek = 0;
      for (const auto& ev : kTetEdgeVerts) {
        const double l2 = length_sq(mesh.nodes[t[ev[0]]] - mesh.nodes[t[ev[1]]]);
        if (l2 > best_l2) { best_l2 = l2; best_ek = edge_key(t[ev[0]], t[ev[1]]); }
      }
      if (best_ek != 0 && best_l2 > (vol_floor * 2.0) * (vol_floor * 2.0)) marked.insert(best_ek);
    }
    if (high_vol_err) {
      for (std::uint32_t si : vol.surf_indices) {
        if (si >= mesh.surfaces.size()) continue;
        for (const auto& t : mesh.surfaces[si].tris) {
          for (int e = 0; e < 3; ++e) {
            if (opts.max_total_elements > 0 && cur_tets + marked.size() * 4 >= opts.max_total_elements) break;
            const std::uint32_t u = t[e], v = t[(e + 1) % 3];
            const std::uint64_t ek = edge_key(u, v);
            if (marked.count(ek) != 0) continue;
            if (length(mesh.nodes[v] - mesh.nodes[u]) <= vol_floor * 2.5) continue;
            const Vec3 flat_mid = (mesh.nodes[u] + mesh.nodes[v]) * 0.5;
            const Vec3 snapped = snap_edge_midpoint(mesh.nodes[u], mesh.nodes[v], flat_mid, edge_surfs[ek], mesh, cad);
            if (length(snapped - flat_mid) > vol_floor * 0.2) marked.insert(ek);
          }
        }
      }
    }
  }
  if (marked.empty()) {
    if (had_order2) promote_fem_mesh_to_order2(mesh);
    return 0;
  }

  // Unconditional conformal closure across all volumes (guarantees 0 hanging nodes).
  for (int pass = 0; pass < 32; ++pass) {
    bool changed = false;
    for (const auto& v : mesh.volumes) {
      for (const auto& t : v.tets) {
        int mask = 0;
        for (int e = 0; e < 6; ++e) {
          if (marked.count(edge_key(t[kTetEdgeVerts[e][0]], t[kTetEdgeVerts[e][1]]))) mask |= (1 << e);
        }
        if (!is_valid_tet_mask(mask)) {
          for (int e = 0; e < 6; ++e) {
            if (marked.insert(edge_key(t[kTetEdgeVerts[e][0]], t[kTetEdgeVerts[e][1]])).second) changed = true;
          }
        }
      }
    }
    if (!changed) break;
  }

  std::unordered_map<std::uint64_t, std::uint32_t> mids;
  std::unordered_map<std::uint32_t, std::pair<Vec3, Vec3>> mid_snap_targets;
  mids.reserve(marked.size());
  for (std::uint64_t ek : marked) {
    const std::uint32_t u = static_cast<std::uint32_t>(ek >> 32);
    const std::uint32_t v = static_cast<std::uint32_t>(ek & 0xffffffffu);
    const Vec3 flat_mid = (mesh.nodes[u] + mesh.nodes[v]) * 0.5;
    const std::uint32_t nid = static_cast<std::uint32_t>(mesh.nodes.size());
    Vec3 snapped = flat_mid;
    if (auto it = edge_surfs.find(ek); it != edge_surfs.end() && !it->second.empty()) {
      snapped = snap_edge_midpoint(mesh.nodes[u], mesh.nodes[v], flat_mid, it->second, mesh, cad);
    }
    mesh.nodes.push_back(snapped);
    mids[ek] = nid;
    if (length_sq(snapped - flat_mid) > 1e-24) mid_snap_targets[nid] = {flat_mid, snapped};
  }

  for (auto& s : mesh.surfaces) {
    std::vector<std::array<std::uint32_t, 3>> next;
    next.reserve(s.tris.size());
    for (const auto& t : s.tris) split_tri_canonical(t, mids, next);
    s.tris = std::move(next);
  }

  std::set<std::size_t> touched_vols;
  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    auto& vol = mesh.volumes[vi];
    std::vector<std::array<std::uint32_t, 4>> next;
    next.reserve(vol.tets.size());
    for (const auto& t : vol.tets) {
      int mask = 0;
      for (int e = 0; e < 6; ++e) {
        if (mids.count(edge_key(t[kTetEdgeVerts[e][0]], t[kTetEdgeVerts[e][1]]))) mask |= (1 << e);
      }
      if (mask != 0) touched_vols.insert(vi);
      split_tet_conformal(t, is_valid_tet_mask(mask) ? mask : 0, mids, mesh.nodes, next);
    }
    vol.tets = std::move(next);
  }

  // Positivity & volume-preservation guard for CAD-snapped boundary midpoints.
  if (!mid_snap_targets.empty()) {
    std::unordered_map<std::uint32_t, std::vector<std::pair<std::size_t, std::size_t>>> mid_tets;
    for (std::size_t vi : touched_vols) {
      for (std::size_t ti = 0; ti < mesh.volumes[vi].tets.size(); ++ti) {
        for (auto u : mesh.volumes[vi].tets[ti]) {
          if (mid_snap_targets.count(u)) mid_tets[u].emplace_back(vi, ti);
        }
      }
    }
    for (const auto& [nid, pts] : mid_snap_targets) {
      auto it = mid_tets.find(nid);
      if (it == mid_tets.end()) continue;
      mesh.nodes[nid] = pts.first;
      double flat_min_sj = 1.0, flat_vol = 0.0;
      for (const auto& [vi, ti] : it->second) {
        const auto& t = mesh.volumes[vi].tets[ti];
        flat_vol += std::abs(tet_det(mesh.nodes, t[0], t[1], t[2], t[3]));
        flat_min_sj = std::min(flat_min_sj, tet4_scaled_jacobian(mesh.nodes[t[0]], mesh.nodes[t[1]], mesh.nodes[t[2]], mesh.nodes[t[3]]));
      }
      for (double a : {1.0, 0.5, 0.25, 0.0}) {
        mesh.nodes[nid] = pts.first + (pts.second - pts.first) * a;
        if (a == 0.0) break;
        double min_sj = 1.0, snap_vol = 0.0;
        bool ok = true;
        for (const auto& [vi, ti] : it->second) {
          const auto& t = mesh.volumes[vi].tets[ti];
          const double d = tet_det(mesh.nodes, t[0], t[1], t[2], t[3]);
          if (d <= 1e-24) { ok = false; break; }
          snap_vol += d;
          min_sj = std::min(min_sj, tet4_scaled_jacobian(mesh.nodes[t[0]], mesh.nodes[t[1]], mesh.nodes[t[2]], mesh.nodes[t[3]]));
        }
        if (ok && min_sj + 0.02 >= flat_min_sj &&
            std::abs(snap_vol - flat_vol) <= 0.15 * std::max(1e-12, flat_vol)) break;
      }
    }
  }

  orient_volumes_outward(mesh);
  if (!touched_vols.empty()) {
    optimize_fem_blocks(mesh, cad, std::max(0.20, opts.min_scaled_jacobian + 0.05), &touched_vols, false);
  }
  sync_fem_sets_from_mesh(mesh);
  if (had_order2) promote_fem_mesh_to_order2(mesh);
  return marked.size();
}

}  // namespace meshx
