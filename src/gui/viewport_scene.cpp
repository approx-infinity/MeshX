// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/viewport_scene.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>

#include "meshx/core/predicates.hpp"
#include "meshx/gui/design_tokens.hpp"

namespace meshx::gui {
namespace {

Rgb palette_color(std::size_t idx) {
  static constexpr std::array<Rgb, 10> kPalette = {{
      {0.34f, 0.65f, 0.94f}, {0.95f, 0.60f, 0.28f}, {0.36f, 0.80f, 0.55f},
      {0.91f, 0.43f, 0.49f}, {0.68f, 0.54f, 0.92f}, {0.93f, 0.80f, 0.34f},
      {0.28f, 0.82f, 0.84f}, {0.86f, 0.55f, 0.78f}, {0.56f, 0.78f, 0.38f},
      {0.48f, 0.62f, 0.90f},
  }};
  return kPalette[idx % kPalette.size()];
}

// Deterministic FNV-1a hash for stable material colors across runs (GUI-4.4 / R5).
std::size_t fnv1a_hash(std::string_view s) {
  std::uint64_t h = 14695981039346656037ULL;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return static_cast<std::size_t>(h);
}

Rgb mix_rgb(const Rgb& a, const Rgb& b, float t) {
  return Rgb{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

void push_line_vert(std::vector<float>& buf, const Vec3& p, const Rgb& c) {
  buf.push_back(static_cast<float>(p.x));
  buf.push_back(static_cast<float>(p.y));
  buf.push_back(static_cast<float>(p.z));
  buf.push_back(0.0f);
  buf.push_back(0.0f);
  buf.push_back(1.0f);
  buf.push_back(c.r);
  buf.push_back(c.g);
  buf.push_back(c.b);
}

float tri_aspect_heat(const Vec3& a, const Vec3& b, const Vec3& c) {
  const double l0 = length(b - a), l1 = length(c - b), l2 = length(a - c);
  const double area = 0.5 * length(cross(b - a, c - a));
  if (area <= 1e-18) return 1.0f;
  const double lmax = std::max({l0, l1, l2});
  const double perim = l0 + l1 + l2;
  // Equilateral triangle has (lmax * perim) / (4*sqrt(3)*area) == 1.0.
  const double ar = (lmax * perim) / (6.928203230275509 * area);
  return std::clamp(static_cast<float>((ar - 1.2) / 6.0), 0.0f, 1.0f);
}

Rgb heatmap_ramp(float t) {
  const Rgb good{0.14f, 0.70f, 0.64f};
  const Rgb mid{0.96f, 0.78f, 0.18f};
  const Rgb bad{0.92f, 0.22f, 0.22f};
  return (t < 0.5f) ? mix_rgb(good, mid, t * 2.0f) : mix_rgb(mid, bad, (t - 0.5f) * 2.0f);
}

Rgb resolve_color(ColorByMode mode,
                  std::uint32_t vol_id,
                  std::uint32_t surf_id,
                  bool vol_has_issue,
                  bool vol_has_overlap,
                  float tri_heat,
                  const std::map<std::uint32_t, std::string>& vol_materials,
                  const std::map<std::uint32_t, std::string>& surf_bcs) {
  switch (mode) {
    case ColorByMode::Volume:
    case ColorByMode::CadColor:
    case ColorByMode::ElementBlock:
      return palette_color(vol_id);
    case ColorByMode::Material: {
      auto it = vol_materials.find(vol_id);
      if (it == vol_materials.end() || it->second.empty()) return Rgb{0.92f, 0.68f, 0.22f};
      return palette_color(fnv1a_hash(it->second));
    }
    case ColorByMode::Status: {
      if (vol_has_overlap || vol_has_issue) return Rgb{0.90f, 0.22f, 0.22f};
      auto it = vol_materials.find(vol_id);
      if (it == vol_materials.end() || it->second.empty()) return Rgb{0.92f, 0.65f, 0.16f};
      return Rgb{0.10f, 0.72f, 0.48f};
    }
    case ColorByMode::BoundaryCondition: {
      auto it = surf_bcs.find(surf_id);
      if (it == surf_bcs.end() || it->second.empty()) return Rgb{0.72f, 0.76f, 0.82f};
      if (it->second == "reflecting") return Rgb{0.03f, 0.57f, 0.70f};
      if (it->second == "vacuum") return Rgb{0.55f, 0.36f, 0.96f};
      if (it->second == "white") return Rgb{0.96f, 0.62f, 0.04f};
      return Rgb{0.15f, 0.68f, 0.55f};
    }
    case ColorByMode::QualityHeatmap:
    case ColorByMode::FemQuality: {
      if (vol_has_overlap) return Rgb{0.95f, 0.16f, 0.42f};
      if (vol_has_issue) return Rgb{0.92f, 0.25f, 0.20f};
      return heatmap_ramp(tri_heat);
    }
  }
  return palette_color(vol_id);
}

std::uint64_t edge_key(std::uint32_t a, std::uint32_t b) {
  const std::uint32_t lo = std::min(a, b);
  const std::uint32_t hi = std::max(a, b);
  return (static_cast<std::uint64_t>(lo) << 32) | hi;
}

}  // namespace

const char* backdrop_vertex_shader() {
  return R"(
#version 330 core
out float v_t;
void main() {
  vec2 pos[3] = vec2[](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
  vec2 p = pos[gl_VertexID];
  v_t = p.y * 0.5 + 0.5;
  gl_Position = vec4(p, 0.999, 1.0);
}
)";
}

const char* backdrop_fragment_shader() {
  return R"(
#version 330 core
in float v_t;
uniform vec3 u_bottom;
uniform vec3 u_top;
out vec4 frag_color;
void main() {
  frag_color = vec4(mix(u_bottom, u_top, clamp(v_t, 0.0, 1.0)), 1.0);
}
)";
}

const char* scene_vertex_shader() {
  return R"(
#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_norm;
layout(location = 2) in vec3 a_col;
uniform mat4 u_mvp;
uniform int u_clip_enabled;
uniform vec4 u_clip_plane;
out vec3 v_pos;
out vec3 v_norm;
out vec3 v_col;
void main() {
  v_pos = a_pos;
  v_norm = a_norm;
  v_col = a_col;
  gl_ClipDistance[0] = (u_clip_enabled != 0) ? dot(vec4(a_pos, 1.0), u_clip_plane) : 1.0;
  gl_Position = u_mvp * vec4(a_pos, 1.0);
}
)";
}

const char* scene_fragment_shader() {
  return R"(
#version 330 core
in vec3 v_pos;
in vec3 v_norm;
in vec3 v_col;
uniform vec3 u_eye;
uniform vec3 u_key_dir;
uniform vec3 u_fill_dir;
uniform float u_alpha;
uniform int u_unlit;
uniform int u_use_override;
uniform vec3 u_override_col;
out vec4 frag_color;
bool u_col_discard(vec3 c) { return c.r < -0.5; }
void main() {
  if (u_col_discard(v_col)) discard;
  if (u_use_override != 0) {
    frag_color = vec4(u_override_col, u_alpha);
    return;
  }
  if (u_unlit != 0) {
    frag_color = vec4(v_col, u_alpha);
    return;
  }
  vec3 n = normalize(v_norm);
  vec3 v = normalize(u_eye - v_pos);
  if (dot(n, v) < 0.0) n = -n;
  vec3 key_dir  = normalize(u_key_dir);
  vec3 fill_dir = normalize(u_fill_dir);
  float hemi = 0.32 + 0.08 * (0.5 + 0.5 * n.z);
  float key  = 0.58 * max(dot(n, key_dir), 0.0);
  float fill = 0.22 * max(dot(n, fill_dir), 0.0);
  float rim  = 0.16 * pow(1.0 - max(dot(n, v), 0.0), 2.6);
  vec3 h = normalize(key_dir + v);
  float nh = max(dot(n, h), 0.0);
  float spec = 0.34 * pow(nh, 48.0) + 0.12 * pow(nh, 14.0);
  vec3 lit = v_col * (hemi + key + fill) + vec3(rim + spec);
  frag_color = vec4(clamp(lit, 0.0, 1.0), u_alpha);
}
)";
}

