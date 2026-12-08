// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/fem/fem_mesh.hpp"

#include <BRep_Tool.hxx>
#include <GeomAPI_ProjectPointOnSurf.hxx>
#include <Geom_Surface.hxx>
#include <gp_Pnt.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace meshx {
namespace {

double tet_det(const std::vector<Vec3>& nodes,
               std::uint32_t a, std::uint32_t b,
               std::uint32_t c, std::uint32_t d) {
  return dot(nodes[b] - nodes[a], cross(nodes[c] - nodes[a], nodes[d] - nodes[a]));
}

double tet_sj(const std::vector<Vec3>& nodes, const std::array<std::uint32_t, 4>& t) {
  return tet4_scaled_jacobian(nodes[t[0]], nodes[t[1]], nodes[t[2]], nodes[t[3]]);
}

double tet_opt_score(const std::vector<Vec3>& nodes, const std::array<std::uint32_t, 4>& t) {
  return fem_tet_quality_score(nodes[t[0]], nodes[t[1]], nodes[t[2]], nodes[t[3]]);
}

std::uint64_t undir_edge_key(std::uint32_t a, std::uint32_t b) {
  return (static_cast<std::uint64_t>(std::min(a, b)) << 32) | std::max(a, b);
}

struct FaceKey {
  std::uint32_t a, b, c;
  bool operator==(const FaceKey& o) const { return a == o.a && b == o.b && c == o.c; }
};
struct FaceKeyHash {
  std::size_t operator()(const FaceKey& k) const {
    return (static_cast<std::size_t>(k.a) * 0x9e3779b97f4a7c15ULL) ^
           (static_cast<std::size_t>(k.b) * 0xbf58476d1ce4e5b9ULL) ^
           (static_cast<std::size_t>(k.c) * 0x94d049bb133111ebULL);
  }
};
FaceKey sorted_face_key(std::uint32_t x, std::uint32_t y, std::uint32_t z) {
  std::array<std::uint32_t, 3> arr{x, y, z};
  std::sort(arr.begin(), arr.end());
  return {arr[0], arr[1], arr[2]};
}

bool order_edge_ring(const std::vector<std::pair<std::uint32_t, std::uint32_t>>& segs,
                     std::vector<std::uint32_t>& cyc) {
  cyc = {segs[0].first, segs[0].second};
  std::vector<bool> used(segs.size(), false);
  used[0] = true;
  while (cyc.size() < segs.size()) {
    bool found = false;
    for (std::size_t s = 1; s < segs.size(); ++s) {
      if (used[s]) continue;
      if (segs[s].first == cyc.back()) {
        cyc.push_back(segs[s].second); used[s] = true; found = true; break;
      }
      if (segs[s].second == cyc.back()) {
        cyc.push_back(segs[s].first); used[s] = true; found = true; break;
      }
    }
    if (!found) return false;
  }
  for (std::size_t s = 1; s < segs.size(); ++s) {
    if (!used[s] && ((segs[s].first == cyc.back() && segs[s].second == cyc.front()) ||
                     (segs[s].second == cyc.back() && segs[s].first == cyc.front()))) {
      return true;
    }
  }
  return false;
}

std::size_t run_interior_edge_flips(const std::vector<Vec3>& nodes,
                                    const std::unordered_set<std::uint64_t>& surf_edges,
                                    std::vector<std::array<std::uint32_t, 4>>& tets,
                                    double quality_threshold) {
  std::vector<bool> active_vert(nodes.size(), false);
  bool any_poor = false;
  for (const auto& t : tets) {
    if (tet_opt_score(nodes, t) < quality_threshold) {
      any_poor = true;
      for (auto x : t) if (x < active_vert.size()) active_vert[x] = true;
    }
  }
  if (!any_poor) return 0;

  std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> etets;
  constexpr int eidx[6][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}};
  for (std::uint32_t ti = 0; ti < tets.size(); ++ti) {
    const auto& t = tets[ti];
    if (!active_vert[t[0]] && !active_vert[t[1]] && !active_vert[t[2]] && !active_vert[t[3]]) continue;
    for (const auto& e : eidx) {
      if (!active_vert[t[e[0]]] || !active_vert[t[e[1]]]) continue;
      const std::uint64_t ek = undir_edge_key(t[e[0]], t[e[1]]);
      if (surf_edges.count(ek) == 0) etets[ek].push_back(ti);
    }
  }
  if (etets.empty()) return 0;

