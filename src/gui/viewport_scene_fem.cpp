// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/design_tokens.hpp"
#include "meshx/gui/viewport_scene.hpp"
#include "meshx/gui/viewport_widget.hpp"

#include <QMatrix4x4>
#include <QPainter>
#include <QPen>
#include <QVector3D>
#include <QVector4D>

#include <algorithm>
#include <array>
#include <cmath>
#include <set>

namespace meshx::gui {
namespace {

Rgb block_palette_color(std::size_t idx) {
  static constexpr std::array<Rgb, 10> kPalette = {{
      {0.34f, 0.65f, 0.94f}, {0.95f, 0.60f, 0.28f}, {0.36f, 0.80f, 0.55f},
      {0.91f, 0.43f, 0.49f}, {0.68f, 0.54f, 0.92f}, {0.93f, 0.80f, 0.34f},
      {0.28f, 0.82f, 0.84f}, {0.86f, 0.55f, 0.78f}, {0.56f, 0.78f, 0.38f},
      {0.48f, 0.62f, 0.90f},
  }};
  return kPalette[idx % kPalette.size()];
}

Rgb fem_sj_color(double sj) {
  const auto mix = [](Rgb a, Rgb b, float t) {
    return Rgb{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
  };
  if (sj <= 0.0) return Rgb{0.94f, 0.14f, 0.16f};
  const float t = std::clamp(static_cast<float>((0.5 - sj) / 0.5), 0.0f, 1.0f);
  const Rgb good{0.14f, 0.70f, 0.64f};
  const Rgb mid{0.96f, 0.78f, 0.18f};
  const Rgb bad{0.92f, 0.22f, 0.22f};
  return (t < 0.5f) ? mix(good, mid, t * 2.0f) : mix(mid, bad, (t - 0.5f) * 2.0f);
}

void push_vert(std::vector<float>& dst, const Vec3& p, const Vec3& n, const Rgb& c) {
  dst.push_back(static_cast<float>(p.x));
  dst.push_back(static_cast<float>(p.y));
  dst.push_back(static_cast<float>(p.z));
  dst.push_back(static_cast<float>(n.x));
  dst.push_back(static_cast<float>(n.y));
  dst.push_back(static_cast<float>(n.z));
  dst.push_back(c.r);
  dst.push_back(c.g);
  dst.push_back(c.b);
}

}  // namespace

TetSliceBuffers build_tet_slice_buffers(const api::MeshBuffer& mesh,
                                          const std::array<double, 4>& clip_plane,
                                          bool color_by_quality,
                                          const std::set<std::uint32_t>& hidden_volumes) {
  TetSliceBuffers out;
  if (mesh.tets.empty() || mesh.nodes.empty()) return out;

  const Vec3 pn = normalized(Vec3{clip_plane[0], clip_plane[1], clip_plane[2]});
  const Rgb cut_edge_col{0.12f, 0.14f, 0.18f};

  static constexpr std::array<std::pair<int, int>, 6> kEdges{{
      {0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3},
  }};

  for (std::size_t ti = 0; ti < mesh.tets.size(); ++ti) {
    const std::uint32_t bid = (ti < mesh.tet_block_ids.size()) ? mesh.tet_block_ids[ti] : 1;
    if (hidden_volumes.count(bid) != 0) continue;

    const auto& t = mesh.tets[ti];
    if (t[0] >= mesh.nodes.size() || t[1] >= mesh.nodes.size() ||
        t[2] >= mesh.nodes.size() || t[3] >= mesh.nodes.size()) {
      continue;
    }
    const Vec3 p[4]{mesh.nodes[t[0]], mesh.nodes[t[1]], mesh.nodes[t[2]], mesh.nodes[t[3]]};
    double d[4]{};
    double dmin = 1e30, dmax = -1e30;
    for (int k = 0; k < 4; ++k) {
      d[k] = clip_plane[0] * p[k].x + clip_plane[1] * p[k].y +
             clip_plane[2] * p[k].z + clip_plane[3];
      dmin = std::min(dmin, d[k]);
      dmax = std::max(dmax, d[k]);
    }
    if (dmin > 0.0 || dmax < 0.0) continue;

    std::vector<Vec3> pts;
    pts.reserve(4);
    for (const auto& [ea, eb] : kEdges) {
      const bool pos_a = (d[ea] >= 0.0);
      const bool pos_b = (d[eb] >= 0.0);
      if (pos_a == pos_b) continue;
      const double denom = d[ea] - d[eb];
      const double alpha = (std::abs(denom) > 1e-18) ? (d[ea] / denom) : 0.5;
      pts.push_back(p[ea] + (p[eb] - p[ea]) * std::clamp(alpha, 0.0, 1.0));
    }
    if (pts.size() < 3) continue;

    if (pts.size() == 4) {
      Vec3 center{};
      for (const auto& q : pts) center = center + q;
      center = center * 0.25;
      const Vec3 ref_u = normalized(pts[0] - center);
      const Vec3 ref_v = cross(pn, ref_u);
      std::sort(pts.begin(), pts.end(), [&](const Vec3& lhs, const Vec3& rhs) {
        const double al = std::atan2(dot(lhs - center, ref_v), dot(lhs - center, ref_u));
        const double ar = std::atan2(dot(rhs - center, ref_v), dot(rhs - center, ref_u));
        return al < ar;
      });
    }

    const Rgb col = (color_by_quality && ti < mesh.tet_scaled_jacobians.size())
                        ? fem_sj_color(mesh.tet_scaled_jacobians[ti])
                        : block_palette_color(bid);

    push_vert(out.tris, pts[0], pn, col);
    push_vert(out.tris, pts[1], pn, col);
    push_vert(out.tris, pts[2], pn, col);
    if (pts.size() == 4) {
      push_vert(out.tris, pts[0], pn, col);
      push_vert(out.tris, pts[2], pn, col);
      push_vert(out.tris, pts[3], pn, col);
    }

    for (std::size_t k = 0; k < pts.size(); ++k) {
      push_vert(out.edges, pts[k], pn, cut_edge_col);
      push_vert(out.edges, pts[(k + 1) % pts.size()], pn, cut_edge_col);
    }
  }
  return out;
}

std::vector<float> build_tet_wireframe_edges(const api::MeshBuffer& mesh,
                                             const std::set<std::uint32_t>& hidden_volumes) {
  std::vector<float> out;
  if (mesh.tets.empty() || mesh.nodes.empty()) return out;
  static constexpr std::array<std::pair<int, int>, 6> kEdges{{
      {0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3},
  }};
  std::vector<std::uint64_t> keys;
  keys.reserve(mesh.tets.size() * 6);
  const std::size_t n_nodes = mesh.nodes.size();
  for (std::size_t ti = 0; ti < mesh.tets.size(); ++ti) {
    const std::uint32_t bid = (ti < mesh.tet_block_ids.size()) ? mesh.tet_block_ids[ti] : 1;
    if (hidden_volumes.count(bid) != 0) continue;
    const auto& t = mesh.tets[ti];
    if (t[0] >= n_nodes || t[1] >= n_nodes || t[2] >= n_nodes || t[3] >= n_nodes) continue;
    for (const auto& [ea, eb] : kEdges) {
      const std::uint32_t lo = std::min(t[ea], t[eb]);
      const std::uint32_t hi = std::max(t[ea], t[eb]);
      keys.push_back((static_cast<std::uint64_t>(lo) << 32) | hi);
    }
  }
  std::sort(keys.begin(), keys.end());
  keys.erase(std::unique(keys.begin(), keys.end()), keys.end());

  const Vec3 n{0.0, 0.0, 1.0};
  const Rgb col{0.18f, 0.22f, 0.28f};
  out.reserve(keys.size() * 18);
  for (std::uint64_t ek : keys) {
    const auto a = static_cast<std::uint32_t>(ek >> 32);
    const auto b = static_cast<std::uint32_t>(ek);
    push_vert(out, mesh.nodes[a], n, col);
    push_vert(out, mesh.nodes[b], n, col);
  }
  return out;
}

void ViewportWidget::setup_tet_slice_gl() {
  auto setup = [&](GLuint& vao, GLuint& vbo) {
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    const GLsizei stride = 9 * sizeof(float);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(6 * sizeof(float)));
    glBindVertexArray(0);
  };
  setup(tet_slice_tri_vao_, tet_slice_tri_vbo_);
  setup(tet_slice_edge_vao_, tet_slice_edge_vbo_);
  setup(tet_wire_vao_, tet_wire_vbo_);
}

void ViewportWidget::destroy_tet_slice_gl() {
  for (GLuint* b : {&tet_slice_tri_vbo_, &tet_slice_edge_vbo_, &tet_wire_vbo_}) {
    if (*b) glDeleteBuffers(1, b);
  }
  for (GLuint* a : {&tet_slice_tri_vao_, &tet_slice_edge_vao_, &tet_wire_vao_}) {
    if (*a) glDeleteVertexArrays(1, a);
  }
}

void ViewportWidget::rebuild_tet_wireframe_cpu() {
  if (!show_volume_edges_ || cached_mesh_.tets.empty()) tet_wire_data_.clear();
  else tet_wire_data_ = build_tet_wireframe_edges(cached_mesh_, hidden_volumes_);
  tet_wire_dirty_ = true;
}

void ViewportWidget::rebuild_and_upload_tet_slice() {
  if (tet_wire_dirty_) {
    tet_wire_dirty_ = false;
    glBindBuffer(GL_ARRAY_BUFFER, tet_wire_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(tet_wire_data_.size() * sizeof(float)),
                 tet_wire_data_.data(), GL_STATIC_DRAW);
  }
  if (!tet_slice_dirty_) return;
  tet_slice_dirty_ = false;
  if (clip_axis_ == ClipAxis::None || cached_mesh_.tets.empty()) {
    tet_slice_tri_data_.clear();
    tet_slice_edge_data_.clear();
    return;
  }
  const bool by_qual = (color_by_ == ColorByMode::QualityHeatmap ||
                        color_by_ == ColorByMode::FemQuality);
  auto sb = build_tet_slice_buffers(cached_mesh_, active_clip_plane(), by_qual, hidden_volumes_);
  tet_slice_tri_data_ = std::move(sb.tris);
  tet_slice_edge_data_ = std::move(sb.edges);
  glBindBuffer(GL_ARRAY_BUFFER, tet_slice_tri_vbo_);
  glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(tet_slice_tri_data_.size() * sizeof(float)),
               tet_slice_tri_data_.data(), GL_DYNAMIC_DRAW);
  glBindBuffer(GL_ARRAY_BUFFER, tet_slice_edge_vbo_);
  glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(tet_slice_edge_data_.size() * sizeof(float)),
               tet_slice_edge_data_.data(), GL_DYNAMIC_DRAW);
}

