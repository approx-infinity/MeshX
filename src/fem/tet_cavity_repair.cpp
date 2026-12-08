// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/fem/fem_mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace meshx {
namespace {

constexpr int kFaceVerts[4][4] = {{0, 1, 2, 3}, {0, 1, 3, 2}, {0, 2, 3, 1}, {1, 2, 3, 0}};
constexpr int kEdgeVerts[6][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}};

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

FaceKey make_face_key(std::uint32_t x, std::uint32_t y, std::uint32_t z) {
  std::array<std::uint32_t, 3> v{x, y, z};
  std::sort(v.begin(), v.end());
  return {v[0], v[1], v[2]};
}

std::uint64_t edge_key(std::uint32_t a, std::uint32_t b) {
  return (static_cast<std::uint64_t>(std::min(a, b)) << 32) | std::max(a, b);
}

double tet_det(const std::vector<Vec3>& n,
               std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
  return dot(n[b] - n[a], cross(n[c] - n[a], n[d] - n[a]));
}

// Optimize candidate point `p` inside star cavity boundary `bfs`, returning true only on strict improvement.
bool solve_star_point(const std::vector<Vec3>& nodes,
                      const std::vector<std::array<std::uint32_t, 3>>& bfs,
                      const std::vector<Vec3>& seeds,
                      double min_sj,
                      int poor_before,
                      double score_before,
                      Vec3& out_best_p) {
  auto eval_cand = [&](const Vec3& q, int& out_p, double& out_ms) -> bool {
    out_p = 0;
    out_ms = 1.0;
    for (const auto& bf : bfs) {
      const Vec3& a = nodes[bf[0]], &b = nodes[bf[1]], &c = nodes[bf[2]];
      if (dot(b - a, cross(c - a, q - a)) <= 1e-24) return false;
      bool poor = false;
      const double sc = fem_tet_quality_score(a, b, c, q, min_sj, &poor);
      if (sc <= 0.0) return false;
      if (poor) ++out_p;
      out_ms = std::min(out_ms, sc);
    }
    return true;
  };

  bool found = false;
  int best_p = poor_before;
  double best_ms = score_before;
  const double edge_scale = std::max(1e-6, length(nodes[bfs[0][1]] - nodes[bfs[0][0]]));

  for (Vec3 p : seeds) {
    int cur_p = 999999;
    double cur_ms = -1.0;
    if (!eval_cand(p, cur_p, cur_ms)) {
      for (int s = 0; s < 8; ++s) {
        Vec3 shift{};
        int nbad = 0;
        for (const auto& bf : bfs) {
          const Vec3 n = cross(nodes[bf[1]] - nodes[bf[0]], nodes[bf[2]] - nodes[bf[0]]);
          const double nl = length(n);
          if (nl <= 1e-24) continue;
          const Vec3 fc = (nodes[bf[0]] + nodes[bf[1]] + nodes[bf[2]]) / 3.0;
          const double h = dot(n / nl, p - fc);
          if (h <= 0.0) {
            shift = shift + (n / nl) * (std::sqrt(nl) * 0.25 - h);
            ++nbad;
          }
        }
        if (nbad == 0) break;
        p = p + shift / static_cast<double>(nbad);
      }
      if (!eval_cand(p, cur_p, cur_ms)) continue;
    }

    double h = edge_scale * 0.18;
    for (int it = 0; it < 10; ++it) {
      bool imp = false;
      for (int ax = 0; ax < 3; ++ax) {
        for (int sg : {-1, 1}) {
          Vec3 np = p;
          if (ax == 0) np.x += sg * h;
          else if (ax == 1) np.y += sg * h;
          else np.z += sg * h;
          int next_p = 999999;
          double next_ms = -1.0;
          if (eval_cand(np, next_p, next_ms) &&
              (next_p < cur_p || (next_p == cur_p && next_ms > cur_ms + 1e-4))) {
            cur_p = next_p;
            cur_ms = next_ms;
            p = np;
            imp = true;
          }
        }
      }
      if (!imp) h *= 0.5;
    }

    if (cur_p < best_p || (found && cur_p == best_p && cur_ms > best_ms)) {
      best_p = cur_p;
      best_ms = cur_ms;
      out_best_p = p;
      found = true;
    }
  }
  return found;
}