  std::vector<bool> dead(tets.size(), false);
  std::vector<std::array<std::uint32_t, 4>> added;
  std::size_t flips = 0;

  for (const auto& [ek, tis] : etets) {
    const std::size_t k = tis.size();
    if (k < 3 || k > 9) continue;
    bool skip = false;
    double before = 1.0;
    for (auto ti : tis) {
      if (dead[ti]) { skip = true; break; }
      before = std::min(before, tet_opt_score(nodes, tets[ti]));
    }
    if (skip || before >= quality_threshold) continue;

    const std::uint32_t u = static_cast<std::uint32_t>(ek >> 32);
    const std::uint32_t v = static_cast<std::uint32_t>(ek & 0xffffffffu);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> segs;
    double v_before = 0.0;
    for (auto ti : tis) {
      const auto& t = tets[ti];
      v_before += std::abs(tet_det(nodes, t[0], t[1], t[2], t[3]));
      std::uint32_t o[2]{};
      int c = 0;
      for (auto x : t) if (x != u && x != v && c < 2) o[c++] = x;
      if (c == 2) segs.emplace_back(o[0], o[1]);
    }
    std::vector<std::uint32_t> cyc;
    if (segs.size() != k || !order_edge_ring(segs, cyc)) continue;

    // Unified N-to-(2N-4) star edge removal for valences 3..7 (subsumes 3-2 and 4-4).
    auto make_pos = [&](std::uint32_t x, std::uint32_t y, std::uint32_t z, std::uint32_t w) {
      if (tet_det(nodes, x, y, z, w) < 0.0) std::swap(y, z);
      return std::array<std::uint32_t, 4>{x, y, z, w};
    };
    double best_after = before + 1e-3;
    int best_poor = 0;
    for (auto ti : tis) {
      bool p = false;
      fem_tet_quality_score(nodes[tets[ti][0]], nodes[tets[ti][1]],
                            nodes[tets[ti][2]], nodes[tets[ti][3]], 0.15, &p);
      if (p) ++best_poor;
    }
    std::vector<std::array<std::uint32_t, 4>> best_tets;
    bool found = false;
    const std::size_t max_m = (k <= 4) ? (k - 2) : k;
    for (std::size_t m = 0; m < max_m; ++m) {
      std::vector<std::array<std::uint32_t, 4>> cand;
      cand.reserve((k - 2) * 2);
      double v_after = 0.0, after = 1.0;
      int poor_after = 0;
      bool ok = true;
      const std::uint32_t apex = cyc[m];
      for (std::size_t j = 1; j + 1 < k; ++j) {
        const std::uint32_t b = cyc[(m + j) % k], c_id = cyc[(m + j + 1) % k];
        if (tet_det(nodes, apex, b, c_id, u) * tet_det(nodes, apex, b, c_id, v) >= 0.0) {
          ok = false; break;
        }
        for (std::uint32_t w : {u, v}) {
          const auto nt = make_pos(apex, b, c_id, w);
          const double d = tet_det(nodes, nt[0], nt[1], nt[2], nt[3]);
          if (d <= 1e-24) { ok = false; break; }
          v_after += d;
          bool p = false;
          after = std::min(after, fem_tet_quality_score(nodes[nt[0]], nodes[nt[1]], nodes[nt[2]], nodes[nt[3]], 0.15, &p));
          if (p) ++poor_after;
          cand.push_back(nt);
        }
        if (!ok) break;
      }
      if (ok && std::abs(v_after - v_before) <= 1e-6 * std::max(1.0, v_before) &&
          (poor_after < best_poor || (poor_after == best_poor && after > best_after))) {
        best_poor = poor_after; best_after = after; best_tets = std::move(cand); found = true;
      }
    }
    if (found) {
      for (auto ti : tis) dead[ti] = true;
      added.insert(added.end(), best_tets.begin(), best_tets.end());
      ++flips;
    }
  }
  if (!added.empty()) {
    std::vector<std::array<std::uint32_t, 4>> next;
    next.reserve(tets.size() + added.size());
    for (std::size_t ti = 0; ti < tets.size(); ++ti) if (!dead[ti]) next.push_back(tets[ti]);
    next.insert(next.end(), added.begin(), added.end());
    tets = std::move(next);
  }
  return flips;
}