void ViewportWidget::draw_tet_slice() {
  if (clip_axis_ == ClipAxis::None || tet_slice_tri_data_.empty()) return;
  shader_->setUniformValue("u_clip_enabled", 0);
  shader_->setUniformValue("u_unlit", 0);
  shader_->setUniformValue("u_alpha", 1.0f);
  glBindVertexArray(tet_slice_tri_vao_);
  glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(tet_slice_tri_data_.size() / 9));
  glBindVertexArray(0);
  if (!tet_slice_edge_data_.empty()) {
    shader_->setUniformValue("u_unlit", 1);
    glLineWidth(1.2f);
    glBindVertexArray(tet_slice_edge_vao_);
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(tet_slice_edge_data_.size() / 9));
    glBindVertexArray(0);
  }
}

void ViewportWidget::draw_tet_wireframe() {
  if (!show_volume_edges_ || tet_wire_data_.empty()) return;
  const Tokens& tok = tokens_for(dark_theme_ ? ThemeMode::Dark : ThemeMode::Light);
  const bool clip_on = (clip_axis_ != ClipAxis::None && !mesh_bbox_.empty());
  shader_->setUniformValue("u_clip_enabled", clip_on ? 1 : 0);
  shader_->setUniformValue("u_unlit", 1);
  shader_->setUniformValue("u_use_override", 1);
  shader_->setUniformValue("u_override_col",
                           QVector3D(tok.mesh_edge_overlay.r, tok.mesh_edge_overlay.g, tok.mesh_edge_overlay.b));
  const bool wire = (render_mode_ == RenderMode::Wireframe);
  shader_->setUniformValue("u_alpha", wire ? 0.85f : 0.45f);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  glDepthMask(GL_FALSE);
  glLineWidth(1.0f);
  glBindVertexArray(tet_wire_vao_);
  glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(tet_wire_data_.size() / 9));
  glBindVertexArray(0);
  glDepthMask(GL_TRUE);
  glDisable(GL_BLEND);
  shader_->setUniformValue("u_use_override", 0);
}

