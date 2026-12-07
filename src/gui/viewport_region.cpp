// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/viewport_widget.hpp"

#include <QMatrix4x4>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QPolygonF>
#include <QVector3D>
#include <QVector4D>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace meshx::gui {
namespace {

BBox region_bbox(const api::RefinementRegionInfo& r) {
  BBox b;
  if (r.shape == 0) {
    const double rad = std::max(1e-6, r.radius);
    b.lo = r.center - Vec3{rad, rad, rad}; b.hi = r.center + Vec3{rad, rad, rad};
  } else if (r.shape == 1) {
    const Vec3 h{0.5 * std::max(1e-6, r.size.x), 0.5 * std::max(1e-6, r.size.y), 0.5 * std::max(1e-6, r.size.z)};
    b.lo = r.center - h; b.hi = r.center + h;
  } else if (r.shape == 2) {
    const double ex = 0.5 * std::max(r.radius * 2.0, r.size.y) + r.radius;
    b.lo = r.center - Vec3{ex, ex, ex}; b.hi = r.center + Vec3{ex, ex, ex};
  }
  return b;
}

bool point_in_region_shape(const api::RefinementRegionInfo& r, const Vec3& p) {
  if (r.shape == 0) return length(p - r.center) <= std::max(1e-6, r.radius);
  if (r.shape == 1) {
    return std::abs(p.x - r.center.x) <= 0.5 * std::max(1e-6, r.size.x) &&
           std::abs(p.y - r.center.y) <= 0.5 * std::max(1e-6, r.size.y) &&
           std::abs(p.z - r.center.z) <= 0.5 * std::max(1e-6, r.size.z);
  }
  if (r.shape == 2) {
    Vec3 ax = normalized(r.axis);
    if (length_sq(ax) < 1e-12) ax = {0.0, 0.0, 1.0};
    const Vec3 d = p - r.center;
    const double hl = 0.5 * std::max(r.radius * 2.0, r.size.y > 0.0 ? r.size.y : r.radius * 2.0);
    const double along = dot(d, ax);
    if (std::abs(along) > hl) return false;
    return length(d - ax * along) <= std::max(1e-6, r.radius);
  }
  return false;
}

std::vector<Vec3> cluster_seed_points(const std::vector<Vec3>& pts, double radius) {
  if (pts.size() <= 96) return pts;
  double step = std::max(radius * 0.45, 1e-4);
  struct Cell { Vec3 sum{}; int n = 0; };
  std::map<std::tuple<long long, long long, long long>, Cell> grid;
  for (int pass = 0; pass < 12; ++pass) {
    grid.clear();
    for (const Vec3& p : pts) {
      auto& c = grid[{static_cast<long long>(std::llround(p.x / step)),
                      static_cast<long long>(std::llround(p.y / step)),
                      static_cast<long long>(std::llround(p.z / step))}];
      c.sum = c.sum + p; ++c.n;
    }
    if (grid.size() <= 96) break;
    step *= 1.35;
  }
  std::vector<Vec3> out;
  out.reserve(grid.size());
  for (const auto& [_, c] : grid) out.push_back(c.sum / static_cast<double>(c.n));
  return out;
}

Vec3 closest_pt_segment(const Vec3& p, const Vec3& a, const Vec3& b) {
  const Vec3 ab = b - a;
  const double d2 = dot(ab, ab);
  if (d2 <= 1e-24) return a;
  return a + ab * std::clamp(dot(p - a, ab) / d2, 0.0, 1.0);
}

double point_triangle_dist_sq(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
  const Vec3 ab = b - a, ac = c - a, ap = p - a;
  const double d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0.0 && d2 <= 0.0) return length_sq(ap);
  const Vec3 bp = p - b;
  const double d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0.0 && d4 <= d3) return length_sq(bp);
  const double vc = d1 * d4 - d3 * d2;
  if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) return length_sq(a + ab * (d1 / (d1 - d3)) - p);
  const Vec3 cp = p - c;
  const double d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0.0 && d5 <= d6) return length_sq(cp);
  const double vb = d5 * d2 - d1 * d6;
  if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) return length_sq(a + ac * (d2 / (d2 - d6)) - p);
  const double va = d3 * d6 - d5 * d4;
  if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) {
    return length_sq(b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6))) - p);
  }
  const double den = 1.0 / (va + vb + vc);
  return length_sq(a + ab * (vb * den) + ac * (vc * den) - p);
}

}  // namespace