std::size_t run_interior_face_flips(const std::vector<Vec3>& nodes,
                                    std::vector<std::array<std::uint32_t, 4>>& tets,
                                    double quality_threshold) {
  std::vector<bool> active_vert(nodes.size(), false);
  bool any_poor = false;
  for (const auto& t : tets) {
    if (tet_opt_score(nodes, t) < quality_threshold) {
      any_poor = true;
      for (auto x : t) if (x < active_vert.size()) active_vert[x] = true;
    }
  }
  if (!any_poor) return 0;

  struct FaceUse { std::uint32_t tet_idx, opp, a, b, c; };
  std::unordered_map<FaceKey, std::vector<FaceUse>, FaceKeyHash> fmap;
  constexpr int fidx[4][4] = {{0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 3, 1}, {1, 2, 3, 0}};
  for (std::uint32_t ti = 0; ti < tets.size(); ++ti) {
    const auto& t = tets[ti];
    if (!active_vert[t[0]] && !active_vert[t[1]] && !active_vert[t[2]] && !active_vert[t[3]]) continue;
    for (const auto& f : fidx) {
      if (!active_vert[t[f[0]]] || !active_vert[t[f[1]]] || !active_vert[t[f[2]]]) continue;
      auto& vec = fmap[sorted_face_key(t[f[0]], t[f[1]], t[f[2]])];
      if (vec.size() < 2) vec.push_back({ti, t[f[3]], t[f[0]], t[f[1]], t[f[2]]});
    }
  }
  if (fmap.empty()) return 0;

  std::vector<bool> dead(tets.size(), false);
  std::vector<std::array<std::uint32_t, 4>> added;
  std::size_t flips = 0;
  for (const auto& [_, uses] : fmap) {
    if (uses.size() != 2) continue;
    const auto& u0 = uses[0];
    const auto& u1 = uses[1];
    if (dead[u0.tet_idx] || dead[u1.tet_idx] || u0.opp == u1.opp) continue;
    const double before = std::min(tet_opt_score(nodes, tets[u0.tet_idx]), tet_opt_score(nodes, tets[u1.tet_idx]));
    if (before >= quality_threshold) continue;

    std::uint32_t a = u0.a, b = u0.b, c = u0.c;
    const std::uint32_t d = u0.opp, e = u1.opp;
    if (tet_det(nodes, a, b, c, d) < 0.0) std::swap(b, c);
    if (tet_det(nodes, a, b, c, d) <= 0.0 || tet_det(nodes, a, b, c, e) >= 0.0) continue;
    if (tet_det(nodes, a, b, e, d) <= 0.0 || tet_det(nodes, b, c, e, d) <= 0.0 ||
        tet_det(nodes, c, a, e, d) <= 0.0) {
      continue;
    }
    const std::array<std::uint32_t, 4> nt0{a, b, e, d}, nt1{b, c, e, d}, nt2{c, a, e, d};
    int poor_b = 0, poor_a = 0;
    bool pb = false;
    fem_tet_quality_score(nodes[tets[u0.tet_idx][0]], nodes[tets[u0.tet_idx][1]], nodes[tets[u0.tet_idx][2]], nodes[tets[u0.tet_idx][3]], 0.15, &pb);
    if (pb) ++poor_b;
    pb = false;
    fem_tet_quality_score(nodes[tets[u1.tet_idx][0]], nodes[tets[u1.tet_idx][1]], nodes[tets[u1.tet_idx][2]], nodes[tets[u1.tet_idx][3]], 0.15, &pb);
    if (pb) ++poor_b;
    double after = 1.0;
    for (const auto& nt : {nt0, nt1, nt2}) {
      bool pa = false;
      after = std::min(after, fem_tet_quality_score(nodes[nt[0]], nodes[nt[1]], nodes[nt[2]], nodes[nt[3]], 0.15, &pa));
      if (pa) ++poor_a;
    }
    if (poor_a < poor_b || (poor_a == poor_b && after > before + 1e-3)) {
      dead[u0.tet_idx] = dead[u1.tet_idx] = true;
      added.push_back(nt0); added.push_back(nt1); added.push_back(nt2);
      ++flips;
    }
  }
  if (!added.empty()) {
    std::vector<std::array<std::uint32_t, 4>> next; next.reserve(tets.size() + added.size());
    for (std::size_t ti = 0; ti < tets.size(); ++ti) if (!dead[ti]) next.push_back(tets[ti]);
    next.insert(next.end(), added.begin(), added.end()); tets = std::move(next);
  }
  return flips;
}

