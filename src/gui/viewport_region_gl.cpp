// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/viewport_widget.hpp"

#include <QPainter>
#include <QPen>
#include <QPolygonF>

#include <algorithm>
#include <cmath>

namespace meshx::gui {
namespace {

void push_seg(std::vector<float>& dst, const Vec3& a, const Vec3& b, const Rgb& c) {
  auto v = [&](const Vec3& p) {
    dst.push_back(static_cast<float>(p.x)); dst.push_back(static_cast<float>(p.y)); dst.push_back(static_cast<float>(p.z));
    dst.push_back(0.0f); dst.push_back(0.0f); dst.push_back(1.0f);
    dst.push_back(c.r); dst.push_back(c.g); dst.push_back(c.b);
  };
  v(a); v(b);
}

void add_circle(std::vector<float>& dst, const Vec3& ctr, const Vec3& u, const Vec3& v,
                double r, const Rgb& col, int segs = 28) {
  constexpr double kTwoPi = 6.283185307179586;
  for (int i = 0; i < segs; ++i) {
    const double a0 = kTwoPi * i / segs, a1 = kTwoPi * (i + 1) / segs;
    push_seg(dst, ctr + u * (r * std::cos(a0)) + v * (r * std::sin(a0)),
             ctr + u * (r * std::cos(a1)) + v * (r * std::sin(a1)), col);
  }
}

void add_box_wire(std::vector<float>& dst, const Vec3& lo, const Vec3& hi, const Rgb& col) {
  const std::array<Vec3, 8> p{{{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z},
                               {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {lo.x, hi.y, hi.z}, {hi.x, hi.y, hi.z}}};
  static constexpr int e[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3},
                                   {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
  for (const auto& s : e) push_seg(dst, p[s[0]], p[s[1]], col);
}

void append_region_wire(std::vector<float>& dst, const api::RefinementRegionInfo& r, const Rgb& col) {
  if (r.shape == 0) {
    const double rad = std::max(1e-5, r.radius);
    add_circle(dst, r.center, {1, 0, 0}, {0, 1, 0}, rad, col);
    add_circle(dst, r.center, {1, 0, 0}, {0, 0, 1}, rad, col);
    add_circle(dst, r.center, {0, 1, 0}, {0, 0, 1}, rad, col);
  } else if (r.shape == 1) {
    const Vec3 h{0.5 * std::max(1e-5, r.size.x), 0.5 * std::max(1e-5, r.size.y), 0.5 * std::max(1e-5, r.size.z)};
    add_box_wire(dst, r.center - h, r.center + h, col);
  } else if (r.shape == 2) {
    Vec3 ax = normalized(r.axis);
    if (length_sq(ax) < 1e-12) ax = {0, 0, 1};
    Vec3 u = normalized((std::abs(ax.x) < 0.8) ? cross(ax, {1, 0, 0}) : cross(ax, {0, 1, 0}));
    const Vec3 v = normalized(cross(ax, u));
    const double rad = std::max(1e-5, r.radius);
    const double hl = 0.5 * std::max(rad * 2.0, r.size.y > 0.0 ? r.size.y : rad * 2.0);
    const Vec3 p0 = r.center - ax * hl, p1 = r.center + ax * hl;
    add_circle(dst, p0, u, v, rad, col);
    add_circle(dst, p1, u, v, rad, col);
    for (int k = 0; k < 4; ++k) {
      const Vec3 off = (k == 0 ? u : (k == 1 ? -u : (k == 2 ? v : -v))) * rad;
      push_seg(dst, p0 + off, p1 + off, col);
    }
  }
}

}  // namespace

void ViewportWidget::recolor_surface_only() {
  if (tri_vertex_data_.empty() || tri_id_data_.empty()) return;
  ++color_update_count_;
  saved_unpainted_rgb_.clear();
  update_scene_colors_in_place(tri_vertex_data_, tri_id_data_, tri_quality_data_,
                               cached_mesh_.issue_volume_ids, cached_mesh_.overlap_volume_ids,
                               color_by_, vol_materials_, surf_bcs_, selected_volumes_,
                               hidden_volumes_, hovered_volume_, selected_surface_);
  apply_multi_surface_highlight();
  colors_dirty_ = true;
}

void ViewportWidget::set_refinement_regions(const std::vector<api::RefinementRegionInfo>& regions,
                                            std::uint32_t active_region_id) {
  refinement_regions_ = regions;
  active_region_id_ = active_region_id;
  region_wire_dirty_ = true;
  recolor_surface_only();
  update();
}

void ViewportWidget::set_preview_region(const api::RefinementRegionInfo& region, bool enabled) {
  preview_region_ = region;
  has_preview_region_ = enabled;
  region_wire_dirty_ = true;
  recolor_surface_only();
  update();
}

void ViewportWidget::set_active_zone_shape(int shape) {
  active_zone_shape_ = std::clamp(shape, 0, 2);
  if (has_preview_region_ && preview_region_.shape != active_zone_shape_) {
    preview_region_.shape = active_zone_shape_;
    region_wire_dirty_ = true;
    recolor_surface_only();
    update();
  }
}

void ViewportWidget::set_brush_radius(double radius) {
  brush_radius_ = std::max(1e-4, radius);
  if (has_preview_region_) {
    if (preview_region_.shape == 0 || preview_region_.shape == 2) preview_region_.radius = brush_radius_;
    else if (preview_region_.shape == 1) preview_region_.size = {brush_radius_ * 2, brush_radius_ * 2, brush_radius_ * 2};
    region_wire_dirty_ = true;
    if (!zone_dragging_) recolor_surface_only();
  }
  update();
}

void ViewportWidget::clear_live_brush_cache() {
  painted_tri_indices_.clear();
  dirty_paint_tris_.clear();
  saved_unpainted_rgb_.clear();
  recolor_surface_only();
  update();
}

std::size_t ViewportWidget::saved_region_triangle_count(std::uint32_t region_id) const {
  auto it = saved_region_tris_.find(region_id);
  return (it != saved_region_tris_.end()) ? it->second.size() : 0;
}

void ViewportWidget::commit_painted_tris_for_region(std::uint32_t region_id) {
  if (region_id != 0 && !painted_tri_indices_.empty()) {
    auto& dst = saved_region_tris_[region_id];
    dst.insert(painted_tri_indices_.begin(), painted_tri_indices_.end());
  }
  clear_live_brush_cache();
}

void ViewportWidget::forget_saved_region_tris(std::uint32_t region_id) {
  if (region_id == 0) saved_region_tris_.clear();
  else saved_region_tris_.erase(region_id);
}

void ViewportWidget::clear_painted_selection() {
  painted_tri_indices_.clear();
  dirty_paint_tris_.clear();
  saved_unpainted_rgb_.clear();
  has_preview_region_ = false;
  zone_dragging_ = false;
  region_wire_dirty_ = true;
  recolor_surface_only();
  update();
  emit painted_region_updated({}, {}, {});
}

void ViewportWidget::setup_region_gl() {
  glGenVertexArrays(1, &region_wire_vao_);
  glGenBuffers(1, &region_wire_vbo_);
  glBindVertexArray(region_wire_vao_);
  glBindBuffer(GL_ARRAY_BUFFER, region_wire_vbo_);
  const GLsizei stride = 9 * sizeof(float);
  glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
  glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(3 * sizeof(float)));
  glEnableVertexAttribArray(2); glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(6 * sizeof(float)));
  glBindVertexArray(0);
}

void ViewportWidget::destroy_region_gl() {
  if (region_wire_vbo_) glDeleteBuffers(1, &region_wire_vbo_);
  if (region_wire_vao_) glDeleteVertexArrays(1, &region_wire_vao_);
  region_wire_vbo_ = 0;
  region_wire_vao_ = 0;
}

void ViewportWidget::rebuild_and_upload_regions() {
  if (!region_wire_dirty_) return;
  region_wire_dirty_ = false;
  region_wire_data_.clear();
  for (const auto& r : refinement_regions_) {
    const bool act = (r.id == active_region_id_);
    append_region_wire(region_wire_data_, r, act ? Rgb{0.05f, 0.88f, 0.96f} : Rgb{0.96f, 0.65f, 0.14f});
  }
  if (has_preview_region_) append_region_wire(region_wire_data_, preview_region_, Rgb{0.96f, 0.25f, 0.78f});
  glBindBuffer(GL_ARRAY_BUFFER, region_wire_vbo_);
  glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(region_wire_data_.size() * sizeof(float)),
               region_wire_data_.data(), GL_DYNAMIC_DRAW);
}