void ViewportWidget::apply_region_paint_highlight() {
  if (tri_vertex_data_.empty()) return;
  const std::size_t max_t = tri_vertex_data_.size() / 27;
  std::vector<std::uint8_t> seen(max_t, 0);
  const Rgb kPink{0.95f, 0.24f, 0.78f};
  const Rgb kActive{0.05f, 0.85f, 0.96f};
  auto tint_tri = [&](std::size_t ti, const Rgb& col) {
    if (ti >= max_t || seen[ti]) return;
    seen[ti] = 1;
    std::array<float, 9> orig{};
    for (int k = 0; k < 3; ++k) {
      const std::size_t off = (ti * 3 + static_cast<std::size_t>(k)) * 9;
      if (tri_vertex_data_[off + 6] < 0.0f) return;
      orig[static_cast<std::size_t>(k) * 3 + 0] = tri_vertex_data_[off + 6];
      orig[static_cast<std::size_t>(k) * 3 + 1] = tri_vertex_data_[off + 7];
      orig[static_cast<std::size_t>(k) * 3 + 2] = tri_vertex_data_[off + 8];
      tri_vertex_data_[off + 6] = tri_vertex_data_[off + 6] * 0.28f + col.r * 0.72f;
      tri_vertex_data_[off + 7] = tri_vertex_data_[off + 7] * 0.28f + col.g * 0.72f;
      tri_vertex_data_[off + 8] = tri_vertex_data_[off + 8] * 0.28f + col.b * 0.72f;
    }
    saved_unpainted_rgb_.try_emplace(ti, orig);
  };
  std::vector<std::uint32_t> cand;
  auto tint_zone = [&](const api::RefinementRegionInfo& z, const Rgb& col) {
    if (mesh_bvh_.empty()) return;
    cand.clear();
    std::set<std::uint32_t> sv(z.scope_volumes.begin(), z.scope_volumes.end());
    std::set<std::uint32_t> ss(z.scope_surfaces.begin(), z.scope_surfaces.end());
    auto in_scope = [&](std::uint32_t i) -> bool {
      if (i >= cached_mesh_.triangles.size() || i >= max_t) return false;
      const std::uint32_t vid = (i < cached_mesh_.tri_volume_ids.size()) ? cached_mesh_.tri_volume_ids[i] : 0;
      const std::uint32_t sid = (i < cached_mesh_.tri_surface_ids.size()) ? cached_mesh_.tri_surface_ids[i] : 0;
      if (hidden_volumes_.count(vid) != 0) return false;
      if (z.scoped_only && !sv.empty() && sv.count(vid) == 0) return false;
      return !(z.scoped_only && !ss.empty() && ss.count(sid) == 0);
    };
    if (z.shape < 3) {
      mesh_bvh_.query_box(region_bbox(z), cand);
      for (std::uint32_t i : cand) {
        if (!in_scope(i)) continue;
        const auto& t = cached_mesh_.triangles[i];
        const Vec3 c = (cached_mesh_.nodes[t[0]] + cached_mesh_.nodes[t[1]] + cached_mesh_.nodes[t[2]]) / 3.0;
        if (point_in_region_shape(z, c)) tint_tri(i, col);
      }
    } else if (auto sit = saved_region_tris_.find(z.id); sit != saved_region_tris_.end()) {
      for (std::size_t ti : sit->second) {
        if (ti < cached_mesh_.triangles.size() && in_scope(static_cast<std::uint32_t>(ti))) tint_tri(ti, col);
      }
    } else if (!z.points.empty()) {
      const double rad = std::max(1e-4, z.radius), r2 = rad * rad;
      BBox b;
      for (const Vec3& p : z.points) b.expand(p);
      b.lo = b.lo - Vec3{rad, rad, rad};
      b.hi = b.hi + Vec3{rad, rad, rad};
      mesh_bvh_.query_box(b, cand);
      for (std::uint32_t i : cand) {
        if (!in_scope(i)) continue;
        const auto& t = cached_mesh_.triangles[i];
        const Vec3 c = (cached_mesh_.nodes[t[0]] + cached_mesh_.nodes[t[1]] + cached_mesh_.nodes[t[2]]) / 3.0;
        for (const Vec3& sp : z.points) { if (length_sq(c - sp) <= r2) { tint_tri(i, col); break; } }
      }
    }
  };
  if (active_region_id_ != 0) {
    for (const auto& r : refinement_regions_) if (r.id == active_region_id_) tint_zone(r, kActive);
  }
  for (const auto& r : refinement_regions_) if (r.id != active_region_id_) tint_zone(r, kPink);
  for (std::size_t ti : painted_tri_indices_) tint_tri(ti, kPink);
  if (has_preview_region_) tint_zone(preview_region_, kPink);
}