ViewportVertexBuffers build_scene_buffers(
    const api::MeshBuffer& mesh,
    ColorByMode color_by,
    const std::map<std::uint32_t, std::string>& vol_materials,
    const std::map<std::uint32_t, std::string>& surf_bcs,
    const std::set<std::uint32_t>& selected_volumes,
    const std::set<std::uint32_t>& hidden_volumes,
    std::uint32_t hovered_volume,
    std::uint32_t selected_surface,
    double dihedral_deg) {
  ViewportVertexBuffers out;
  out.triangles.reserve(mesh.triangles.size() * 27);
  out.tri_ids.reserve(mesh.triangles.size() * 6);
  out.tri_quality.reserve(mesh.triangles.size());

  // Contiguous half-edge list (sorted in-place) avoids per-edge hash heap allocations on large CAD meshes.
  struct EdgeRec {
    std::uint64_t key = 0;
    std::uint32_t n0 = 0;
    std::uint32_t n1 = 0;
    std::uint32_t surf = 0;
    Vec3 norm{};
  };
  std::vector<EdgeRec> half_edges;
  half_edges.reserve(mesh.triangles.size() * 3);

  for (std::size_t i = 0; i < mesh.triangles.size(); ++i) {
    const auto& t = mesh.triangles[i];
    const Vec3& a = mesh.nodes[t[0]];
    const Vec3& b = mesh.nodes[t[1]];
    const Vec3& c = mesh.nodes[t[2]];
    out.bbox.expand(a);
    out.bbox.expand(b);
    out.bbox.expand(c);

    const std::uint32_t vid =
        (i < mesh.tri_volume_ids.size()) ? mesh.tri_volume_ids[i] : 0;
    if (hidden_volumes.count(vid) != 0) continue;

    const std::uint32_t sid =
        (i < mesh.tri_surface_ids.size()) ? mesh.tri_surface_ids[i] : 0;
    float heat = tri_aspect_heat(a, b, c);
    if (sid >= 1 && static_cast<std::size_t>(sid - 1) < mesh.surf_min_jacobians.size()) {
      const double sj = mesh.surf_min_jacobians[static_cast<std::size_t>(sid - 1)];
      heat = std::clamp(static_cast<float>((0.5 - sj) / 0.6), 0.0f, 1.0f);
    }
    out.tri_quality.push_back(heat);
    const bool v_iss = (mesh.issue_volume_ids.count(vid) != 0);
    const bool v_ov = (mesh.overlap_volume_ids.count(vid) != 0);
    Rgb col = resolve_color(color_by, vid, sid, v_iss, v_ov, heat, vol_materials, surf_bcs);
    if (selected_surface != 0 && sid == selected_surface) {
      col = mix_rgb(col, Rgb{0.05f, 0.85f, 0.95f}, 0.65f);
    } else if (selected_volumes.count(vid) != 0) {
      col = mix_rgb(col, Rgb{0.98f, 0.78f, 0.18f}, 0.52f);
    } else if (hovered_volume != 0 && vid == hovered_volume) {
      col = mix_rgb(col, Rgb{1.0f, 1.0f, 1.0f}, 0.25f);
    }

    const Vec3 n = triangle_normal(a, b, c);
    for (const Vec3& p : {a, b, c}) {
      out.triangles.push_back(static_cast<float>(p.x));
      out.triangles.push_back(static_cast<float>(p.y));
      out.triangles.push_back(static_cast<float>(p.z));
      out.triangles.push_back(static_cast<float>(n.x));
      out.triangles.push_back(static_cast<float>(n.y));
      out.triangles.push_back(static_cast<float>(n.z));
      out.triangles.push_back(col.r);
      out.triangles.push_back(col.g);
      out.triangles.push_back(col.b);
      out.tri_ids.push_back(static_cast<float>(vid));
      out.tri_ids.push_back(static_cast<float>(sid));
    }

    const std::uint32_t verts[3] = {t[0], t[1], t[2]};
    for (int e = 0; e < 3; ++e) {
      const std::uint32_t u = verts[e];
      const std::uint32_t v = verts[(e + 1) % 3];
      half_edges.push_back(EdgeRec{edge_key(u, v), u, v, sid, n});
    }
  }

  // Extract CAD feature edges: surface-ID boundaries or sharp dihedral angles >= dihedral_deg (GUI-4.3)
  std::sort(half_edges.begin(), half_edges.end(),
            [](const EdgeRec& lhs, const EdgeRec& rhs) { return lhs.key < rhs.key; });
  const double cos_thresh = std::cos(dihedral_deg * 3.14159265358979323846 / 180.0);
  const Rgb feat_col = active_tokens().mesh_edge_overlay;
  for (std::size_t i = 0; i < half_edges.size();) {
    std::size_t j = i + 1;
    while (j < half_edges.size() && half_edges[j].key == half_edges[i].key) ++j;
    const std::size_t cnt = j - i;
    const EdgeRec& e0 = half_edges[i];
    const bool is_boundary = (cnt == 1) || (e0.surf != half_edges[i + 1].surf);
    const bool is_sharp = (cnt >= 2) && (dot(e0.norm, half_edges[i + 1].norm) < cos_thresh);
    if (is_boundary || is_sharp) {
      push_line_vert(out.feature_edges, mesh.nodes[e0.n0], feat_col);
      push_line_vert(out.feature_edges, mesh.nodes[e0.n1], feat_col);
    }
    i = j;
  }

  for (const auto& [p0, p1] : mesh.open_edges) {
    push_line_vert(out.open_edges, p0, Rgb{0.98f, 0.10f, 0.10f});
    push_line_vert(out.open_edges, p1, Rgb{0.98f, 0.10f, 0.10f});
  }
  const double mrad = std::max(1e-3, out.bbox.diagonal() * 0.025);
  auto push_marker = [&](const api::DiagnosticMarker& m) {
    const Rgb mc = (m.kind == 3)
                       ? Rgb{1.0f, 0.22f, 0.12f}
                       : (m.kind == 2 ? Rgb{0.96f, 0.12f, 0.85f}
                                      : (m.kind == 1 ? Rgb{1.0f, 0.55f, 0.0f} : Rgb{0.98f, 0.10f, 0.10f}));
    const Vec3& c = m.position;
    push_line_vert(out.open_edges, {c.x - mrad, c.y, c.z}, mc); push_line_vert(out.open_edges, {c.x + mrad, c.y, c.z}, mc);
    push_line_vert(out.open_edges, {c.x, c.y - mrad, c.z}, mc); push_line_vert(out.open_edges, {c.x, c.y + mrad, c.z}, mc);
    push_line_vert(out.open_edges, {c.x, c.y, c.z - mrad}, mc); push_line_vert(out.open_edges, {c.x, c.y, c.z + mrad}, mc);
  };
  for (const auto& m : mesh.issue_markers) if (m.kind != 3) push_marker(m);
  for (const auto& m : mesh.issue_markers) {
    if (m.kind == 3) { push_marker(m); out.poor_tet_marker_verts += 6; }
  }
  return out;
}