std::size_t smooth_interior_vertices(std::vector<Vec3>& nodes, const std::vector<bool>& pinned,
                                     const std::vector<std::array<std::uint32_t, 4>>& tets,
                                     double quality_threshold, std::vector<bool>& moved) {
  std::vector<bool> poor_v(nodes.size(), false);
  bool any_poor = false;
  for (const auto& t : tets) if (tet_opt_score(nodes, t) < quality_threshold + 0.02) {
    any_poor = true;
    for (auto idx : t) if (idx < pinned.size() && !pinned[idx]) poor_v[idx] = true;
  }
  if (!any_poor) return 0;
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> v_tets;
  for (std::uint32_t ti = 0; ti < tets.size(); ++ti)
    for (auto idx : tets[ti]) if (idx < poor_v.size() && poor_v[idx]) v_tets[idx].push_back(ti);
  if (v_tets.empty()) return 0;
  std::size_t count = 0;
  for (int pass = 0; pass < 3; ++pass) {
    bool any_pass = false;
    for (const auto& [vid, tis] : v_tets) {
      double cur_min = 1.0; int cur_poor = 0; std::uint32_t worst_ti = tis[0];
      for (auto ti : tis) {
        bool p = false;
        const double sj = fem_tet_quality_score(nodes[tets[ti][0]], nodes[tets[ti][1]], nodes[tets[ti][2]], nodes[tets[ti][3]], 0.15, &p);
        if (p) ++cur_poor;
        if (sj < cur_min) { cur_min = sj; worst_ti = ti; }
      }
      if (cur_min >= quality_threshold + 0.02) continue;
      const Vec3 orig = nodes[vid]; Vec3 avg{}; int cnt = 0;
      for (auto ti : tis) for (auto u : tets[ti]) if (u != vid) { avg = avg + nodes[u]; ++cnt; }
      if (cnt == 0) continue;
      std::vector<Vec3> candidates{avg / static_cast<double>(cnt)};
      const auto& wt = tets[worst_ti]; Vec3 opp[3]{}; int oi = 0;
      for (auto u : wt) if (u != vid && oi < 3) opp[oi++] = nodes[u];
      if (oi == 3) {
        const Vec3 fc = (opp[0] + opp[1] + opp[2]) / 3.0;
        Vec3 n = cross(opp[1] - opp[0], opp[2] - opp[0]); const double nl = length(n);
        if (nl > 1e-24) {
          n = n / nl; if (dot(n, orig - fc) < 0.0) n = -n;
          const double e_avg = (length(opp[1] - opp[0]) + length(opp[2] - opp[1]) + length(opp[0] - opp[2])) / 3.0;
          candidates.push_back(fc + n * (0.65 * e_avg));
        }
      }
      Vec3 best_p = orig; double best_min = cur_min; int best_poor = cur_poor;
      for (const Vec3& target : candidates) for (double w : {1.0, 0.6, 0.3, 0.12}) {
        nodes[vid] = orig + (target - orig) * w;
        double m = 1.0; int mp = 0; bool ok = true;
        for (auto ti : tis) {
          const auto& t = tets[ti];
          if (tet_det(nodes, t[0], t[1], t[2], t[3]) <= 0.0) { ok = false; break; }
          bool p = false; m = std::min(m, fem_tet_quality_score(nodes[t[0]], nodes[t[1]], nodes[t[2]], nodes[t[3]], 0.15, &p));
          if (p) ++mp;
        }
        if (ok && (mp < best_poor || (mp == best_poor && m > best_min + 1e-6))) {
          best_poor = mp; best_min = m; best_p = nodes[vid];
        }
      }
      nodes[vid] = best_p;
      if (best_poor < cur_poor || best_min > cur_min + 1e-6) { moved[vid] = true; any_pass = true; ++count; }
    }
    if (!any_pass) break;
  }
  return count;
}