std::size_t repair_volume_cavities(std::vector<Vec3>& nodes,
                                   const std::unordered_set<std::uint64_t>& surf_edges,
                                   std::vector<std::array<std::uint32_t, 4>>& tets,
                                   double min_sj) {
  std::size_t fixed_total = 0;
  for (int round = 0; round < 2; ++round) {
    std::vector<std::uint32_t> bad;
    for (std::uint32_t ti = 0; ti < tets.size(); ++ti) {
      const auto& t = tets[ti];
      if (t[0] >= nodes.size() || t[1] >= nodes.size() ||
          t[2] >= nodes.size() || t[3] >= nodes.size()) continue;
      bool poor = false;
      fem_tet_quality_score(nodes[t[0]], nodes[t[1]], nodes[t[2]], nodes[t[3]], min_sj, &poor);
      if (poor) bad.push_back(ti);
    }
    if (bad.empty()) break;

    std::unordered_map<FaceKey, std::vector<std::uint32_t>, FaceKeyHash> ftets;
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> etets;
    ftets.reserve(tets.size() * 2);
    for (std::uint32_t ti = 0; ti < tets.size(); ++ti) {
      const auto& t = tets[ti];
      for (int f = 0; f < 4; ++f) {
        ftets[make_face_key(t[kFaceVerts[f][0]], t[kFaceVerts[f][1]], t[kFaceVerts[f][2]])].push_back(ti);
      }
      for (const auto& e : kEdgeVerts) {
        const std::uint64_t ek = edge_key(t[e[0]], t[e[1]]);
        if (surf_edges.count(ek) == 0) etets[ek].push_back(ti);
      }
    }

    std::vector<bool> dead(tets.size(), false);
    std::vector<std::array<std::uint32_t, 4>> added;
    std::size_t fixed_r = 0;

    auto try_cavity = [&](const std::vector<std::uint32_t>& cav,
                          const std::vector<Vec3>& extra_seeds) -> bool {
      if (cav.size() < 2) return false;
      for (auto ti : cav) if (dead[ti]) return false;
      int poor_b = 0;
      double min_sb = 1.0;
      std::unordered_map<FaceKey, std::pair<int, std::array<std::uint32_t, 4>>, FaceKeyHash> fcnt;
      for (auto ti : cav) {
        const auto& t = tets[ti];
        bool poor = false;
        const double sc = fem_tet_quality_score(nodes[t[0]], nodes[t[1]], nodes[t[2]], nodes[t[3]], min_sj, &poor);
        if (poor) ++poor_b;
        min_sb = std::min(min_sb, sc);
        for (int f = 0; f < 4; ++f) {
          std::uint32_t p0 = t[kFaceVerts[f][0]], p1 = t[kFaceVerts[f][1]],
                        p2 = t[kFaceVerts[f][2]], opp = t[kFaceVerts[f][3]];
          auto& e = fcnt[make_face_key(p0, p1, p2)];
          ++e.first;
          if (tet_det(nodes, p0, p1, p2, opp) < 0.0) std::swap(p1, p2);
          e.second = {p0, p1, p2, opp};
        }
      }
      std::vector<std::array<std::uint32_t, 3>> bfs;
      Vec3 csum{};
      for (const auto& [_, pr] : fcnt) {
        if (pr.first != 1) continue;
        bfs.push_back({pr.second[0], pr.second[1], pr.second[2]});
        csum = csum + (nodes[pr.second[0]] + nodes[pr.second[1]] + nodes[pr.second[2]]) / 3.0;
      }
      if (bfs.size() < 4) return false;
      const Vec3 p0 = csum / static_cast<double>(bfs.size());
      std::vector<Vec3> seeds = extra_seeds;
      seeds.push_back(p0);
      for (std::size_t si = 0; si < cav.size() && si < 2; ++si) {
        const auto& t = tets[cav[si]];
        seeds.push_back((nodes[t[0]] + nodes[t[1]] + nodes[t[2]] + nodes[t[3]]) * 0.25);
      }

      Vec3 best_p{};
      if (!solve_star_point(nodes, bfs, seeds, min_sj, poor_b, min_sb, best_p)) return false;
      const std::uint32_t nid = static_cast<std::uint32_t>(nodes.size());
      nodes.push_back(best_p);
      for (auto ti : cav) dead[ti] = true;
      for (const auto& bf : bfs) added.push_back({bf[0], bf[1], bf[2], nid});
      return true;
    };

    for (std::uint32_t bti : bad) {
      if (dead[bti]) continue;
      const auto& bt = tets[bti];
      // 1) T + all immediate interior-face neighbors
      std::vector<std::uint32_t> cav{bti};
      for (int f = 0; f < 4; ++f) {
        auto it = ftets.find(make_face_key(bt[kFaceVerts[f][0]], bt[kFaceVerts[f][1]], bt[kFaceVerts[f][2]]));
        if (it == ftets.end()) continue;
        for (auto nti : it->second) if (nti != bti && !dead[nti]) cav.push_back(nti);
      }
      if (try_cavity(cav, {})) { ++fixed_r; continue; }

      // 2) Single interior-face neighbor pair
      bool solved = false;
      for (std::size_t j = 1; j < cav.size(); ++j) {
        if (try_cavity({bti, cav[j]}, {})) { ++fixed_r; solved = true; break; }
      }
      if (solved) continue;

      // 3) Longest interior-edge ring cavity (guarantees surface triangles are untouched)
      std::vector<std::pair<double, std::uint64_t>> int_edges;
      for (const auto& e : kEdgeVerts) {
        const std::uint64_t ek = edge_key(bt[e[0]], bt[e[1]]);
        if (surf_edges.count(ek) == 0) {
          int_edges.emplace_back(length_sq(nodes[bt[e[0]]] - nodes[bt[e[1]]]), ek);
        }
      }
      std::sort(int_edges.begin(), int_edges.end(),
                [](const auto& a, const auto& b) { return a.first > b.first; });
      for (const auto& [_, ek] : int_edges) {
        auto eit = etets.find(ek);
        if (eit == etets.end() || eit->second.size() > 16) continue;
        const std::uint32_t u = static_cast<std::uint32_t>(ek >> 32);
        const std::uint32_t v = static_cast<std::uint32_t>(ek & 0xffffffffu);
        if (try_cavity(eit->second, {(nodes[u] + nodes[v]) * 0.5})) { ++fixed_r; break; }
      }
    }

    if (added.empty()) break;
    std::vector<std::array<std::uint32_t, 4>> next;
    next.reserve(tets.size() + added.size());
    for (std::size_t i = 0; i < tets.size(); ++i) if (!dead[i]) next.push_back(tets[i]);
    next.insert(next.end(), added.begin(), added.end());
    tets = std::move(next);
    fixed_total += fixed_r;
  }
  return fixed_total;
}

}  // namespace