void update_scene_colors_in_place(
    std::vector<float>& triangles,
    const std::vector<float>& tri_ids,
    const std::vector<float>& tri_quality,
    const std::set<std::uint32_t>& issue_volumes,
    const std::set<std::uint32_t>& overlap_volumes,
    ColorByMode color_by,
    const std::map<std::uint32_t, std::string>& vol_materials,
    const std::map<std::uint32_t, std::string>& surf_bcs,
    const std::set<std::uint32_t>& selected_volumes,
    const std::set<std::uint32_t>& hidden_volumes,
    std::uint32_t hovered_volume,
    std::uint32_t selected_surface) {
  const std::size_t n_verts = tri_ids.size() / 2;
  if (triangles.size() < n_verts * 9) return;
  for (std::size_t v = 0; v < n_verts; ++v) {
    const std::uint32_t vid = static_cast<std::uint32_t>(tri_ids[v * 2]);
    const std::uint32_t sid = static_cast<std::uint32_t>(tri_ids[v * 2 + 1]);
    if (hidden_volumes.count(vid) != 0) {
      triangles[v * 9 + 6] = -1.0f;
      triangles[v * 9 + 7] = -1.0f;
      triangles[v * 9 + 8] = -1.0f;
      continue;
    }
    const std::size_t ti = v / 3;
    const float heat = (ti < tri_quality.size()) ? tri_quality[ti] : 0.0f;
    Rgb col = resolve_color(color_by, vid, sid, issue_volumes.count(vid) != 0,
                            overlap_volumes.count(vid) != 0, heat, vol_materials, surf_bcs);
    if (selected_surface != 0 && sid == selected_surface) {
      col = mix_rgb(col, Rgb{0.05f, 0.85f, 0.95f}, 0.65f);
    } else if (selected_volumes.count(vid) != 0) {
      col = mix_rgb(col, Rgb{0.98f, 0.78f, 0.18f}, 0.52f);
    } else if (hovered_volume != 0 && vid == hovered_volume) {
      col = mix_rgb(col, Rgb{1.0f, 1.0f, 1.0f}, 0.25f);
    }
    triangles[v * 9 + 6] = col.r;
    triangles[v * 9 + 7] = col.g;
    triangles[v * 9 + 8] = col.b;
  }
}