void refresh_tet10_midnodes(std::vector<Vec3>& nodes,
                            const std::vector<bool>& pinned,
                            const std::vector<bool>& moved,
                            const std::vector<std::array<std::uint32_t, 10>>& tet10) {
  constexpr int edge_pairs[6][2] = {{0, 1}, {1, 2}, {2, 0}, {0, 3}, {1, 3}, {2, 3}};
  for (const auto& t : tet10) {
    for (int e = 0; e < 6; ++e) {
      const std::uint32_t m = t[4 + e], a = t[edge_pairs[e][0]], b = t[edge_pairs[e][1]];
      if (m < pinned.size() && !pinned[m] && (moved[a] || moved[b])) {
        nodes[m] = (nodes[a] + nodes[b]) * 0.5;
      }
    }
  }
}

}  // namespace

double fem_tet_quality_score(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d,
                             double min_sj, bool* out_poor) {
  const double det6 = dot(cross(b - a, c - a), d - a);
  const double sj = tet4_scaled_jacobian(a, b, c, d);
  if (det6 <= 1e-24 || sj <= 0.0) { if (out_poor) *out_poor = true; return -1.0; }
  const double emax = std::max({length(b - a), length(c - a), length(d - a),
                                length(c - b), length(d - b), length(d - c)});
  const double area = 0.5 * (length(cross(b - a, c - a)) + length(cross(b - a, d - a)) +
                             length(cross(c - a, d - a)) + length(cross(c - b, d - b)));
  const double ar = (area > 1e-24) ? (emax / (4.8989794855663561964 * ((0.5 * det6) / area))) : 1e9;
  auto fnorm = [](const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& opp) {
    Vec3 n = cross(p1 - p0, p2 - p0);
    const double l = length(n);
    if (l <= 1e-24) return Vec3{};
    n = n / l;
    return (dot(n, opp - p0) > 0.0) ? -n : n;
  };
  const Vec3 nrm[4]{fnorm(b, c, d, a), fnorm(a, c, d, b), fnorm(a, b, d, c), fnorm(a, b, c, d)};
  double max_c = -1.0, min_c = 1.0;
  for (int i = 0; i < 4; ++i) for (int j = i + 1; j < 4; ++j) {
    const double cval = std::clamp(-dot(nrm[i], nrm[j]), -1.0, 1.0);
    max_c = std::max(max_c, cval); min_c = std::min(min_c, cval);
  }
  const double min_d = (max_c > 0.9832549) ? (std::acos(max_c) * 57.29577951308232) : 10.5;
  const double max_d = (min_c < -0.9832549) ? (std::acos(min_c) * 57.29577951308232) : 169.5;
  if (out_poor) *out_poor = (sj < min_sj || ar > 20.0 || min_d < 10.0 || max_d > 170.0);
  double sc = sj;
  if (ar > 19.5) sc = std::min(sc, 2.5 / ar);
  if (min_d < 10.5) sc = std::min(sc, min_d / 67.0);
  if (max_d > 169.5) sc = std::min(sc, (180.0 - max_d) / 67.0);
  return sc;
}