void ViewportWidget::emit_painted_region_summary() {
  std::set<std::uint32_t> hit_vols, hit_surfs, bnd_verts, int_verts;
  std::unordered_map<std::uint64_t, int> ecnt;
  auto ekey = [](std::uint32_t a, std::uint32_t b) { return (static_cast<std::uint64_t>(std::min(a, b)) << 32) | std::max(a, b); };
  for (std::size_t ti : painted_tri_indices_) {
    if (ti < cached_mesh_.triangles.size()) {
      const auto& t = cached_mesh_.triangles[ti];
      for (int k = 0; k < 3; ++k) ++ecnt[ekey(t[k], t[(k + 1) % 3])];
    }
  }
  for (const auto& [ek, cnt] : ecnt) {
    if (cnt == 1) { bnd_verts.insert(static_cast<std::uint32_t>(ek >> 32)); bnd_verts.insert(static_cast<std::uint32_t>(ek)); }
  }
  std::vector<Vec3> raw_pts;
  raw_pts.reserve(painted_tri_indices_.size() * 2 + ecnt.size());
  for (const auto& [ek, cnt] : ecnt) {
    const auto a = static_cast<std::uint32_t>(ek >> 32), b = static_cast<std::uint32_t>(ek);
    if (cnt >= 2) raw_pts.push_back((cached_mesh_.nodes[a] + cached_mesh_.nodes[b]) * 0.5);
    for (std::uint32_t v : {a, b}) if (!bnd_verts.count(v) && int_verts.insert(v).second) raw_pts.push_back(cached_mesh_.nodes[v]);
  }
  const double far2 = 2.56 * brush_radius_ * brush_radius_;
  for (std::size_t ti : painted_tri_indices_) {
    if (ti >= cached_mesh_.triangles.size()) continue;
    const auto& t = cached_mesh_.triangles[ti];
    const Vec3 c = (cached_mesh_.nodes[t[0]] + cached_mesh_.nodes[t[1]] + cached_mesh_.nodes[t[2]]) / 3.0;
    raw_pts.push_back(c);
    for (int k = 0; k < 3; ++k) if (length_sq(cached_mesh_.nodes[t[k]] - c) > far2) raw_pts.push_back((c * 2.0 + cached_mesh_.nodes[t[k]]) / 3.0);
    if (ti < cached_mesh_.tri_volume_ids.size() && cached_mesh_.tri_volume_ids[ti] != 0) hit_vols.insert(cached_mesh_.tri_volume_ids[ti]);
    if (ti < cached_mesh_.tri_surface_ids.size() && cached_mesh_.tri_surface_ids[ti] != 0) hit_surfs.insert(cached_mesh_.tri_surface_ids[ti]);
  }
  emit painted_region_updated(cluster_seed_points(raw_pts, brush_radius_), hit_vols, hit_surfs);
}