Bvh build_mesh_bvh(const api::MeshBuffer& mesh) {
  Bvh bvh;
  if (mesh.triangles.empty()) return bvh;
  std::vector<BBox> boxes;
  boxes.reserve(mesh.triangles.size());
  for (const auto& t : mesh.triangles) {
    BBox b;
    b.expand(mesh.nodes[t[0]]);
    b.expand(mesh.nodes[t[1]]);
    b.expand(mesh.nodes[t[2]]);
    boxes.push_back(b);
  }
  bvh.build(boxes);
  return bvh;
}

PickResult pick_mesh_ray(const api::MeshBuffer& mesh,
                         const Vec3& ray_origin,
                         const Vec3& ray_dir,
                         const std::set<std::uint32_t>& hidden_volumes,
                         bool clip_enabled,
                         const std::array<double, 4>& clip_plane,
                         const Bvh* bvh) {
  PickResult best;
  double best_t = std::numeric_limits<double>::infinity();

  auto test_triangle = [&](std::size_t i) {
    const std::uint32_t vid =
        (i < mesh.tri_volume_ids.size()) ? mesh.tri_volume_ids[i] : 0;
    if (hidden_volumes.count(vid) != 0) return;

    const auto& tri = mesh.triangles[i];
    const Vec3& a = mesh.nodes[tri[0]];
    const Vec3& b = mesh.nodes[tri[1]];
    const Vec3& c = mesh.nodes[tri[2]];

    const Vec3 e1 = b - a;
    const Vec3 e2 = c - a;
    const Vec3 pvec = cross(ray_dir, e2);
    const double det = dot(e1, pvec);
    if (std::abs(det) < 1e-12) return;

    const double inv_det = 1.0 / det;
    const Vec3 tvec = ray_origin - a;
    const double u = dot(tvec, pvec) * inv_det;
    if (u < 0.0 || u > 1.0) return;

    const Vec3 qvec = cross(tvec, e1);
    const double v = dot(ray_dir, qvec) * inv_det;
    if (v < 0.0 || u + v > 1.0) return;

    const double t = dot(e2, qvec) * inv_det;
    if (t <= 1e-6 || t >= best_t) return;

    const Vec3 hit_pt = ray_origin + ray_dir * t;
    if (clip_enabled) {
      const double side = clip_plane[0] * hit_pt.x + clip_plane[1] * hit_pt.y +
                          clip_plane[2] * hit_pt.z + clip_plane[3];
      if (side < 0.0) return;
    }

    best_t = t;
    best.hit = true;
    best.volume_id = vid;
    best.surface_id = (i < mesh.tri_surface_ids.size()) ? mesh.tri_surface_ids[i] : 0;
    best.triangle_index = static_cast<std::uint32_t>(i);
    best.hit_point = hit_pt;
  };

  if (bvh && !bvh->empty()) {
    std::vector<std::uint32_t> candidates;
    bvh->query_ray(Ray{ray_origin, ray_dir}, 1e-6, 1e12, candidates);
    for (std::uint32_t idx : candidates) {
      if (idx < mesh.triangles.size()) test_triangle(idx);
    }
    return best;
  }

  for (std::size_t i = 0; i < mesh.triangles.size(); ++i) {
    test_triangle(i);
  }
  return best;
}

