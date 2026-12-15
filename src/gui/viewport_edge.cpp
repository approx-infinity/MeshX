// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/viewport_widget.hpp"

#include <QMatrix4x4>
#include <QVector4D>

#include <algorithm>
#include <cmath>
#include <limits>

#include "meshx/gui/design_tokens.hpp"

namespace meshx::gui {
namespace {

QMatrix4x4 mvp_matrix(const render::OrbitCamera& cam, int w, int h) {
  const float aspect = (h > 0) ? (static_cast<float>(w) / h) : 1.0f;
  const auto proj = cam.projection_matrix(aspect);
  const auto view = cam.view_matrix();
  QMatrix4x4 mp, mv;
  for (int c = 0; c < 4; ++c) {
    for (int r = 0; r < 4; ++r) {
      mp(r, c) = proj[c * 4 + r];
      mv(r, c) = view[c * 4 + r];
    }
  }
  return mp * mv;
}

void push_edge_vert(std::vector<float>& dst, const Vec3& p, const Rgb& c) {
  dst.push_back(static_cast<float>(p.x));
  dst.push_back(static_cast<float>(p.y));
  dst.push_back(static_cast<float>(p.z));
  dst.push_back(0.0f);
  dst.push_back(0.0f);
  dst.push_back(1.0f);
  dst.push_back(c.r);
  dst.push_back(c.g);
  dst.push_back(c.b);
}

Rgb highlight_edge_rgb(bool dark) {
  const Tokens& tok = tokens_for(dark ? ThemeMode::Dark : ThemeMode::Light);
  const QColor col(tok.status_warn);
  return Rgb{static_cast<float>(col.redF()),
             static_cast<float>(col.greenF()),
             static_cast<float>(col.blueF())};
}

}  // namespace

void ViewportWidget::set_selected_edge(std::uint32_t edge_id) {
  const bool had_other = !selected_volumes_.empty() || selected_surface_ != 0 ||
                         !selected_surfaces_.empty() || !highlighted_node_points_.empty();
  if (selected_edge_ == edge_id && !had_other) return;
  selected_edge_ = edge_id;
  selected_volumes_.clear();
  selected_surface_ = 0;
  selected_surfaces_.clear();
  highlighted_node_points_.clear();
  sel_edge_dirty_ = true;
  if (had_other) recolor_mesh_vertices();
  update();
}

void ViewportWidget::setup_sel_edge_gl() {
  glGenVertexArrays(1, &sel_edge_vao_);
  glGenBuffers(1, &sel_edge_vbo_);
  glBindVertexArray(sel_edge_vao_);
  glBindBuffer(GL_ARRAY_BUFFER, sel_edge_vbo_);
  const GLsizei stride = 9 * sizeof(float);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(3 * sizeof(float)));
  glEnableVertexAttribArray(2);
  glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(6 * sizeof(float)));
  glBindVertexArray(0);
}

void ViewportWidget::destroy_sel_edge_gl() {
  if (sel_edge_vbo_) glDeleteBuffers(1, &sel_edge_vbo_);
  if (sel_edge_vao_) glDeleteVertexArrays(1, &sel_edge_vao_);
  sel_edge_vbo_ = 0;
  sel_edge_vao_ = 0;
}

void ViewportWidget::rebuild_sel_edge_buffer() {
  sel_edge_dirty_ = false;
  sel_edge_vertex_data_.clear();
  if (selected_edge_ == 0) return;

  const Rgb col = highlight_edge_rgb(dark_theme_);
  if (!cached_mesh_.cad_edges.empty()) {
    for (const auto& seg : cached_mesh_.cad_edges) {
      if (seg.curve_id == selected_edge_) {
        push_edge_vert(sel_edge_vertex_data_, seg.a, col);
        push_edge_vert(sel_edge_vertex_data_, seg.b, col);
      }
    }
  } else {
    const std::size_t n_segs = feat_edge_vertex_data_.size() / 18;
    const std::size_t idx = static_cast<std::size_t>(selected_edge_ - 1);
    if (idx < n_segs) {
      const std::size_t base = idx * 18;
      const Vec3 a{feat_edge_vertex_data_[base + 0], feat_edge_vertex_data_[base + 1],
                   feat_edge_vertex_data_[base + 2]};
      const Vec3 b{feat_edge_vertex_data_[base + 9], feat_edge_vertex_data_[base + 10],
                   feat_edge_vertex_data_[base + 11]};
      push_edge_vert(sel_edge_vertex_data_, a, col);
      push_edge_vert(sel_edge_vertex_data_, b, col);
    }
  }
}