void ViewportWidget::paint_brush_stroke(const QPoint& from_pos, const QPoint& to_pos, bool erase) {
  if (cached_mesh_.triangles.empty()) return;
  const double dx = to_pos.x() - from_pos.x(), dy = to_pos.y() - from_pos.y();
  const double px_dist = std::hypot(dx, dy);
  const double depth = (has_paint_hit_ && !camera_.is_orthographic())
                           ? std::max(1e-4, length(last_paint_hit_ - camera_.eye_position()))
                           : std::max(1e-4, static_cast<double>(camera_.distance()));
  const double world_per_px = (height() > 0) ? std::max(1e-6, depth * 0.9 / height()) : 1.0;
  const double step_px = std::max(3.0, 0.45 * (brush_radius_ / world_per_px));
  const int steps = std::clamp(static_cast<int>(std::ceil(px_dist / step_px)), 1, 20);

  std::vector<Vec3> pts;
  std::vector<std::uint32_t> hit_tris;
  pts.reserve(static_cast<std::size_t>(steps) + 1);
  if (has_paint_hit_ && from_pos != to_pos) pts.push_back(last_paint_hit_);
  for (int s = 1; s <= steps; ++s) {
    const double u = static_cast<double>(s) / static_cast<double>(steps);
    const QPoint qp(qRound(from_pos.x() + dx * u), qRound(from_pos.y() + dy * u));
    const auto hit = pick_at(qp);
    if (!hit.hit) continue;
    pts.push_back(hit.hit_point);
    hit_tris.push_back(hit.triangle_index);
    last_paint_hit_ = hit.hit_point;
    has_paint_hit_ = true;
    brush_hover_valid_ = true;
    brush_hover_pt_ = hit.hit_point;
    if (erase && pick_mode_ == PickMode::EraseRegion) erase_stroke_pts_.push_back(hit.hit_point);
  }
  if (pts.empty()) return;

  BBox qb;
  for (const Vec3& p : pts) qb.expand(p);
  qb.lo = qb.lo - Vec3{brush_radius_, brush_radius_, brush_radius_};
  qb.hi = qb.hi + Vec3{brush_radius_, brush_radius_, brush_radius_};
  bvh_scratch_.clear();
  if (!mesh_bvh_.empty()) mesh_bvh_.query_box(qb, bvh_scratch_);
  else {
    bvh_scratch_.resize(cached_mesh_.triangles.size());
    for (std::size_t i = 0; i < bvh_scratch_.size(); ++i) bvh_scratch_[i] = static_cast<std::uint32_t>(i);
  }
  bvh_scratch_.insert(bvh_scratch_.end(), hit_tris.begin(), hit_tris.end());

  const double r2 = brush_radius_ * brush_radius_;
  const bool clip_on = (clip_axis_ != ClipAxis::None && !mesh_bbox_.empty());
  const auto cp = active_clip_plane();
  const std::size_t max_t = tri_vertex_data_.size() / 27;
  bool need_recolor = false;
  auto hit_fn = [&](std::uint32_t i) -> bool {
    for (std::uint32_t ht : hit_tris) if (ht == i) return true;
    return false;
  };
  for (std::uint32_t i : bvh_scratch_) {
    if (i >= cached_mesh_.triangles.size()) continue;
    const std::uint32_t vid = (i < cached_mesh_.tri_volume_ids.size()) ? cached_mesh_.tri_volume_ids[i] : 0;
    if (hidden_volumes_.count(vid) != 0) continue;
    const auto& t = cached_mesh_.triangles[i];
    const Vec3 &va = cached_mesh_.nodes[t[0]], &vb = cached_mesh_.nodes[t[1]], &vc = cached_mesh_.nodes[t[2]];
    const Vec3 c = (va + vb + vc) / 3.0;
    if (clip_on && (cp[0] * c.x + cp[1] * c.y + cp[2] * c.z + cp[3] < 0.0)) continue;
    bool near = hit_fn(i);
    if (!near && pts.size() == 1) near = (point_triangle_dist_sq(pts[0], va, vb, vc) <= r2);
    for (std::size_t k = 1; k < pts.size() && !near; ++k) {
      near = (point_triangle_dist_sq(closest_pt_segment(c, pts[k - 1], pts[k]), va, vb, vc) <= r2);
    }
    if (!near) continue;
    if (erase) {
      if (pick_mode_ == PickMode::EraseRegion) {
        for (auto& [_, tris] : saved_region_tris_) if (tris.erase(i) > 0) need_recolor = true;
      }
      if (painted_tri_indices_.erase(i) > 0 && i < max_t) {
        auto it = saved_unpainted_rgb_.find(i);
        if (it != saved_unpainted_rgb_.end() && refinement_regions_.empty()) {
          for (int k = 0; k < 3; ++k) {
            const std::size_t off = (static_cast<std::size_t>(i) * 3 + static_cast<std::size_t>(k)) * 9;
            tri_vertex_data_[off + 6] = it->second[k * 3];
            tri_vertex_data_[off + 7] = it->second[k * 3 + 1];
            tri_vertex_data_[off + 8] = it->second[k * 3 + 2];
          }
          saved_unpainted_rgb_.erase(it);
          dirty_paint_tris_.push_back(i);
        } else need_recolor = true;
      }
    } else if (painted_tri_indices_.insert(i).second && i < max_t) {
      std::array<float, 9> orig{};
      for (int k = 0; k < 3; ++k) {
        const std::size_t off = (static_cast<std::size_t>(i) * 3 + static_cast<std::size_t>(k)) * 9;
        if (tri_vertex_data_[off + 6] < 0.0f) continue;
        orig[k * 3] = tri_vertex_data_[off + 6]; orig[k * 3 + 1] = tri_vertex_data_[off + 7]; orig[k * 3 + 2] = tri_vertex_data_[off + 8];
        tri_vertex_data_[off + 6] = tri_vertex_data_[off + 6] * 0.28f + 0.95f * 0.72f;
        tri_vertex_data_[off + 7] = tri_vertex_data_[off + 7] * 0.28f + 0.24f * 0.72f;
        tri_vertex_data_[off + 8] = tri_vertex_data_[off + 8] * 0.28f + 0.78f * 0.72f;
      }
      saved_unpainted_rgb_.try_emplace(i, orig);
      dirty_paint_tris_.push_back(i);
    }
  }
  if (need_recolor) recolor_surface_only();
  update();
}