std::size_t repair_poor_tets_cavity(FacetModel& mesh,
                                    const geom::Model* cad,
                                    double min_scaled_jacobian,
                                    const std::set<std::size_t>* active_vols) {
  if (mesh.volumes.empty() || mesh.nodes.empty()) return 0;
  std::unordered_set<std::uint64_t> surf_edges;
  for (const auto& s : mesh.surfaces) {
    for (const auto& t : s.tris) {
      surf_edges.insert(edge_key(t[0], t[1]));
      surf_edges.insert(edge_key(t[1], t[2]));
      surf_edges.insert(edge_key(t[2], t[0]));
    }
  }
  std::vector<double> aspect(mesh.volumes.size(), 0.0);
  if (cad != nullptr) aspect = compute_cad_aspect_ratios(*cad);

  std::size_t total = 0;
  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    if (active_vols && active_vols->count(vi) == 0) continue;
    if (aspect[vi] > 500.0 || mesh.volumes[vi].tets.empty() || !mesh.volumes[vi].tet10.empty()) continue;
    total += repair_volume_cavities(mesh.nodes, surf_edges, mesh.volumes[vi].tets, min_scaled_jacobian);
  }
  if (total > 0) {
    orient_volumes_outward(mesh);
    sync_fem_sets_from_mesh(mesh);
  }
  return total;
}

}  // namespace meshx