void ViewportWidget::draw_selected_edge() {
  if (!sel_edge_vao_) return;
  if (sel_edge_dirty_) {
    rebuild_sel_edge_buffer();
    glBindBuffer(GL_ARRAY_BUFFER, sel_edge_vbo_);
    glBufferData(GL_ARRAY_BUFFER,
                 static_cast<GLsizeiptr>(sel_edge_vertex_data_.size() * sizeof(float)),
                 sel_edge_vertex_data_.data(), GL_DYNAMIC_DRAW);
  }
  if (sel_edge_vertex_data_.empty()) return;

  glBindVertexArray(sel_edge_vao_);
  glLineWidth(3.5f);
  glDepthRange(0.0, 0.998);
  glDepthFunc(GL_LEQUAL);
  shader_->setUniformValue("u_unlit", 1);
  shader_->setUniformValue("u_alpha", 1.0f);
  glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(sel_edge_vertex_data_.size() / 9));
  glDepthFunc(GL_LESS);
  glDepthRange(0.0, 1.0);
  glLineWidth(1.0f);
  glBindVertexArray(0);
}

std::uint32_t ViewportWidget::pick_edge_at(const QPoint& pos) const {
  if (width() <= 0 || height() <= 0) return 0;
  const QMatrix4x4 mvp = mvp_matrix(camera_, width(), height());
  const bool clip_on = (clip_axis_ != ClipAxis::None && !mesh_bbox_.empty());
  const std::array<double, 4> clip_pl = clip_on ? active_clip_plane() : std::array<double, 4>{};

  bool has_surf_depth = false;
  double surf_ndc_z = 1.0;
  if (render_mode_ != RenderMode::Wireframe && render_mode_ != RenderMode::XRay) {
    const auto hit = pick_at(pos);
    if (hit.hit) {
      const QVector4D ch = mvp * QVector4D(static_cast<float>(hit.hit_point.x),
                                           static_cast<float>(hit.hit_point.y),
                                           static_cast<float>(hit.hit_point.z), 1.0f);
      if (std::abs(ch.w()) > 1e-6f) {
        surf_ndc_z = static_cast<double>(ch.z() / ch.w());
        has_surf_depth = true;
      }
    }
  }

  std::uint32_t best_id = 0;
  double best_dist = 8.5;
  double best_z = std::numeric_limits<double>::max();
  const double px = static_cast<double>(pos.x());
  const double py = static_cast<double>(pos.y());

  auto consider = [&](std::uint32_t id, const Vec3& a, const Vec3& b) {
    if (id == 0) return;
    const QVector4D c0 = mvp * QVector4D(static_cast<float>(a.x), static_cast<float>(a.y),
                                         static_cast<float>(a.z), 1.0f);
    const QVector4D c1 = mvp * QVector4D(static_cast<float>(b.x), static_cast<float>(b.y),
                                         static_cast<float>(b.z), 1.0f);
    if (c0.w() <= 1e-5f || c1.w() <= 1e-5f) return;

    const double sx0 = (c0.x() / c0.w() * 0.5 + 0.5) * width();
    const double sy0 = (0.5 - c0.y() / c0.w() * 0.5) * height();
    const double sz0 = c0.z() / c0.w();
    const double sx1 = (c1.x() / c1.w() * 0.5 + 0.5) * width();
    const double sy1 = (0.5 - c1.y() / c1.w() * 0.5) * height();
    const double sz1 = c1.z() / c1.w();

    const double vx = sx1 - sx0;
    const double vy = sy1 - sy0;
    const double len2 = vx * vx + vy * vy;
    const double t = (len2 > 1e-6) ? std::clamp(((px - sx0) * vx + (py - sy0) * vy) / len2, 0.0, 1.0) : 0.0;
    const double dx = px - (sx0 + t * vx);
    const double dy = py - (sy0 + t * vy);
    const double dist = std::hypot(dx, dy);
    if (dist > best_dist) return;

    if (clip_on) {
      const Vec3 wp = a * (1.0 - t) + b * t;
      if (clip_pl[0] * wp.x + clip_pl[1] * wp.y + clip_pl[2] * wp.z + clip_pl[3] < -1e-5) {
        return;
      }
    }
    const double z = (1.0 - t) * sz0 + t * sz1;
    if (has_surf_depth && z > surf_ndc_z + 0.008) return;
    if (dist < best_dist - 0.5 || (std::abs(dist - best_dist) <= 0.5 && z < best_z)) {
      best_dist = dist;
      best_z = z;
      best_id = id;
    }
  };

  if (!cached_mesh_.cad_edges.empty()) {
    for (const auto& seg : cached_mesh_.cad_edges) consider(seg.curve_id, seg.a, seg.b);
  } else {
    const std::size_t n_segs = feat_edge_vertex_data_.size() / 18;
    for (std::size_t i = 0; i < n_segs; ++i) {
      const std::size_t base = i * 18;
      const Vec3 a{feat_edge_vertex_data_[base + 0], feat_edge_vertex_data_[base + 1],
                   feat_edge_vertex_data_[base + 2]};
      const Vec3 b{feat_edge_vertex_data_[base + 9], feat_edge_vertex_data_[base + 10],
                   feat_edge_vertex_data_[base + 11]};
      consider(static_cast<std::uint32_t>(i + 1), a, b);
    }
  }
  return best_id;
}

}  // namespace meshx::gui