void ViewportWidget::set_selected_surfaces(const std::set<std::uint32_t>& surf_ids) {
  selected_surfaces_ = surf_ids;
  selected_surface_ = surf_ids.empty() ? 0 : *surf_ids.begin();
  selected_volumes_.clear();
  highlighted_node_points_.clear();
  recolor_mesh_vertices();
  update();
}

void ViewportWidget::set_highlighted_nodeset(const std::vector<std::uint32_t>& node_indices,
                                             const std::set<std::uint32_t>& surface_ids) {
  selected_volumes_.clear();
  selected_surface_ = 0;
  selected_surfaces_.clear();
  highlighted_node_points_.clear();

  std::set<std::uint32_t> unique_idx(node_indices.begin(), node_indices.end());
  if (!surface_ids.empty()) {
    const std::size_t n_tris =
        std::min(cached_mesh_.triangles.size(), cached_mesh_.tri_surface_ids.size());
    for (std::size_t t = 0; t < n_tris; ++t) {
      if (surface_ids.count(cached_mesh_.tri_surface_ids[t]) != 0) {
        for (std::uint32_t vi : cached_mesh_.triangles[t]) unique_idx.insert(vi);
      }
    }
  }
  highlighted_node_points_.reserve(unique_idx.size());
  for (std::uint32_t idx : unique_idx) {
    if (idx < cached_mesh_.nodes.size()) {
      highlighted_node_points_.push_back(cached_mesh_.nodes[idx]);
    }
  }
  recolor_mesh_vertices();
  update();
}