void ViewportWidget::flush_dirty_paint_vbos() {
  if (dirty_paint_tris_.empty() || !tri_vbo_) return;
  const std::size_t max_t = tri_vertex_data_.size() / 27;
  if (dirty_paint_tris_.size() > 8000) {
    dirty_paint_tris_.clear();
    glBindBuffer(GL_ARRAY_BUFFER, tri_vbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0,
                    static_cast<GLsizeiptr>(tri_vertex_data_.size() * sizeof(float)),
                    tri_vertex_data_.data());
    return;
  }
  std::sort(dirty_paint_tris_.begin(), dirty_paint_tris_.end());
  dirty_paint_tris_.erase(std::unique(dirty_paint_tris_.begin(), dirty_paint_tris_.end()),
                          dirty_paint_tris_.end());
  glBindBuffer(GL_ARRAY_BUFFER, tri_vbo_);
  std::size_t i = 0;
  while (i < dirty_paint_tris_.size()) {
    const std::size_t lo = dirty_paint_tris_[i];
    if (lo >= max_t) break;
    std::size_t hi = lo + 1;
    while (i + 1 < dirty_paint_tris_.size() && dirty_paint_tris_[i + 1] == hi && hi < max_t) {
      ++i; ++hi;
    }
    const std::size_t off = lo * 27;
    const std::size_t cnt = (hi - lo) * 27;
    glBufferSubData(GL_ARRAY_BUFFER, static_cast<GLintptr>(off * sizeof(float)),
                    static_cast<GLsizeiptr>(cnt * sizeof(float)), &tri_vertex_data_[off]);
    ++i;
  }
  dirty_paint_tris_.clear();
}