void ViewportWidget::apply_lasso_polygon(bool erase) {
  if (lasso_points_.size() < 3 || width() <= 0 || height() <= 0) return;
  QPolygonF poly;
  for (const QPointF& qp : lasso_points_) poly << qp;
  const QRectF bounds = poly.boundingRect();
  const auto proj = camera_.projection_matrix(static_cast<float>(width()) / height());
  const auto view = camera_.view_matrix();
  QMatrix4x4 m_proj, m_view;
  for (int c = 0; c < 4; ++c)
    for (int r = 0; r < 4; ++r) { m_proj(r, c) = proj[c * 4 + r]; m_view(r, c) = view[c * 4 + r]; }
  const QMatrix4x4 vp = m_proj * m_view;
  const bool clip_on = (clip_axis_ != ClipAxis::None && !mesh_bbox_.empty());
  const auto cp = active_clip_plane();
  auto in_lasso = [&](const Vec3& p) {
    if (clip_on && (cp[0] * p.x + cp[1] * p.y + cp[2] * p.z + cp[3] < 0.0)) return false;
    const QVector4D cl = vp * QVector4D(static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z), 1.0f);
    if (cl.w() <= 1e-6f) return false;
    const QPointF sp((cl.x() / cl.w() * 0.5f + 0.5f) * width(), (0.5f - cl.y() / cl.w() * 0.5f) * height());
    return bounds.contains(sp) && poly.containsPoint(sp, Qt::OddEvenFill);
  };
  for (std::size_t i = 0; i < cached_mesh_.triangles.size(); ++i) {
    const std::uint32_t vid = (i < cached_mesh_.tri_volume_ids.size()) ? cached_mesh_.tri_volume_ids[i] : 0;
    if (hidden_volumes_.count(vid) != 0) continue;
    const auto& t = cached_mesh_.triangles[i];
    const Vec3 c = (cached_mesh_.nodes[t[0]] + cached_mesh_.nodes[t[1]] + cached_mesh_.nodes[t[2]]) / 3.0;
    if (in_lasso(c)) {
      if (erase) painted_tri_indices_.erase(i);
      else painted_tri_indices_.insert(i);
    }
  }
  recolor_surface_only();
  update();
  emit_painted_region_summary();
}

