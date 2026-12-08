// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/verify/fem_verify.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace meshx::verify {
namespace detail {
void audit_fem_blocks_and_sets(const FacetModel& mesh,
                               const FemVerifyOptions& opts,
                               FemVerifyReport& rep);
}  // namespace detail
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kSqrt2 = 1.4142135623730950488;
constexpr double kSqrt24 = 4.8989794855663561964;

struct TetMetrics {
  double scaled_jacobian = 0.0;
  double aspect_ratio = 1.0;
  double min_dihedral_deg = 0.0;
  double max_dihedral_deg = 0.0;
  double min_edge = 0.0;
  double max_edge = 0.0;
  double signed_volume = 0.0;
  Vec3 centroid;
};

struct TriKey {
  std::uint32_t a = 0, b = 0, c = 0;
  bool operator==(const TriKey& o) const { return a == o.a && b == o.b && c == o.c; }
};
struct WorstLoc {
  double sj = std::numeric_limits<double>::infinity();
  Vec3 pos{};
  bool set = false;
  void update(double v, const Vec3& c) { if (!set || v < sj) { sj = v; pos = c; set = true; } }
};

struct TriKeyHash {
  std::size_t operator()(const TriKey& k) const {
    std::size_t h = static_cast<std::size_t>(k.a) * 0x9e3779b97f4a7c15ULL;
    h ^= static_cast<std::size_t>(k.b) * 0xbf58476d1ce4e5b9ULL + (h << 6) + (h >> 2);
    h ^= static_cast<std::size_t>(k.c) * 0x94d049bb133111ebULL + (h << 6) + (h >> 2);
    return h;
  }
};

TriKey make_tri_key(std::uint32_t i0, std::uint32_t i1, std::uint32_t i2) {
  std::array<std::uint32_t, 3> v{i0, i1, i2};
  std::sort(v.begin(), v.end());
  return {v[0], v[1], v[2]};
}

double corner_scaled_jacobian(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3) {
  const Vec3 e1 = p1 - p0, e2 = p2 - p0, e3 = p3 - p0;
  const double denom = length(e1) * length(e2) * length(e3);
  return (denom <= 1e-24) ? 0.0 : (kSqrt2 * dot(cross(e1, e2), e3) / denom);
}

Vec3 outward_face_normal(Vec3 p0, Vec3 p1, Vec3 p2, Vec3 opp) {
  Vec3 n = cross(p1 - p0, p2 - p0);
  const double len = length(n);
  if (len <= 1e-24) return {0.0, 0.0, 0.0};
  n = n / len;
  return (dot(n, opp - p0) > 0.0) ? -n : n;
}

TetMetrics evaluate_tet(Vec3 a, Vec3 b, Vec3 c, Vec3 d) {
  TetMetrics m;
  m.centroid = (a + b + c + d) * 0.25;

  m.scaled_jacobian = std::min({corner_scaled_jacobian(a, b, c, d),
                                corner_scaled_jacobian(b, a, d, c),
                                corner_scaled_jacobian(c, d, a, b),
                                corner_scaled_jacobian(d, c, b, a)});

  const std::array<double, 6> edges{
      length(b - a), length(c - a), length(d - a),
      length(c - b), length(d - b), length(d - c),
  };
  m.min_edge = *std::min_element(edges.begin(), edges.end());
  m.max_edge = *std::max_element(edges.begin(), edges.end());

  const double det6 = dot(cross(b - a, c - a), d - a);
  m.signed_volume = det6 / 6.0;

  const double area_abc = 0.5 * length(cross(b - a, c - a));
  const double area_abd = 0.5 * length(cross(b - a, d - a));
  const double area_acd = 0.5 * length(cross(c - a, d - a));
  const double area_bcd = 0.5 * length(cross(c - b, d - b));
  const double total_area = area_abc + area_abd + area_acd + area_bcd;

  const double abs_vol = std::abs(m.signed_volume);
  if (abs_vol <= 1e-24 || total_area <= 1e-24) {
    m.aspect_ratio = std::numeric_limits<double>::infinity();
  } else {
    const double inradius = (3.0 * abs_vol) / total_area;
    m.aspect_ratio = (inradius > 1e-24)
                         ? (m.max_edge / (kSqrt24 * inradius))
                         : std::numeric_limits<double>::infinity();
  }

  const std::array<Vec3, 4> normals{
      outward_face_normal(b, c, d, a),
      outward_face_normal(a, c, d, b),
      outward_face_normal(a, b, d, c),
      outward_face_normal(a, b, c, d),
  };

  double min_ang = 180.0;
  double max_ang = 0.0;
  for (std::size_t i = 0; i < 4; ++i) {
    for (std::size_t j = i + 1; j < 4; ++j) {
      if (length_sq(normals[i]) <= 1e-24 || length_sq(normals[j]) <= 1e-24) {
        min_ang = 0.0;
        max_ang = 180.0;
        continue;
      }
      const double cval = std::clamp(-dot(normals[i], normals[j]), -1.0, 1.0);
      const double deg = std::acos(cval) * (180.0 / kPi);
      min_ang = std::min(min_ang, deg);
      max_ang = std::max(max_ang, deg);
    }
  }
  m.min_dihedral_deg = min_ang;
  m.max_dihedral_deg = max_ang;
  return m;
}