void ViewportWidget::apply_multi_surface_highlight() {
  if (selected_surfaces_.size() > 1) {
    const std::size_t n_verts = tri_id_data_.size() / 2;
    if (tri_vertex_data_.size() < n_verts * 9) return;
    for (std::size_t v = 0; v < n_verts; ++v) {
      if (tri_vertex_data_[v * 9 + 6] < 0.0f) continue;
      const std::uint32_t sid = static_cast<std::uint32_t>(tri_id_data_[v * 2 + 1]);
      if (sid != selected_surface_ && selected_surfaces_.count(sid) != 0) {
        tri_vertex_data_[v * 9 + 6] = tri_vertex_data_[v * 9 + 6] * 0.35f + 0.05f * 0.65f;
        tri_vertex_data_[v * 9 + 7] = tri_vertex_data_[v * 9 + 7] * 0.35f + 0.85f * 0.65f;
        tri_vertex_data_[v * 9 + 8] = tri_vertex_data_[v * 9 + 8] * 0.35f + 0.95f * 0.65f;
      }
    }
  }
  apply_region_paint_highlight();
}

void ViewportWidget::draw_highlighted_nodes(QPainter& p,
                                            const std::array<float, 16>& proj,
                                            const std::array<float, 16>& view) {
  if (highlighted_node_points_.empty()) return;
  QMatrix4x4 m_proj, m_view;
  for (int c = 0; c < 4; ++c) {
    for (int r = 0; r < 4; ++r) {
      m_proj(r, c) = proj[c * 4 + r];
      m_view(r, c) = view[c * 4 + r];
    }
  }
  const QMatrix4x4 vp = m_proj * m_view;
  const float w_px = static_cast<float>(width());
  const float h_px = static_cast<float>(height());

  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setPen(QPen(QColor(15, 23, 42, 220), 1.2));
  p.setBrush(QColor(249, 115, 22, 235));

  for (const Vec3& pt : highlighted_node_points_) {
    const QVector4D clip = vp * QVector4D(static_cast<float>(pt.x), static_cast<float>(pt.y),
                                          static_cast<float>(pt.z), 1.0f);
    if (clip.w() <= 1e-4f) continue;
    const float ndc_x = clip.x() / clip.w();
    const float ndc_y = clip.y() / clip.w();
    if (ndc_x < -1.05f || ndc_x > 1.05f || ndc_y < -1.05f || ndc_y > 1.05f) continue;
    const QPointF sp((ndc_x * 0.5f + 0.5f) * w_px, (0.5f - ndc_y * 0.5f) * h_px);
    p.drawEllipse(sp, 3.4, 3.4);
  }
  p.restore();
}

}  // namespace meshx::gui