int snap_measure_plane_point(const BBox& bbox,
                             int plane_mode,
                             double world_tol,
                             bool has_p1,
                             const Vec3& p1,
                             bool ortho_lock,
                             Vec3& pt) {
  if (plane_mode < 1 || plane_mode > 3) return 0;
  const Vec3 ctr = bbox.empty() ? Vec3{0, 0, 0} : bbox.center();
  double& u = (plane_mode == 2) ? pt.y : pt.x;
  double& v = (plane_mode == 1) ? pt.y : pt.z;
  double& w = (plane_mode == 1) ? pt.z : (plane_mode == 2 ? pt.x : pt.y);
  const double cu = (plane_mode == 2) ? ctr.y : ctr.x;
  const double cv = (plane_mode == 1) ? ctr.y : ctr.z;
  const double cw = (plane_mode == 1) ? ctr.z : (plane_mode == 2 ? ctr.x : ctr.y);
  w = cw;
  if (has_p1) {
    const double p1u = (plane_mode == 2) ? p1.y : p1.x;
    const double p1v = (plane_mode == 1) ? p1.y : p1.z;
    const double du = std::abs(u - p1u);
    const double dv = std::abs(v - p1v);
    if (ortho_lock) {
      if (du < dv) u = p1u; else v = p1v;
    } else if (du <= world_tol && du < dv) {
      u = p1u;
    } else if (dv <= world_tol) {
      v = p1v;
    }
  }
  const bool snap_u = std::abs(u - cu) <= world_tol;
  const bool snap_v = std::abs(v - cv) <= world_tol;
  if (snap_u) u = cu;
  if (snap_v) v = cv;
  return (snap_v ? 1 : 0) | (snap_u ? 2 : 0);
}

}  // namespace meshx::gui