void ViewportWidget::update_zone_drag(const QPoint& pos) {
  Vec3 drag_pt = zone_anchor_;
  Vec3 orig, dir;
  if (screen_ray(pos, orig, dir)) {
    const Vec3 vn = normalized(camera_.target() - camera_.eye_position());
    const double denom = dot(dir, vn);
    if (std::abs(denom) > 1e-6) {
      const double t = dot(zone_anchor_ - orig, vn) / denom;
      if (t > 0.0) drag_pt = orig + dir * t;
    }
  }
  const double min_r = std::max(1e-3, (mesh_bbox_.empty() ? 10.0 : mesh_bbox_.diagonal()) * 0.015);
  const Vec3 d = drag_pt - zone_anchor_;
  const double dist = std::max(min_r, length(d));
  preview_region_.shape = active_zone_shape_;
  preview_region_.center = zone_anchor_;
  preview_region_.radius = dist;
  const double min_ext = std::max(min_r * 2.0, dist * 0.7);
  preview_region_.size = {std::max(min_ext, std::abs(d.x) * 2.0),
                          std::max(min_ext, std::abs(d.y) * 2.0),
                          std::max(min_ext, std::abs(d.z) * 2.0)};
  if (active_zone_shape_ == 2) {
    preview_region_.axis = (length(d) > 1e-4) ? normalized(d) : Vec3{0.0, 0.0, 1.0};
    preview_region_.radius = std::max(min_r, dist * 0.45);
    preview_region_.size.y = std::max(min_r * 2.0, dist * 1.6);
  }
  has_preview_region_ = true;
  region_wire_dirty_ = true;
  if (cached_mesh_.triangles.size() < 200000) recolor_surface_only();
  update();
}

bool ViewportWidget::handle_region_wheel(QWheelEvent* event) {
  if ((event->modifiers() & Qt::ShiftModifier) == 0) return false;
  if (pick_mode_ != PickMode::PaintRegion && pick_mode_ != PickMode::EraseRegion &&
      pick_mode_ != PickMode::PlaceZone) {
    return false;
  }
  const double scale = (event->angleDelta().y() > 0) ? 1.15 : 0.87;
  set_brush_radius(brush_radius_ * scale);
  emit brush_size_wheel_changed(brush_radius_);
  return true;
}

bool ViewportWidget::handle_region_mouse_press(QMouseEvent* event) {
  if (event->button() != Qt::LeftButton) return false;
  if (pick_mode_ == PickMode::PaintRegion || pick_mode_ == PickMode::EraseRegion) {
    paint_dragging_ = true;
    has_paint_hit_ = false;
    last_paint_pos_ = event->pos();
    erase_stroke_pts_.clear();
    const bool erase = (pick_mode_ == PickMode::EraseRegion) || ((event->modifiers() & Qt::ControlModifier) != 0);
    paint_brush_stroke(event->pos(), event->pos(), erase);
    return true;
  }
  if (pick_mode_ == PickMode::LassoRegion) {
    lasso_dragging_ = true;
    lasso_points_.assign(1, QPointF(event->pos()));
    update();
    return true;
  }
  if (pick_mode_ == PickMode::PlaceZone) {
    const auto hit = pick_at(event->pos());
    if (!hit.hit) return false;
    if (has_preview_region_ && preview_region_.shape < 3) emit zone_commit_requested(preview_region_);
    zone_dragging_ = true;
    zone_anchor_ = hit.hit_point;
    preview_region_.shape = active_zone_shape_;
    preview_region_.center = zone_anchor_;
    preview_region_.radius = std::max(0.2, brush_radius_);
    preview_region_.size = {brush_radius_ * 2, brush_radius_ * 2, brush_radius_ * 2};
    if (active_zone_shape_ == 2) preview_region_.axis = {0.0, 0.0, 1.0};
    has_preview_region_ = true;
    region_wire_dirty_ = true;
    recolor_surface_only();
    update();
    return true;
  }
  return false;
}