void audit_volume_boundary_conformity(
    const FacetModel& mesh,
    std::size_t vi,
    const std::unordered_map<TriKey, double, TriKeyHash>& tet_face_min_sj,
    const std::unordered_map<TriKey, std::size_t, TriKeyHash>& tet_face_counts,
    FemVerifyReport& rep) {
  const FacetVolume& vol = mesh.volumes[vi];
  std::unordered_map<TriKey, std::size_t, TriKeyHash> surf_face_counts;
  Vec3 sample_pos{};
  bool has_sample = false;

  for (std::uint32_t si : vol.surf_indices) {
    if (si >= mesh.surfaces.size()) continue;
    const FacetSurface& surf = mesh.surfaces[si];
    for (const auto& t : surf.tris) {
      if (t[0] >= mesh.nodes.size() || t[1] >= mesh.nodes.size() ||
          t[2] >= mesh.nodes.size()) {
        continue;
      }
      const TriKey k = make_tri_key(t[0], t[1], t[2]);
      ++surf_face_counts[k];
      auto fit = tet_face_min_sj.find(k);
      if (fit != tet_face_min_sj.end()) {
        rep.surf_min_jacobians[si] = std::min(rep.surf_min_jacobians[si], fit->second);
      }
    }
  }

  std::size_t missing_on_surf = 0;
  std::size_t non_manifold_faces = 0;
  for (const auto& [k, cnt] : tet_face_counts) {
    if (cnt > 2) ++non_manifold_faces;
    if ((cnt % 2) == 1 && surf_face_counts.find(k) == surf_face_counts.end()) {
      ++missing_on_surf;
      if (!has_sample) {
        sample_pos = (mesh.nodes[k.a] + mesh.nodes[k.b] + mesh.nodes[k.c]) / 3.0;
        has_sample = true;
      }
    }
  }

  std::size_t orphan_surf_faces = 0;
  for (const auto& [k, cnt] : surf_face_counts) {
    (void)cnt;
    auto it = tet_face_counts.find(k);
    if (it == tet_face_counts.end() || (it->second % 2) == 0) {
      ++orphan_surf_faces;
      if (!has_sample) {
        sample_pos = (mesh.nodes[k.a] + mesh.nodes[k.b] + mesh.nodes[k.c]) / 3.0;
        has_sample = true;
      }
    }
  }

  const std::size_t vol_mismatches =
      missing_on_surf + orphan_surf_faces + non_manifold_faces;
  rep.boundary_mismatches += vol_mismatches;
  if (vol_mismatches > 0) {
    rep.conformal_boundary = false;
    rep.issues.push_back(VerifyIssue{
        Severity::Error, "boundary_nonconformal", vol.global_id, sample_pos,
        "Volume " + std::to_string(vol.global_id) +
            " boundary mismatch between TET faces and surface triangles (" +
            std::to_string(missing_on_surf) + " uncovered tet boundary faces, " +
            std::to_string(orphan_surf_faces) + " orphan surface faces)",
        "Run Imprint+Merge and re-generate conformal Gmsh volume mesh"});
  }
}

}  // namespace

