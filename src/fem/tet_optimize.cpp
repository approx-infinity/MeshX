// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/fem/fem_mesh.hpp"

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

std::uint64_t undir_edge_key(std::uint32_t a, std::uint32_t b) {
  return (static_cast<std::uint64_t>(std::min(a, b)) << 32) | std::max(a, b);
}

std::string sorted_face_key(std::uint32_t x, std::uint32_t y, std::uint32_t z) {
  std::array<std::uint32_t, 3> arr{x, y, z};
  std::sort(arr.begin(), arr.end());
  return std::string(reinterpret_cast<const char*>(arr.data()), sizeof(arr));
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
  std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> etets;
  etets.reserve(tets.size() * 2);
  constexpr int eidx[6][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}};
  for (std::uint32_t ti = 0; ti < tets.size(); ++ti) {
    const auto& t = tets[ti];
    for (const auto& e : eidx) {
      const std::uint64_t ek = undir_edge_key(t[e[0]], t[e[1]]);
      if (surf_edges.count(ek) == 0) etets[ek].push_back(ti);
    }
  }

  std::vector<bool> dead(tets.size(), false);
  std::vector<std::array<std::uint32_t, 4>> added;
  std::size_t flips = 0;

  for (const auto& [ek, tis] : etets) {
    if (tis.size() != 3 && tis.size() != 4) continue;
    bool skip = false;
    double before = 1.0;
    for (auto ti : tis) {
      if (dead[ti]) { skip = true; break; }
      before = std::min(before, tet_sj(nodes, tets[ti]));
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
      int k = 0;
      for (auto x : t) if (x != u && x != v && k < 2) o[k++] = x;
      if (k == 2) segs.emplace_back(o[0], o[1]);
    }
    std::vector<std::uint32_t> cyc;
    if (segs.size() != tis.size() || !order_edge_ring(segs, cyc)) continue;

    if (tis.size() == 3) {
      std::uint32_t a = cyc[0], b = cyc[1], c = cyc[2];
      if (tet_det(nodes, a, b, c, u) < 0.0) std::swap(b, c);
      if (tet_det(nodes, a, b, c, u) <= 0.0 || tet_det(nodes, a, b, c, v) >= 0.0) continue;
      const std::array<std::uint32_t, 4> nt0{a, b, c, u}, nt1{a, c, b, v};
      const double v_after = std::abs(tet_det(nodes, nt0[0], nt0[1], nt0[2], nt0[3])) +
                             std::abs(tet_det(nodes, nt1[0], nt1[1], nt1[2], nt1[3]));
      if (std::abs(v_after - v_before) > 1e-6 * std::max(1.0, v_before)) continue;
      if (std::min(tet_sj(nodes, nt0), tet_sj(nodes, nt1)) > before + 1e-3) {
        for (auto ti : tis) dead[ti] = true;
        added.push_back(nt0); added.push_back(nt1);
        ++flips;
      }
    } else {
      double best_after = before + 1e-3;
      std::array<std::array<std::uint32_t, 4>, 4> best_tets{};
      bool found = false;
      for (int di = 0; di < 2; ++di) {
        const std::uint32_t p = cyc[di], q = cyc[di + 2];
        const std::uint32_t r = cyc[(di + 1) % 4], s = cyc[(di + 3) % 4];
        if (tet_det(nodes, p, q, u, r) * tet_det(nodes, p, q, u, s) >= 0.0) continue;
        if (tet_det(nodes, p, q, v, r) * tet_det(nodes, p, q, v, s) >= 0.0) continue;
        auto make_pos = [&](std::uint32_t x, std::uint32_t y, std::uint32_t z, std::uint32_t w) {
          if (tet_det(nodes, x, y, z, w) < 0.0) std::swap(y, z);
          return std::array<std::uint32_t, 4>{x, y, z, w};
        };
        const std::array<std::array<std::uint32_t, 4>, 4> cand = {
            make_pos(p, q, u, r), make_pos(p, q, v, r),
            make_pos(p, q, u, s), make_pos(p, q, v, s)};
        double v_after = 0.0, after = 1.0;
        bool ok = true;
        for (const auto& nt : cand) {
          const double d = tet_det(nodes, nt[0], nt[1], nt[2], nt[3]);
          if (d <= 0.0) { ok = false; break; }
          v_after += d;
          after = std::min(after, tet_sj(nodes, nt));
        }
        if (ok && std::abs(v_after - v_before) <= 1e-6 * std::max(1.0, v_before) && after > best_after) {
          best_after = after; best_tets = cand; found = true;
        }
      }
      if (found) {
        for (auto ti : tis) dead[ti] = true;
        for (const auto& nt : best_tets) added.push_back(nt);
        ++flips;
      }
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
  struct FaceUse { std::uint32_t tet_idx, opp, a, b, c; };
  std::unordered_map<std::string, std::vector<FaceUse>> fmap;
  fmap.reserve(tets.size() * 2);
  constexpr int fidx[4][4] = {{0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 3, 1}, {1, 2, 3, 0}};
  for (std::uint32_t ti = 0; ti < tets.size(); ++ti) {
    const auto& t = tets[ti];
    for (const auto& f : fidx) {
      auto& vec = fmap[sorted_face_key(t[f[0]], t[f[1]], t[f[2]])];
      if (vec.size() < 2) vec.push_back({ti, t[f[3]], t[f[0]], t[f[1]], t[f[2]]});
    }
  }

  std::vector<bool> dead(tets.size(), false);
  std::vector<std::array<std::uint32_t, 4>> added;
  std::size_t flips = 0;
  for (const auto& [_, uses] : fmap) {
    if (uses.size() != 2) continue;
    const auto& u0 = uses[0];
    const auto& u1 = uses[1];
    if (dead[u0.tet_idx] || dead[u1.tet_idx] || u0.opp == u1.opp) continue;
    const double before = std::min(tet_sj(nodes, tets[u0.tet_idx]), tet_sj(nodes, tets[u1.tet_idx]));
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
    const double after = std::min({tet_sj(nodes, nt0), tet_sj(nodes, nt1), tet_sj(nodes, nt2)});
    if (after > before + 1e-3) {
      dead[u0.tet_idx] = dead[u1.tet_idx] = true;
      added.push_back(nt0); added.push_back(nt1); added.push_back(nt2);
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

std::size_t smooth_interior_vertices(std::vector<Vec3>& nodes,
                                     const std::vector<bool>& pinned,
                                     const std::vector<std::array<std::uint32_t, 4>>& tets,
                                     double quality_threshold,
                                     std::vector<bool>& moved) {
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> v_tets;
  for (std::uint32_t ti = 0; ti < tets.size(); ++ti) {
    for (auto idx : tets[ti]) if (idx < pinned.size() && !pinned[idx]) v_tets[idx].push_back(ti);
  }
  std::size_t count = 0;
  for (int pass = 0; pass < 3; ++pass) {
    bool any_pass = false;
    for (const auto& [vid, tis] : v_tets) {
      double cur_min = 1.0;
      for (auto ti : tis) cur_min = std::min(cur_min, tet_sj(nodes, tets[ti]));
      if (cur_min >= quality_threshold + 0.02) continue;

      const Vec3 orig = nodes[vid];
      Vec3 avg{};
      int cnt = 0;
      for (auto ti : tis) {
        for (auto u : tets[ti]) if (u != vid) { avg = avg + nodes[u]; ++cnt; }
      }
      if (cnt == 0) continue;
      const Vec3 target = avg / static_cast<double>(cnt);
      Vec3 best_p = orig;
      double best_min = cur_min;
      for (double w : {1.0, 0.6, 0.3, 0.15}) {
        nodes[vid] = orig + (target - orig) * w;
        double m = 1.0;
        bool ok = true;
        for (auto ti : tis) {
          const auto& t = tets[ti];
          if (tet_det(nodes, t[0], t[1], t[2], t[3]) <= 0.0) { ok = false; break; }
          m = std::min(m, tet_sj(nodes, t));
        }
        if (ok && m > best_min + 1e-6) { best_min = m; best_p = nodes[vid]; }
      }
      nodes[vid] = best_p;
      if (best_min > cur_min + 1e-6) { moved[vid] = true; any_pass = true; ++count; }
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

std::size_t optimize_fem_blocks(FacetModel& mesh,
                                const geom::Model* cad,
                                double quality_threshold,
                                const std::set<std::size_t>* active_vols) {
  if (active_vols && active_vols->empty()) return 0;
  std::vector<bool> pinned(mesh.nodes.size(), false);
  std::unordered_set<std::uint64_t> surf_edges;
  for (const auto& s : mesh.surfaces) {
    for (const auto& t : s.tris) {
      for (auto idx : t) if (idx < pinned.size()) pinned[idx] = true;
      surf_edges.insert(undir_edge_key(t[0], t[1]));
      surf_edges.insert(undir_edge_key(t[1], t[2]));
      surf_edges.insert(undir_edge_key(t[2], t[0]));
    }
    for (const auto& t6 : s.tri6) for (auto idx : t6) if (idx < pinned.size()) pinned[idx] = true;
  }

  std::unordered_map<std::uint32_t, double> vol_areas;
  if (cad) {
    for (const auto& s : cad->surfaces()) {
      if (s.fwd_vol.valid()) vol_areas[s.fwd_vol.value] += s.area;
      if (s.rev_vol.valid()) vol_areas[s.rev_vol.value] += s.area;
    }
  }

  std::vector<bool> moved(mesh.nodes.size(), false);
  std::size_t actions = 0;
  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    if (active_vols && active_vols->count(vi) == 0) continue;
    auto& vol = mesh.volumes[vi];
    if (vol.tets.empty() && vol.tet10.empty()) continue;

    if (cad && vi < cad->volumes().size()) {
      const auto& gv = cad->volumes()[vi];
      const double area = vol_areas[gv.id.value];
      const double thick = (area > 0.0) ? (2.0 * gv.volume / area) : 0.0;
      if (thick > 0.0 && (gv.bbox.diagonal() / thick) > 2000.0) continue;
    }

    if (vol.tet10.empty()) {
      for (int pass = 0; pass < 3; ++pass) {
        const std::size_t ef = run_interior_edge_flips(mesh.nodes, surf_edges, vol.tets, quality_threshold);
        const std::size_t ff = run_interior_face_flips(mesh.nodes, vol.tets, quality_threshold);
        actions += ef + ff;
        if (ef + ff == 0) break;
      }
      actions += smooth_interior_vertices(mesh.nodes, pinned, vol.tets, quality_threshold, moved);
    } else {
      std::vector<std::array<std::uint32_t, 4>> corners;
      corners.reserve(vol.tet10.size());
      for (const auto& t : vol.tet10) corners.push_back({t[0], t[1], t[2], t[3]});
      actions += smooth_interior_vertices(mesh.nodes, pinned, corners, quality_threshold, moved);
      refresh_tet10_midnodes(mesh.nodes, pinned, moved, vol.tet10);
    }
  }
  return actions;
}

}  // namespace meshx