void ViewportWidget::draw_regions() {
  if (region_wire_data_.empty() || !region_wire_vao_) return;
  glBindVertexArray(region_wire_vao_);
  glLineWidth(2.4f);
  shader_->setUniformValue("u_clip_enabled", 0);
  shader_->setUniformValue("u_alpha", 0.95f);
  shader_->setUniformValue("u_unlit", 1);
  glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(region_wire_data_.size() / 9));
  glBindVertexArray(0);
}

void ViewportWidget::draw_region_2d_overlay(QPainter& p) {
  if (lasso_dragging_ && lasso_points_.size() >= 2) {
    QPolygonF poly;
    for (const QPointF& qp : lasso_points_) poly << qp;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(QColor(168, 85, 247, 230), 2.0, Qt::DashLine));
    p.setBrush(QColor(168, 85, 247, 45));
    p.drawPolygon(poly);
    p.restore();
  }
  if ((pick_mode_ == PickMode::PaintRegion || pick_mode_ == PickMode::EraseRegion) &&
      brush_hover_valid_ && height() > 0) {
    const double depth = camera_.is_orthographic()
                             ? camera_.distance()
                             : std::max(1e-4, length(brush_hover_pt_ - camera_.eye_position()));
    const double world_per_px = std::max(1e-6, depth * 0.9 / height());
    const double rad_px = std::clamp(brush_radius_ / world_per_px, 4.0, 220.0);
    const QColor col = (pick_mode_ == PickMode::EraseRegion)
                           ? QColor(239, 68, 68, 230)
                           : QColor(236, 72, 153, 230);
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(col, 1.8));
    p.setBrush(QColor(col.red(), col.green(), col.blue(), 35));
    p.drawEllipse(QPointF(last_mouse_), rad_px, rad_px);
    p.restore();
  }
}

}  // namespace meshx::gui