FemVerifyReport verify_fem_mesh(const FacetModel& mesh,
                                const geom::Model* cad,
                                const FemVerifyOptions& opts) {
  FemVerifyReport rep;
  rep.elem_order = mesh.elem_order;
  rep.total_volumes = mesh.volumes.size();
  rep.vol_tet_scaled_jacobians.resize(mesh.volumes.size());
  rep.surf_min_jacobians.assign(mesh.surfaces.size(), 1.0);

  if (mesh.volumes.empty()) {
    rep.issues.push_back(VerifyIssue{
        Severity::Error, "empty_mesh", 0, Vec3{},
        "FEM FacetModel contains 0 volumes",
        "Load or facet CAD geometry before running FEM audit"});
  }

  std::unordered_map<std::uint32_t, double> cad_vol_by_id;
  std::unordered_map<std::uint32_t, double> cad_aspect_by_id;
  if (cad != nullptr) {
    std::unordered_map<std::uint32_t, double> cad_area;
    for (const auto& s : cad->surfaces()) {
      if (s.fwd_vol.valid()) cad_area[s.fwd_vol.value] += s.area;
      if (s.rev_vol.valid()) cad_area[s.rev_vol.value] += s.area;
    }
    for (const auto& v : cad->volumes()) {
      cad_vol_by_id[v.id.value] = v.volume;
      const double area = cad_area[v.id.value];
      const double thick = (area > 0.0) ? (2.0 * v.volume / area) : 0.0;
      if (thick > 0.0) cad_aspect_by_id[v.id.value] = v.bbox.diagonal() / thick;
    }
  }

  double global_sj_sum = 0.0;
  double global_min_sj = std::numeric_limits<double>::infinity();
  double global_max_ar = 1.0;
  double global_min_dih = std::numeric_limits<double>::infinity();
  double global_max_dih = 0.0;
  double global_min_edge = std::numeric_limits<double>::infinity();
  double global_max_edge = 0.0;
  bool any_tet = false;

  std::vector<DiagnosticMarker> all_candidates;

  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    const FacetVolume& vol = mesh.volumes[vi];
    FemBlockSummary row;
    row.vol_id = vol.global_id;
    row.block_id = (vol.block_id != 0) ? vol.block_id : vol.global_id;
    row.name = vol.name;
    row.material = vol.material;
    row.tet_count = vol.tets.size();
    row.tet10_count = vol.tet10.size();
    rep.total_tets += vol.tets.size();
    rep.total_tet10 += vol.tet10.size();

    if (opts.require_volume_tets && vol.tets.empty()) {
      rep.issues.push_back(VerifyIssue{
          Severity::Error, "missing_volume_tets", vol.global_id, Vec3{},
          "Volume " + std::to_string(vol.global_id) + " has 0 tetrahedral elements",
          "Generate conformal 3D TET4/TET10 mesh via Gmsh before Exodus export"});
      rep.blocks.push_back(std::move(row));
      continue;
    }

    auto& tet_sjs = rep.vol_tet_scaled_jacobians[vi];
    tet_sjs.reserve(vol.tets.size());

    std::unordered_map<TriKey, std::size_t, TriKeyHash> tet_face_counts;
    std::unordered_map<TriKey, double, TriKeyHash> tet_face_min_sj;

    double vol_sj_sum = 0.0;
    double vol_min_sj = std::numeric_limits<double>::infinity();
    double vol_max_ar = 1.0;
    double vol_min_dih = std::numeric_limits<double>::infinity();
    double vol_max_dih = 0.0;
    double vol_min_edge = std::numeric_limits<double>::infinity();
    double vol_max_edge = 0.0;
    double mesh_vol_sum = 0.0;
    Vec3 vol_centroid_sum{};
    WorstLoc worst_poor, worst_inv;
    std::size_t invalid_node_refs = 0;
    std::size_t thin_shell_poor_skipped = 0;
    const auto ait = cad_aspect_by_id.find(vol.global_id);
    const double vol_aspect = (ait != cad_aspect_by_id.end()) ? ait->second : 0.0;
    const bool suppress_thin_poor =
        opts.ignore_thin_shell_poor_warnings && vol_aspect > opts.thin_shell_aspect_threshold;

    for (std::size_t ti = 0; ti < vol.tets.size(); ++ti) {
      const auto& t = vol.tets[ti];
      if (t[0] >= mesh.nodes.size() || t[1] >= mesh.nodes.size() ||
          t[2] >= mesh.nodes.size() || t[3] >= mesh.nodes.size()) {
        ++invalid_node_refs;
        tet_sjs.push_back(-1.0);
        continue;
      }

      const TetMetrics tm = evaluate_tet(mesh.nodes[t[0]], mesh.nodes[t[1]],
                                         mesh.nodes[t[2]], mesh.nodes[t[3]]);
      any_tet = true;
      tet_sjs.push_back(tm.scaled_jacobian);
      vol_sj_sum += tm.scaled_jacobian;
      global_sj_sum += tm.scaled_jacobian;
      vol_min_sj = std::min(vol_min_sj, tm.scaled_jacobian);
      global_min_sj = std::min(global_min_sj, tm.scaled_jacobian);
      vol_max_ar = std::max(vol_max_ar, tm.aspect_ratio);
      global_max_ar = std::max(global_max_ar, tm.aspect_ratio);
      vol_min_dih = std::min(vol_min_dih, tm.min_dihedral_deg);
      vol_max_dih = std::max(vol_max_dih, tm.max_dihedral_deg);
      global_min_dih = std::min(global_min_dih, tm.min_dihedral_deg);
      global_max_dih = std::max(global_max_dih, tm.max_dihedral_deg);
      vol_min_edge = std::min(vol_min_edge, tm.min_edge);
      vol_max_edge = std::max(vol_max_edge, tm.max_edge);
      global_min_edge = std::min(global_min_edge, tm.min_edge);
      global_max_edge = std::max(global_max_edge, tm.max_edge);
      mesh_vol_sum += std::abs(tm.signed_volume);
      vol_centroid_sum = vol_centroid_sum + tm.centroid;

      const bool is_inverted = (tm.scaled_jacobian <= 0.0);
      const bool is_poor = !is_inverted &&
                           (tm.scaled_jacobian < opts.min_scaled_jacobian ||
                            tm.aspect_ratio > opts.max_aspect_ratio ||
                            tm.min_dihedral_deg < opts.min_dihedral_deg ||
                            tm.max_dihedral_deg > opts.max_dihedral_deg);
      if (is_inverted) {
        ++row.inverted_count;
        ++rep.inverted_tets;
        worst_inv.update(tm.scaled_jacobian, tm.centroid);
      } else if (is_poor && !suppress_thin_poor) {
        ++row.poor_count;
        ++rep.poor_tets;
        worst_poor.update(tm.scaled_jacobian, tm.centroid);
      } else if (is_poor) {
        ++thin_shell_poor_skipped;
      }

      if (is_inverted || (is_poor && !suppress_thin_poor)) {
        DiagnosticMarker dm;
        dm.severity = is_inverted ? Severity::Error : Severity::Warning;
        dm.vol_id = vol.global_id;
        dm.block_id = row.block_id;
        dm.tet_index = ti;
        dm.centroid = tm.centroid;
        dm.scaled_jacobian = tm.scaled_jacobian;
        dm.aspect_ratio = tm.aspect_ratio;
        dm.min_dihedral_deg = tm.min_dihedral_deg;
        dm.inverted = is_inverted;
        std::ostringstream msg;
        msg << (is_inverted ? "Inverted" : "Poor") << " TET #" << ti
            << " in Block " << row.block_id
            << " (SJ=" << std::fixed << std::setprecision(3) << tm.scaled_jacobian
            << ", AR=" << std::setprecision(2) << tm.aspect_ratio
            << ", minDih=" << std::setprecision(1) << tm.min_dihedral_deg << " deg)";
        dm.summary = msg.str();
        all_candidates.push_back(std::move(dm));
      }

      const std::array<TriKey, 4> faces{
          make_tri_key(t[0], t[1], t[2]),
          make_tri_key(t[0], t[1], t[3]),
          make_tri_key(t[0], t[2], t[3]),
          make_tri_key(t[1], t[2], t[3]),
      };
      for (const TriKey& fk : faces) {
        ++tet_face_counts[fk];
        auto it = tet_face_min_sj.find(fk);
        if (it == tet_face_min_sj.end()) {
          tet_face_min_sj.emplace(fk, tm.scaled_jacobian);
        } else {
          it->second = std::min(it->second, tm.scaled_jacobian);
        }
      }
    }

    if (invalid_node_refs > 0) {
      rep.issues.push_back(VerifyIssue{
          Severity::Error, "invalid_tet_node", vol.global_id, Vec3{},
          "Volume " + std::to_string(vol.global_id) + " has " +
              std::to_string(invalid_node_refs) + " tets with out-of-range node indices",
          "Re-run Gmsh 3D faceting"});
    }

    if (mesh.elem_order == 2 && !vol.tet10.empty()) {
      for (const auto& t10 : vol.tet10) {
        for (std::uint32_t nid : t10) {
          if (nid >= mesh.nodes.size()) {
            rep.issues.push_back(VerifyIssue{
                Severity::Error, "invalid_tet10_node", vol.global_id, Vec3{},
                "Volume " + std::to_string(vol.global_id) +
                    " has TET10 out-of-range node index " + std::to_string(nid),
                "Re-run quadratic Gmsh 3D faceting"});
            break;
          }
        }
      }
    }

    if (!vol.tets.empty() && invalid_node_refs < vol.tets.size()) {
      const std::size_t valid_n = vol.tets.size() - invalid_node_refs;
      row.min_scaled_jacobian = vol_min_sj;
      row.avg_scaled_jacobian = vol_sj_sum / static_cast<double>(valid_n);
      row.max_aspect_ratio = vol_max_ar;
      row.min_dihedral_deg = vol_min_dih;
      row.max_dihedral_deg = vol_max_dih;
      row.min_edge_length = vol_min_edge;
      row.max_edge_length = vol_max_edge;
      row.mesh_volume = mesh_vol_sum;
    }

    const Vec3 vol_centroid =
        (!vol.tets.empty() && invalid_node_refs < vol.tets.size())
            ? (vol_centroid_sum / static_cast<double>(vol.tets.size() - invalid_node_refs))
            : Vec3{};

    auto cad_it = cad_vol_by_id.find(vol.global_id);
    if (cad_it != cad_vol_by_id.end() && cad_it->second > 1e-12) {
      row.cad_volume = cad_it->second;
      row.cad_vs_mesh_vol_error =
          std::abs(row.mesh_volume - row.cad_volume) / row.cad_volume;
      rep.max_rel_volume_error =
          std::max(rep.max_rel_volume_error, row.cad_vs_mesh_vol_error);
      if (row.cad_vs_mesh_vol_error > opts.max_rel_volume_error) {
        rep.issues.push_back(VerifyIssue{
            Severity::Warning, "cad_mesh_volume_error", vol.global_id, vol_centroid,
            "Block " + std::to_string(row.block_id) + " CAD vs mesh volume error is " +
                std::to_string(row.cad_vs_mesh_vol_error * 100.0) + "%",
            "Reduce surface chordal deflection or curve mesh size"});
      }
    }

    if (row.inverted_count > 0) {
      rep.issues.push_back(VerifyIssue{
          Severity::Error, "inverted_tets", vol.global_id,
          worst_inv.set ? worst_inv.pos : vol_centroid,
          "Block " + std::to_string(row.block_id) + " has " +
              std::to_string(row.inverted_count) + " inverted/degenerate TET elements",
          "Run FEM auto-refinement or increase local mesh density"});
    } else if (row.poor_count > 0) {
      rep.issues.push_back(VerifyIssue{
          Severity::Warning, "poor_tet_quality", vol.global_id,
          worst_poor.set ? worst_poor.pos : vol_centroid,
          "Block " + std::to_string(row.block_id) + " has " +
              std::to_string(row.poor_count) + " poor-quality TET elements (min SJ=" +
              std::to_string(row.min_scaled_jacobian) + ")",
          "Refine small curves/surfaces or enable adaptive FEM refinement"});
    } else if (thin_shell_poor_skipped > 0) {
      rep.issues.push_back(VerifyIssue{
          Severity::Info, "thin_shell_aspect_ratio", vol.global_id, vol_centroid,
          "Thin shell block " + std::to_string(row.block_id) + " (D/t=" +
              std::to_string(static_cast<long>(std::llround(vol_aspect))) + "): " +
              std::to_string(thin_shell_poor_skipped) + " high-aspect-ratio elements excluded from poor markers",
          "Expected for thin coatings unless refined below sheet thickness"});
    }

    audit_volume_boundary_conformity(mesh, vi, tet_face_min_sj, tet_face_counts, rep);
    rep.blocks.push_back(std::move(row));
  }

  if (any_tet) {
    rep.min_scaled_jacobian = global_min_sj;
    rep.avg_scaled_jacobian = global_sj_sum / static_cast<double>(rep.total_tets);
    rep.max_aspect_ratio = global_max_ar;
    rep.min_dihedral_deg = global_min_dih;
    rep.max_dihedral_deg = global_max_dih;
    rep.min_edge_length = global_min_edge;
    rep.max_edge_length = global_max_edge;
  }

  std::sort(all_candidates.begin(), all_candidates.end(),
            [](const DiagnosticMarker& a, const DiagnosticMarker& b) {
              return a.scaled_jacobian < b.scaled_jacobian;
            });
  if (all_candidates.size() > opts.max_markers) {
    all_candidates.resize(opts.max_markers);
  }
  rep.markers = std::move(all_candidates);

  detail::audit_fem_blocks_and_sets(mesh, opts, rep);

  rep.passed = true;
  for (const auto& iss : rep.issues) {
    if (iss.severity == Severity::Error) {
      rep.passed = false;
      break;
    }
  }
  return rep;
}

}  // namespace meshx::verify