bool ViewportWidget::handle_region_mouse_move(QMouseEvent* event) {
  if (paint_dragging_ && (event->buttons() & Qt::LeftButton)) {
    const QPoint pos = event->pos();
    if (pos != last_paint_pos_) {
      paint_brush_stroke(last_paint_pos_, pos, (pick_mode_ == PickMode::EraseRegion) || ((event->modifiers() & Qt::ControlModifier) != 0));
      last_paint_pos_ = pos;
    }
    return true;
  }
  if (zone_dragging_ && (event->buttons() & Qt::LeftButton)) {
    if (hover_timer_.elapsed() >= 16) { hover_timer_.restart(); update_zone_drag(event->pos()); }
    return true;
  }
  if (lasso_dragging_ && (event->buttons() & Qt::LeftButton)) {
    const QPointF p(event->pos());
    if (lasso_points_.empty() || QLineF(lasso_points_.back(), p).length() > 4.0) { lasso_points_.push_back(p); update(); }
    return true;
  }
  if (static_cast<int>(pick_mode_) >= 3 && !(event->buttons() & (Qt::LeftButton | Qt::RightButton | Qt::MiddleButton))) {
    setCursor(Qt::CrossCursor);
    if (hover_timer_.elapsed() >= 25) {
      hover_timer_.restart();
      const auto hit = pick_at(event->pos());
      brush_hover_valid_ = hit.hit;
      if (hit.hit) { brush_hover_pt_ = hit.hit_point; emit cursor_world_moved(true, hit.hit_point); }
      update();
    }
    return true;
  }
  return false;
}

bool ViewportWidget::handle_region_mouse_release(QMouseEvent* event) {
  if (paint_dragging_ && event->button() == Qt::LeftButton) {
    paint_dragging_ = false;
    emit_painted_region_summary();
    if (pick_mode_ == PickMode::EraseRegion && !erase_stroke_pts_.empty()) emit erase_stroke_finished(erase_stroke_pts_, brush_radius_);
    erase_stroke_pts_.clear();
    return true;
  }
  if (zone_dragging_ && event->button() == Qt::LeftButton) {
    zone_dragging_ = false;
    recolor_surface_only(); update();
    std::vector<std::uint32_t> cand;
    if (!mesh_bvh_.empty()) mesh_bvh_.query_box(region_bbox(preview_region_), cand);
    std::set<std::uint32_t> hit_vols, hit_surfs;
    for (std::uint32_t i : cand) {
      if (i >= cached_mesh_.triangles.size()) continue;
      const std::uint32_t vid = (i < cached_mesh_.tri_volume_ids.size()) ? cached_mesh_.tri_volume_ids[i] : 0;
      const std::uint32_t sid = (i < cached_mesh_.tri_surface_ids.size()) ? cached_mesh_.tri_surface_ids[i] : 0;
      if (hidden_volumes_.count(vid) != 0) continue;
      const auto& t = cached_mesh_.triangles[i];
      const Vec3 c = (cached_mesh_.nodes[t[0]] + cached_mesh_.nodes[t[1]] + cached_mesh_.nodes[t[2]]) / 3.0;
      if (point_in_region_shape(preview_region_, c)) { if (vid != 0) hit_vols.insert(vid); if (sid != 0) hit_surfs.insert(sid); }
    }
    emit zone_region_updated(preview_region_, hit_vols, hit_surfs);
    return true;
  }
  if (lasso_dragging_ && event->button() == Qt::LeftButton) {
    lasso_dragging_ = false;
    apply_lasso_polygon((event->modifiers() & Qt::ControlModifier) != 0);
    lasso_points_.clear(); update();
    return true;
  }
  return false;
}

}  // namespace meshx::gui
