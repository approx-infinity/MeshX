// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/facet/faceted_model.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <unordered_map>
#include <unordered_set>

#include "meshx/core/predicates.hpp"

namespace meshx {

namespace {
std::uint64_t edge_key(std::uint32_t a, std::uint32_t b) {
  return (static_cast<std::uint64_t>(a) << 32) | b;
}
}  // namespace

std::size_t count_volume_open_edges(const FacetModel& model,
                                    std::uint32_t vol_idx) {
  std::unordered_map<std::uint64_t, std::int32_t> directed;
  for (std::uint32_t si : model.volumes[vol_idx].surf_indices) {
    const FacetSurface& s = model.surfaces[si];
    const bool rev = (s.rev_vol == static_cast<std::int32_t>(vol_idx));
    for (const auto& t : s.tris) {
      const std::uint32_t a = t[0];
      const std::uint32_t b = rev ? t[2] : t[1];
      const std::uint32_t c = rev ? t[1] : t[2];
      ++directed[edge_key(a, b)];
      ++directed[edge_key(b, c)];
      ++directed[edge_key(c, a)];
    }
  }

  std::size_t open = 0;
  for (const auto& [key, count] : directed) {
    const std::uint32_t u = static_cast<std::uint32_t>(key >> 32);
    const std::uint32_t v = static_cast<std::uint32_t>(key & 0xFFFFFFFFULL);
    const auto opp = directed.find(edge_key(v, u));
    const std::int32_t opp_count = (opp != directed.end()) ? opp->second : 0;
    if (count > opp_count) {
      open += static_cast<std::size_t>(count - opp_count);
    }
  }
  return open;
}

double volume_signed_volume(const FacetModel& model, std::uint32_t vol_idx) {
  double total = 0.0;
  for (std::uint32_t si : model.volumes[vol_idx].surf_indices) {
    const FacetSurface& s = model.surfaces[si];
    const bool rev = (s.rev_vol == static_cast<std::int32_t>(vol_idx));
    for (const auto& t : s.tris) {
      const Vec3& p0 = model.nodes[t[0]];
      const Vec3& p1 = model.nodes[rev ? t[2] : t[1]];
      const Vec3& p2 = model.nodes[rev ? t[1] : t[2]];
      total += signed_tet_volume(p0, p1, p2);
    }
  }
  return total;
}

std::size_t total_tetrahedra(const FacetModel& model) {
  std::size_t n = 0;
  for (const auto& v : model.volumes) n += std::max(v.tets.size(), v.tet10.size());
  return n;
}

std::size_t total_tri6(const FacetModel& model) {
  std::size_t n = 0;
  for (const auto& s : model.surfaces) n += s.tri6.size();
  return n;
}

std::size_t total_tet10(const FacetModel& model) {
  std::size_t n = 0;
  for (const auto& v : model.volumes) n += v.tet10.size();
  return n;
}

std::vector<std::uint32_t> collect_surface_node_indices(
    const FacetModel& model, const std::vector<std::uint32_t>& surface_ids) {
  std::unordered_set<std::uint32_t> want(surface_ids.begin(), surface_ids.end());
  std::unordered_set<std::uint32_t> seen;
  for (const auto& s : model.surfaces) {
    if (want.count(s.global_id) == 0) continue;
    for (const auto& t : s.tris) { seen.insert(t[0]); seen.insert(t[1]); seen.insert(t[2]); }
    for (const auto& t6 : s.tri6) for (std::uint32_t ni : t6) seen.insert(ni);
  }
  std::vector<std::uint32_t> out(seen.begin(), seen.end());
  std::sort(out.begin(), out.end());
  return out;
}

std::vector<std::uint32_t> collect_plane_node_indices(
    const FacetModel& model, Vec3 point, Vec3 normal, double tol) {
  const double nlen = length(normal);
  if (nlen <= 1e-15) return {};
  const Vec3 unit_n = normal / nlen;
  std::vector<std::uint32_t> out;
  for (std::uint32_t i = 0; i < model.nodes.size(); ++i) {
    if (std::abs(dot(model.nodes[i] - point, unit_n)) <= tol) out.push_back(i);
  }
  return out;
}

void sync_fem_sets_from_mesh(FacetModel& model) {
  for (auto& v : model.volumes) {
    if (v.block_id == 0) v.block_id = v.global_id;
  }
  if (!model.sidesets.empty()) return;
  std::map<std::string, std::vector<std::uint32_t>> by_bc;
  for (const auto& s : model.surfaces) {
    if (!s.bc.empty()) by_bc[s.bc].push_back(s.global_id);
  }
  std::uint32_t next_id = 1;
  for (const auto& [bc, sids] : by_bc) {
    model.sidesets.push_back(SidesetDef{next_id++, bc, bc, sids});
  }
}

std::vector<std::pair<Vec3, Vec3>> collect_open_edge_segments(const FacetModel& model) {
  std::vector<std::pair<Vec3, Vec3>> out;
  for (std::uint32_t vi = 0; vi < model.volumes.size(); ++vi) {
    std::unordered_map<std::uint64_t, std::int32_t> directed;
    for (std::uint32_t si : model.volumes[vi].surf_indices) {
      if (si >= model.surfaces.size()) continue;
      const FacetSurface& s = model.surfaces[si];
      const bool rev = (s.rev_vol == static_cast<std::int32_t>(vi));
      for (const auto& t : s.tris) {
        const std::uint32_t a = t[0], b = rev ? t[2] : t[1], c = rev ? t[1] : t[2];
        ++directed[edge_key(a, b)]; ++directed[edge_key(b, c)]; ++directed[edge_key(c, a)];
      }
    }
    for (const auto& [key, count] : directed) {
      const std::uint32_t u = static_cast<std::uint32_t>(key >> 32);
      const std::uint32_t v = static_cast<std::uint32_t>(key & 0xFFFFFFFFULL);
      const auto opp = directed.find(edge_key(v, u));
      const std::int32_t opp_count = (opp != directed.end()) ? opp->second : 0;
      if (count > opp_count && u < model.nodes.size() && v < model.nodes.size()) {
        out.emplace_back(model.nodes[u], model.nodes[v]);
      }
    }
  }
  return out;
}

void skin_tet_volumes_to_surfaces(FacetModel& model) {
  struct TriKey {
    std::uint32_t a, b, c;
    bool operator<(const TriKey& o) const { return std::tie(a, b, c) < std::tie(o.a, o.b, o.c); }
  };
  struct FaceRec {
    std::array<std::uint32_t, 3> tri{};
    std::int32_t vol0 = -1;
    std::int32_t vol1 = -1;
    int count = 0;
  };
  std::map<TriKey, FaceRec> faces;
  for (std::uint32_t vi = 0; vi < model.volumes.size(); ++vi) {
    if (model.volumes[vi].tets.empty()) continue;
    model.volumes[vi].surf_indices.clear();
    std::map<TriKey, std::array<std::uint32_t, 3>> vol_faces;
    for (const auto& raw_tet : model.volumes[vi].tets) {
      std::array<std::uint32_t, 4> t = raw_tet;
      const Vec3& p0 = model.nodes[t[0]];
      if (dot(cross(model.nodes[t[1]] - p0, model.nodes[t[2]] - p0), model.nodes[t[3]] - p0) < 0.0) {
        std::swap(t[1], t[2]);
      }
      const std::array<std::array<std::uint32_t, 3>, 4> f4 = {{
          {t[0], t[2], t[1]}, {t[0], t[1], t[3]}, {t[1], t[2], t[3]}, {t[0], t[3], t[2]},
      }};
      for (const auto& f : f4) {
        std::array<std::uint32_t, 3> s = f;
        std::sort(s.begin(), s.end());
        const TriKey k{s[0], s[1], s[2]};
        auto [it, ins] = vol_faces.emplace(k, f);
        if (!ins) vol_faces.erase(it);  // Interior face shared by 2 tets in the same volume cancels out
      }
    }
    for (const auto& [k, tri] : vol_faces) {
      auto& rec = faces[k];
      if (rec.count == 0) { rec.tri = tri; rec.vol0 = static_cast<std::int32_t>(vi); rec.count = 1; }
      else if (rec.count == 1) { rec.vol1 = static_cast<std::int32_t>(vi); rec.count = 2; }
    }
  }
  model.surfaces.clear();
  std::map<std::pair<std::int32_t, std::int32_t>, std::uint32_t> surf_by_pair;
  for (const auto& [_, rec] : faces) {
    if (rec.count == 0) continue;
    const auto pair_key = std::make_pair(rec.vol0, rec.vol1);
    auto it = surf_by_pair.find(pair_key);
    if (it == surf_by_pair.end()) {
      const std::uint32_t si = static_cast<std::uint32_t>(model.surfaces.size());
      FacetSurface fs;
      fs.global_id = si + 1;
      fs.fwd_vol = rec.vol0;
      fs.rev_vol = rec.vol1;
      model.surfaces.push_back(std::move(fs));
      if (rec.vol0 >= 0) model.volumes[static_cast<std::size_t>(rec.vol0)].surf_indices.push_back(si);
      if (rec.vol1 >= 0) model.volumes[static_cast<std::size_t>(rec.vol1)].surf_indices.push_back(si);
      it = surf_by_pair.emplace(pair_key, si).first;
    }
    model.surfaces[it->second].tris.push_back(rec.tri);
  }
}

std::size_t weld_volume_open_vertices(FacetModel& mesh,
                                      std::uint32_t vol_idx,
                                      double edge_tol) {
  if (vol_idx >= mesh.volumes.size() || edge_tol <= 0.0) return 0;
  std::unordered_map<std::uint64_t, std::int32_t> directed;
  for (std::uint32_t si : mesh.volumes[vol_idx].surf_indices) {
    const FacetSurface& s = mesh.surfaces[si];
    const bool rev = (s.rev_vol == static_cast<std::int32_t>(vol_idx));
    for (const auto& t : s.tris) {
      const std::uint32_t a = t[0], b = rev ? t[2] : t[1], c = rev ? t[1] : t[2];
      ++directed[edge_key(a, b)];
      ++directed[edge_key(b, c)];
      ++directed[edge_key(c, a)];
    }
  }
  std::vector<std::uint32_t> open_verts;
  std::unordered_map<std::uint32_t, std::uint32_t> remap;
  for (const auto& [k, cnt] : directed) {
    const std::uint32_t u = static_cast<std::uint32_t>(k >> 32);
    const std::uint32_t v = static_cast<std::uint32_t>(k & 0xFFFFFFFFULL);
    const auto it = directed.find(edge_key(v, u));
    if (cnt > (it != directed.end() ? it->second : 0)) {
      if (remap.emplace(u, u).second) open_verts.push_back(u);
      if (remap.emplace(v, v).second) open_verts.push_back(v);
    }
  }
  if (open_verts.size() < 2) return 0;

  // Reject welding two vertices that appear in the same triangle (would collapse triangles).
  auto pair_key = [](std::uint32_t a, std::uint32_t b) {
    return (a < b) ? edge_key(a, b) : edge_key(b, a);
  };
  std::unordered_set<std::uint64_t> same_tri_pairs;
  for (std::uint32_t si : mesh.volumes[vol_idx].surf_indices) {
    for (const auto& t : mesh.surfaces[si].tris) {
      same_tri_pairs.insert(pair_key(t[0], t[1]));
      same_tri_pairs.insert(pair_key(t[1], t[2]));
      same_tri_pairs.insert(pair_key(t[2], t[0]));
    }
  }

  std::size_t welded = 0;
  const double tol2 = edge_tol * edge_tol;
  for (std::size_t i = 0; i < open_verts.size(); ++i) {
    const std::uint32_t keep = open_verts[i];
    if (remap[keep] != keep) continue;
    for (std::size_t j = i + 1; j < open_verts.size(); ++j) {
      const std::uint32_t cand = open_verts[j];
      if (remap[cand] != cand || same_tri_pairs.count(pair_key(keep, cand)) != 0) continue;
      if (length_sq(mesh.nodes[cand] - mesh.nodes[keep]) <= tol2) {
        remap[cand] = keep;
        ++welded;
      }
    }
  }
  if (welded == 0) return 0;
  for (std::uint32_t si : mesh.volumes[vol_idx].surf_indices) {
    for (auto& t : mesh.surfaces[si].tris) {
      for (int k = 0; k < 3; ++k) {
        auto it = remap.find(t[static_cast<std::size_t>(k)]);
        if (it != remap.end()) t[static_cast<std::size_t>(k)] = it->second;
      }
    }
  }
  return welded;
}

double tet4_scaled_jacobian(Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
  auto corner_sj = [](Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3) -> double {
    const Vec3 e1 = p1 - p0;
    const Vec3 e2 = p2 - p0;
    const Vec3 e3 = p3 - p0;
    const double denom = length(e1) * length(e2) * length(e3);
    if (denom <= 1e-24) return 0.0;
    constexpr double kSqrt2 = 1.4142135623730950488;
    return kSqrt2 * dot(cross(e1, e2), e3) / denom;
  };
  return std::min({corner_sj(a, b, c, d), corner_sj(b, a, d, c),
                   corner_sj(c, d, a, b), corner_sj(d, c, b, a)});
}

double tet4_aspect_ratio(Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
  const double max_edge = std::max({
      length(b - a), length(c - a), length(d - a),
      length(c - b), length(d - b), length(d - c),
  });
  const double abs_vol = std::abs(dot(cross(b - a, c - a), d - a)) / 6.0;
  const double area_sum = 0.5 * (length(cross(b - a, c - a)) +
                                 length(cross(b - a, d - a)) +
                                 length(cross(c - a, d - a)) +
                                 length(cross(c - b, d - b)));
  if (abs_vol <= 1e-24 || area_sum <= 1e-24) {
    return std::numeric_limits<double>::infinity();
  }
  const double inradius = (3.0 * abs_vol) / area_sum;
  constexpr double kSqrt24 = 4.8989794855663561964;
  return (inradius > 1e-24) ? (max_edge / (kSqrt24 * inradius))
                            : std::numeric_limits<double>::infinity();
}

}  // namespace meshx