std::size_t optimize_fem_blocks(FacetModel& mesh,
                                const geom::Model* cad,
                                double quality_threshold,
                                const std::set<std::size_t>* active_vols,
                                bool smooth_cad_boundary) {
  if (active_vols && active_vols->empty()) return 0;
  std::vector<bool> pinned(mesh.nodes.size(), false);
  std::unordered_set<std::uint64_t> surf_edges;
  for (const auto& s : mesh.surfaces) {
    for (const auto& t : s.tris) {
      for (auto idx : t) if (idx < pinned.size()) pinned[idx] = true;
      for (int e = 0; e < 3; ++e) surf_edges.insert(undir_edge_key(t[e], t[(e + 1) % 3]));
    }
    for (const auto& t6 : s.tri6) for (auto idx : t6) if (idx < pinned.size()) pinned[idx] = true;
  }

  const std::vector<double> cad_aspect = cad ? compute_cad_aspect_ratios(*cad) : std::vector<double>{};
  std::vector<bool> skip_thin(mesh.volumes.size(), false);
  for (std::size_t vi = 0; vi < mesh.volumes.size() && vi < cad_aspect.size(); ++vi) skip_thin[vi] = (cad_aspect[vi] > 500.0);

  std::vector<bool> moved(mesh.nodes.size(), false);
  std::size_t actions = 0;
  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    if (active_vols && active_vols->count(vi) == 0) continue;
    auto& vol = mesh.volumes[vi];
    if ((vol.tets.empty() && vol.tet10.empty()) || skip_thin[vi]) continue;
    if (vol.tet10.empty()) {
      for (int pass = 0; pass < 3; ++pass) {
        const std::size_t step_a = run_interior_edge_flips(mesh.nodes, surf_edges, vol.tets, quality_threshold) +
                                   run_interior_face_flips(mesh.nodes, vol.tets, quality_threshold) +
                                   smooth_interior_vertices(mesh.nodes, pinned, vol.tets, quality_threshold, moved);
        actions += step_a;
        if (step_a == 0) break;
      }
    } else {
      std::vector<std::array<std::uint32_t, 4>> corners; corners.reserve(vol.tet10.size());
      for (const auto& t : vol.tet10) corners.push_back({t[0], t[1], t[2], t[3]});
      actions += smooth_interior_vertices(mesh.nodes, pinned, corners, quality_threshold, moved);
      refresh_tet10_midnodes(mesh.nodes, pinned, moved, vol.tet10);
    }
  }

  // CAD-projected tangential smoothing for surface-interior vertices (only when requested, not Step 5)
  if (smooth_cad_boundary && cad && mesh.elem_order == 1) {
    std::vector<bool> cand_v(mesh.nodes.size(), false);
    for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
      if (skip_thin[vi] || (active_vols && active_vols->count(vi) == 0)) continue;
      for (const auto& t : mesh.volumes[vi].tets)
        if (tet_sj(mesh.nodes, t) < quality_threshold) for (auto x : t) if (x < cand_v.size()) cand_v[x] = true;
    }
    std::vector<std::int32_t> surf_owner(mesh.nodes.size(), -1);
    std::vector<bool> on_seam(mesh.nodes.size(), false);
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> surf_nbrs;
    for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
      std::unordered_map<std::uint64_t, int> local_e;
      for (const auto& t : mesh.surfaces[si].tris) {
        for (int e = 0; e < 3; ++e) {
          const std::uint32_t a = t[e], b = t[(e + 1) % 3];
          ++local_e[undir_edge_key(a, b)];
          if (a < cand_v.size() && cand_v[a]) surf_nbrs[a].push_back(b);
          if (b < cand_v.size() && cand_v[b]) surf_nbrs[b].push_back(a);
          if (a < mesh.nodes.size()) {
            if (surf_owner[a] == -1) surf_owner[a] = static_cast<std::int32_t>(si);
            else if (surf_owner[a] != static_cast<std::int32_t>(si)) on_seam[a] = true;
          }
        }
      }
      for (const auto& [ek, cnt] : local_e) if (cnt != 2) {
        on_seam[static_cast<std::uint32_t>(ek >> 32)] = on_seam[static_cast<std::uint32_t>(ek & 0xffffffffu)] = true;
      }
    }
    std::unordered_map<std::uint32_t, std::vector<std::pair<std::size_t, std::size_t>>> node_tets;
    for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi)
      for (std::size_t ti = 0; ti < mesh.volumes[vi].tets.size(); ++ti)
        for (auto u : mesh.volumes[vi].tets[ti])
          if (u < cand_v.size() && cand_v[u] && surf_owner[u] >= 0 && !on_seam[u]) node_tets[u].emplace_back(vi, ti);
    for (const auto& [u, tis] : node_tets) {
      if (active_vols && std::none_of(tis.begin(), tis.end(), [&](const auto& p) { return active_vols->count(p.first) > 0; })) continue;
      double cur_min = 1.0;
      for (const auto& [vi, ti] : tis) cur_min = std::min(cur_min, tet_sj(mesh.nodes, mesh.volumes[vi].tets[ti]));
      const auto nit = surf_nbrs.find(u);
      if (cur_min >= quality_threshold || nit == surf_nbrs.end() || nit->second.empty()) continue;
      const TopoDS_Face face = cad->face_shape(SurfaceId{mesh.surfaces[surf_owner[u]].global_id});
      Handle(Geom_Surface) gs = face.IsNull() ? Handle(Geom_Surface){} : BRep_Tool::Surface(face);
      if (gs.IsNull()) continue;
      Vec3 avg{}; for (std::uint32_t nb : nit->second) avg = avg + mesh.nodes[nb];
      avg = avg / static_cast<double>(nit->second.size());
      GeomAPI_ProjectPointOnSurf proj(gp_Pnt(avg.x, avg.y, avg.z), gs);
      if (!proj.IsDone() || proj.NbPoints() == 0) continue;
      const gp_Pnt np = proj.NearestPoint();
      const Vec3 cand{np.X(), np.Y(), np.Z()}, orig = mesh.nodes[u];
      Vec3 best_p = orig; double best_m = cur_min;
      for (double w : {1.0, 0.5, 0.25}) {
        GeomAPI_ProjectPointOnSurf p2(gp_Pnt(orig.x + (cand.x - orig.x) * w, orig.y + (cand.y - orig.y) * w, orig.z + (cand.z - orig.z) * w), gs);
        if (!p2.IsDone() || p2.NbPoints() == 0) continue;
        const gp_Pnt sp = p2.NearestPoint();
        mesh.nodes[u] = Vec3{sp.X(), sp.Y(), sp.Z()};
        double m = 1.0; bool ok = true;
        for (const auto& [vi, ti] : tis) {
          const auto& t = mesh.volumes[vi].tets[ti];
          if (tet_det(mesh.nodes, t[0], t[1], t[2], t[3]) <= 0.0) { ok = false; break; }
          m = std::min(m, tet_sj(mesh.nodes, t));
        }
        if (ok && m > best_m + 1e-4) { best_m = m; best_p = mesh.nodes[u]; }
      }
      mesh.nodes[u] = best_p; if (best_m > cur_min + 1e-4) ++actions;
    }
  }
  return actions;
}
}  // namespace meshx
