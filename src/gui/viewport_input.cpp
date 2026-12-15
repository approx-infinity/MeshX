// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/viewport_widget.hpp"

#include <QKeyEvent>
#include <QMatrix4x4>
#include <QMenu>
#include <QMouseEvent>
#include <QVector4D>
#include <QWheelEvent>

#include <cmath>

#include "meshx/gui/viewport_hud.hpp"
#include "meshx/gui/viewport_overlay.hpp"

namespace meshx::gui {

void ViewportWidget::set_selected_volumes(const std::set<std::uint32_t>& vols) {
  if (selected_volumes_ == vols && selected_surface_ == 0 && selected_surfaces_.empty() &&
      highlighted_node_points_.empty() && selected_edge_ == 0) return;
  selected_volumes_ = vols;
  selected_surface_ = 0; selected_surfaces_.clear(); highlighted_node_points_.clear();
  if (selected_edge_ != 0) { selected_edge_ = 0; sel_edge_dirty_ = true; }
  recolor_mesh_vertices(); update();
}

void ViewportWidget::set_selected_surface(std::uint32_t surf_id) {
  if (selected_surface_ == surf_id && selected_surfaces_.empty() &&
      highlighted_node_points_.empty() && selected_edge_ == 0) return;
  selected_surface_ = surf_id;
  selected_volumes_.clear(); selected_surfaces_.clear(); highlighted_node_points_.clear();
  if (selected_edge_ != 0) { selected_edge_ = 0; sel_edge_dirty_ = true; }
  recolor_mesh_vertices(); update();
}

void ViewportWidget::set_pick_mode(PickMode mode) {
  pick_mode_ = mode;
  measure_hover_valid_ = false;
  grid_dirty_ = true;
  if (left_tb_) left_tb_->set_pick_mode(static_cast<int>(mode));
  const bool cross = (mode == PickMode::Measure || is_region_pick_mode(mode));
  setCursor(cross ? Qt::CrossCursor : Qt::ArrowCursor);
  paint_dragging_ = false; lasso_dragging_ = false; lasso_points_.clear();
  update();
}

void ViewportWidget::clear_measurement() {
  measure_stage_ = 0;
  measure_hover_valid_ = false;
  update();
}

void ViewportWidget::set_hidden_volumes(const std::set<std::uint32_t>& vols) {
  if (hidden_volumes_ == vols) return;
  hidden_volumes_ = vols;
  recolor_mesh_vertices();
  update();
}

void ViewportWidget::hide_selected() {
  if (selected_volumes_.empty()) return;
  for (std::uint32_t id : selected_volumes_) hidden_volumes_.insert(id);
  selected_volumes_.clear();
  recolor_mesh_vertices();
  update();
  emit visibility_changed(hidden_volumes_);
  emit selection_changed(selected_volumes_);
}

void ViewportWidget::isolate_selected() {
  if (selected_volumes_.empty()) return;
  hidden_volumes_.clear();
  for (const auto& [vid, _] : vol_materials_) {
    if (selected_volumes_.count(vid) == 0) hidden_volumes_.insert(vid);
  }
  recolor_mesh_vertices();
  update();
  emit visibility_changed(hidden_volumes_);
}

void ViewportWidget::show_all_volumes() {
  if (hidden_volumes_.empty()) return;
  hidden_volumes_.clear();
  recolor_mesh_vertices();
  update();
  emit visibility_changed(hidden_volumes_);
}

void ViewportWidget::zoom_to_selection() {
  if (selected_volumes_.empty()) { fit_view(); return; }
  BBox box;
  for (std::size_t i = 0; i < cached_mesh_.triangles.size(); ++i) {
    const std::uint32_t vid =
        (i < cached_mesh_.tri_volume_ids.size()) ? cached_mesh_.tri_volume_ids[i] : 0;
    if (selected_volumes_.count(vid) == 0) continue;
    const auto& t = cached_mesh_.triangles[i];
    box.expand(cached_mesh_.nodes[t[0]]);
    box.expand(cached_mesh_.nodes[t[1]]);
    box.expand(cached_mesh_.nodes[t[2]]);
  }
  camera_.fit_bbox(box.empty() ? mesh_bbox_ : box);
  update();
}

std::array<double, 4> ViewportWidget::active_clip_plane() const {
  const double s = clip_flipped_ ? 1.0 : -1.0;
  if (clip_axis_ == ClipAxis::X) {
    return {s, 0.0, 0.0, -s * (mesh_bbox_.lo.x + clip_pos_ * (mesh_bbox_.hi.x - mesh_bbox_.lo.x))};
  }
  if (clip_axis_ == ClipAxis::Y) {
    return {0.0, s, 0.0, -s * (mesh_bbox_.lo.y + clip_pos_ * (mesh_bbox_.hi.y - mesh_bbox_.lo.y))};
  }
  if (clip_axis_ == ClipAxis::View) {
    const Vec3 fwd = normalized(camera_.target() - camera_.eye_position());
    const Vec3 n = clip_flipped_ ? fwd : Vec3{-fwd.x, -fwd.y, -fwd.z};
    const Vec3 pt = mesh_bbox_.center() + fwd * ((clip_pos_ - 0.5) * mesh_bbox_.diagonal());
    return {n.x, n.y, n.z, -dot(n, pt)};
  }
  return {0.0, 0.0, s, -s * (mesh_bbox_.lo.z + clip_pos_ * (mesh_bbox_.hi.z - mesh_bbox_.lo.z))};
}

namespace {
double seg_dist2(const QPointF& p, const QPointF& a, const QPointF& b) {
  const QPointF ab = b - a;
  const double len2 = ab.x() * ab.x() + ab.y() * ab.y();
  if (len2 < 1e-6) return QPointF::dotProduct(p - a, p - a);
  const double t = std::clamp(QPointF::dotProduct(p - a, ab) / len2, 0.0, 1.0);
  const QPointF d = p - (a + ab * t);
  return QPointF::dotProduct(d, d);
}
QMatrix4x4 vp_matrix(const render::OrbitCamera& cam, int w, int h) {
  const auto proj = cam.projection_matrix(static_cast<float>(w) / h);
  const auto view = cam.view_matrix();
  QMatrix4x4 m_proj, m_view;
  for (int c = 0; c < 4; ++c)
    for (int r = 0; r < 4; ++r) { m_proj(r, c) = proj[c * 4 + r]; m_view(r, c) = view[c * 4 + r]; }
  return m_proj * m_view;
}
}  // namespace

bool ViewportWidget::hit_test_clip_gizmo(const QPoint& pos) const {
  if (mesh_bbox_.empty() || width() <= 0 || height() <= 0) return false;
  if (clip_axis_ != ClipAxis::X && clip_axis_ != ClipAxis::Y && clip_axis_ != ClipAxis::Z) {
    return false;
  }
  const QMatrix4x4 vp = vp_matrix(camera_, width(), height());
  const Vec3 pad = (mesh_bbox_.hi - mesh_bbox_.lo) * 0.08;
  const Vec3 lo = mesh_bbox_.lo - pad;
  const Vec3 hi = mesh_bbox_.hi + pad;
  std::array<Vec3, 4> q;
  if (clip_axis_ == ClipAxis::X) {
    const double x = mesh_bbox_.lo.x + clip_pos_ * (mesh_bbox_.hi.x - mesh_bbox_.lo.x);
    q = {{{x, lo.y, lo.z}, {x, hi.y, lo.z}, {x, hi.y, hi.z}, {x, lo.y, hi.z}}};
  } else if (clip_axis_ == ClipAxis::Y) {
    const double y = mesh_bbox_.lo.y + clip_pos_ * (mesh_bbox_.hi.y - mesh_bbox_.lo.y);
    q = {{{lo.x, y, lo.z}, {hi.x, y, lo.z}, {hi.x, y, hi.z}, {lo.x, y, hi.z}}};
  } else {
    const double z = mesh_bbox_.lo.z + clip_pos_ * (mesh_bbox_.hi.z - mesh_bbox_.lo.z);
    q = {{{lo.x, lo.y, z}, {hi.x, lo.y, z}, {hi.x, hi.y, z}, {lo.x, hi.y, z}}};
  }
  std::array<QPointF, 4> s;
  for (int i = 0; i < 4; ++i) {
    const QVector4D c = vp * QVector4D(static_cast<float>(q[i].x), static_cast<float>(q[i].y),
                                        static_cast<float>(q[i].z), 1.0f);
    if (c.w() <= 1e-6f) return false;
    s[i] = QPointF((c.x() / c.w() * 0.5f + 0.5f) * width(), (0.5f - c.y() / c.w() * 0.5f) * height());
  }
  const QPointF pf(pos);
  for (int i = 0; i < 4; ++i) {
    if (seg_dist2(pf, s[i], s[(i + 1) % 4]) <= 14.0 * 14.0) return true;
  }
  return false;
}

void ViewportWidget::drag_clip_plane(const QPoint& from, const QPoint& to) {
  if (mesh_bbox_.empty() || width() <= 0 || height() <= 0) return;
  const QMatrix4x4 vp = vp_matrix(camera_, width(), height());
  const Vec3 c = mesh_bbox_.center();
  Vec3 dir{1.0, 0.0, 0.0};
  double span = mesh_bbox_.diagonal();
  if (clip_axis_ == ClipAxis::X) { dir = {1, 0, 0}; span = std::max(1e-6, mesh_bbox_.hi.x - mesh_bbox_.lo.x); }
  else if (clip_axis_ == ClipAxis::Y) { dir = {0, 1, 0}; span = std::max(1e-6, mesh_bbox_.hi.y - mesh_bbox_.lo.y); }
  else if (clip_axis_ == ClipAxis::Z) { dir = {0, 0, 1}; span = std::max(1e-6, mesh_bbox_.hi.z - mesh_bbox_.lo.z); }
  else if (clip_axis_ == ClipAxis::View) {
    dir = normalized(camera_.target() - camera_.eye_position());
  }
  auto to_px = [&](const Vec3& p) {
    const QVector4D clip = vp * QVector4D(static_cast<float>(p.x), static_cast<float>(p.y),
                                           static_cast<float>(p.z), 1.0f);
    const float w = (std::abs(clip.w()) > 1e-6f) ? clip.w() : 1.0f;
    return QPointF((clip.x() / w * 0.5f + 0.5f) * width(), (0.5f - clip.y() / w * 0.5f) * height());
  };
  const QPointF d = to_px(c + dir * (0.5 * span)) - to_px(c - dir * (0.5 * span));
  const double d2 = d.x() * d.x() + d.y() * d.y();
  const QPointF delta(to - from);
  const float delta_norm = (d2 > 16.0)
      ? static_cast<float>((delta.x() * d.x() + delta.y() * d.y()) / d2)
      : static_cast<float>((from.y() - to.y()) / 200.0);
  set_clip_plane(clip_axis_, clip_drag_start_pos_ + delta_norm);
}

bool ViewportWidget::screen_ray(const QPoint& pos, Vec3& origin, Vec3& dir) const {
  if (width() <= 0 || height() <= 0) return false;
  bool inv_ok = false;
  const QMatrix4x4 inv_vp = vp_matrix(camera_, width(), height()).inverted(&inv_ok);
  if (!inv_ok) return false;

  const float nx = (2.0f * pos.x()) / width() - 1.0f;
  const float ny = 1.0f - (2.0f * pos.y()) / height();
  const QVector4D p_near = inv_vp * QVector4D(nx, ny, -1.0f, 1.0f);
  const QVector4D p_far = inv_vp * QVector4D(nx, ny, 1.0f, 1.0f);
  if (std::abs(p_near.w()) < 1e-6f || std::abs(p_far.w()) < 1e-6f) return false;

  origin = Vec3{p_near.x() / p_near.w(), p_near.y() / p_near.w(), p_near.z() / p_near.w()};
  const Vec3 far_pt{p_far.x() / p_far.w(), p_far.y() / p_far.w(), p_far.z() / p_far.w()};
  dir = normalized(far_pt - origin);
  return true;
}

PickResult ViewportWidget::pick_at(const QPoint& pos) const {
  if (cached_mesh_.triangles.empty()) return {};
  Vec3 orig;
  Vec3 dir;
  if (!screen_ray(pos, orig, dir)) return {};
  const bool clip_on = (clip_axis_ != ClipAxis::None && !mesh_bbox_.empty());
  return pick_mesh_ray(cached_mesh_, orig, dir, hidden_volumes_, clip_on,
                       active_clip_plane(), &mesh_bvh_);
}

bool ViewportWidget::pick_measure_point(const QPoint& pos, bool ortho_lock, Vec3& out_pt) const {
  if (measure_plane_ == MeasurePlane::Dist3D) {
    const auto hit = pick_at(pos);
    if (!hit.hit) return false;
    out_pt = hit.hit_point;
    return true;
  }
  Vec3 orig, dir;
  if (!screen_ray(pos, orig, dir)) return false;
  const Vec3 ctr = mesh_bbox_.empty() ? camera_.target() : mesh_bbox_.center();
  const int pm = static_cast<int>(measure_plane_);
  const double pc = (pm == 1) ? ((clip_axis_ == ClipAxis::Z) ? active_clip_world_coord() : ctr.z)
                  : (pm == 2) ? ((clip_axis_ == ClipAxis::X) ? active_clip_world_coord() : ctr.x)
                              : ((clip_axis_ == ClipAxis::Y) ? active_clip_world_coord() : ctr.y);
  const double o = (pm == 1) ? orig.z : (pm == 2 ? orig.x : orig.y);
  const double d = (pm == 1) ? dir.z : (pm == 2 ? dir.x : dir.y);
  if (std::abs(d) < 1e-6) return false;
  const double t = (pc - o) / d;
  if (t <= 0.0) return false;
  out_pt = orig + dir * t;
  const double tol = (height() > 0) ? (camera_.distance() * 0.9 / height()) * 12.0 : 0.5;
  snap_measure_plane_point(mesh_bbox_, pm, tol, measure_stage_ == 1, measure_p1_, ortho_lock, out_pt);
  return true;
}

void ViewportWidget::show_context_menu(const QPoint& global_pos) {
  QMenu menu(this);
  const bool has_sel = !selected_volumes_.empty();
  auto* act_mat = menu.addAction("Inspect / Assign Material..."); act_mat->setEnabled(has_sel);
  auto* act_iso = menu.addAction("Isolate Selected (I)"); act_iso->setEnabled(has_sel);
  auto* act_hide = menu.addAction("Hide Selected (H)"); act_hide->setEnabled(has_sel);
  auto* act_show = menu.addAction("Show All Volumes (Shift+H)"); act_show->setEnabled(!hidden_volumes_.empty());
  menu.addSeparator();
  auto* act_del = menu.addAction("Delete Selected (Del)"); act_del->setEnabled(has_sel);
  menu.addSeparator();
  auto* act_zoom = menu.addAction(has_sel ? "Zoom to Selection" : "Fit View (F)");

  QAction* chosen = menu.exec(global_pos);
  if (!chosen) return;
  if (chosen == act_mat) emit assign_material_requested(selected_volumes_);
  else if (chosen == act_iso) isolate_selected();
  else if (chosen == act_hide) hide_selected();
  else if (chosen == act_show) show_all_volumes();
  else if (chosen == act_del) emit delete_selected_requested();
  else if (chosen == act_zoom) zoom_to_selection();
}

void ViewportWidget::mousePressEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) {
    if (auto hit = hit_test_view_cube(event->pos(), size(), camera_.view_matrix())) {
      set_standard_view(hit->yaw_deg, hit->pitch_deg);
      return;
    }
    if (clip_axis_ != ClipAxis::None && !mesh_bbox_.empty() &&
        ((event->modifiers() & Qt::AltModifier) || hit_test_clip_gizmo(event->pos()))) {
      clip_dragging_ = true;
      clip_drag_start_pos_ = clip_pos_;
      press_mouse_ = event->pos();
      last_mouse_ = event->pos();
      setCursor(Qt::ClosedHandCursor);
      return;
    }
    if (event->modifiers() & Qt::ShiftModifier) {
      box_selecting_ = true;
      box_select_rect_ = QRect(event->pos(), event->pos());
    } else if (handle_region_mouse_press(event)) {
      press_mouse_ = event->pos(); last_mouse_ = event->pos();
      return;
    }
  }
  press_mouse_ = event->pos();
  last_mouse_ = event->pos();
  mouse_dragged_ = false;
}

void ViewportWidget::mouseMoveEvent(QMouseEvent* event) {
  const QPoint delta = event->pos() - last_mouse_;
  last_mouse_ = event->pos();
  if ((event->pos() - press_mouse_).manhattanLength() > 4) mouse_dragged_ = true;

  if (clip_dragging_) {
    drag_clip_plane(press_mouse_, event->pos());
    return;
  }
  if (box_selecting_) {
    box_select_rect_.setBottomRight(event->pos());
    update();
    return;
  }
  if (handle_region_mouse_move(event)) return;
  if (event->buttons() & Qt::LeftButton) {
    camera_.orbit(static_cast<float>(delta.x()), static_cast<float>(delta.y()));
    update();
  } else if (event->buttons() & Qt::RightButton) {
    if (is_region_pick_mode(pick_mode_) && (event->modifiers() & Qt::ShiftModifier) == 0)
      camera_.orbit(static_cast<float>(delta.x()), static_cast<float>(delta.y()));
    else camera_.pan(static_cast<float>(delta.x()), static_cast<float>(delta.y()));
    update();
  } else if (event->buttons() & Qt::MiddleButton) {
    camera_.pan(static_cast<float>(delta.x()), static_cast<float>(delta.y())); update();
  } else {
    hover_pos_ = event->pos();
    const bool over_vc = hit_test_view_cube(event->pos(), size(), camera_.view_matrix()).has_value();
    if (over_vc) { setCursor(Qt::PointingHandCursor); update(); return; }
    if (hit_test_clip_gizmo(event->pos())) setCursor(Qt::OpenHandCursor);
    else setCursor((pick_mode_ == PickMode::Measure || is_region_pick_mode(pick_mode_)) ? Qt::CrossCursor : Qt::ArrowCursor);
    if (pick_mode_ == PickMode::Measure) {
      Vec3 pt;
      measure_hover_valid_ = pick_measure_point(event->pos(), (event->modifiers() & Qt::ShiftModifier) != 0, pt);
      if (measure_hover_valid_) { measure_hover_pt_ = pt; emit cursor_world_moved(true, pt); }
      update();
    } else if (!cached_mesh_.triangles.empty() && hover_timer_.elapsed() >= 16) {
      // BVH hover picking throttled to 60 Hz with no triangle-count cap (GUI-4.2 / R2)
      hover_timer_.restart();
      const auto hit = pick_at(event->pos());
      emit cursor_world_moved(hit.hit, hit.hit_point);
      const std::uint32_t next_hover = hit.hit ? hit.volume_id : 0;
      if (next_hover != 0) {
        const QString vname = QString::fromStdString(vol_names_[next_hover]);
        const QString vmat = vol_materials_[next_hover].empty() ? "<unassigned>" : QString::fromStdString(vol_materials_[next_hover]);
        hover_tooltip_ = QString("#%1 %2 [%3]").arg(next_hover).arg(vname, vmat);
      } else hover_tooltip_.clear();
      if (next_hover != hovered_volume_) { hovered_volume_ = next_hover; recolor_mesh_vertices(); }
      update();
    }
  }
}

void ViewportWidget::mouseReleaseEvent(QMouseEvent* event) {
  if (clip_dragging_) {
    clip_dragging_ = false;
    setCursor(hit_test_clip_gizmo(event->pos()) ? Qt::OpenHandCursor
              : (pick_mode_ == PickMode::Measure ? Qt::CrossCursor : Qt::ArrowCursor));
    return;
  }
  if (box_selecting_) {
    box_selecting_ = false;
    const QRect rc = box_select_rect_.normalized();
    if (rc.width() > 4 && rc.height() > 4 && width() > 0 && height() > 0) {
      const QMatrix4x4 vp = vp_matrix(camera_, width(), height());
      std::set<std::uint32_t> sel =
          (event->modifiers() & Qt::ControlModifier) ? selected_volumes_ : std::set<std::uint32_t>{};
      for (std::size_t i = 0; i < cached_mesh_.triangles.size(); ++i) {
        const std::uint32_t vid =
            (i < cached_mesh_.tri_volume_ids.size()) ? cached_mesh_.tri_volume_ids[i] : 0;
        if (vid == 0 || hidden_volumes_.count(vid) != 0) continue;
        const Vec3& p = cached_mesh_.nodes[cached_mesh_.triangles[i][0]];
        const QVector4D clip = vp * QVector4D(static_cast<float>(p.x), static_cast<float>(p.y),
                                              static_cast<float>(p.z), 1.0f);
        if (clip.w() <= 1e-6f) continue;
        const int sx = static_cast<int>((clip.x() / clip.w() * 0.5f + 0.5f) * width());
        const int sy = static_cast<int>((0.5f - clip.y() / clip.w() * 0.5f) * height());
        if (rc.contains(sx, sy)) sel.insert(vid);
      }
      set_selected_volumes(sel);
      emit selection_changed(selected_volumes_);
    }
    update();
    return;
  }
  if (handle_region_mouse_release(event)) return;
  if (mouse_dragged_) return;
  if (event->button() == Qt::LeftButton) {
    if (pick_mode_ == PickMode::Measure) {
      Vec3 pt;
      if (pick_measure_point(event->pos(), (event->modifiers() & Qt::ShiftModifier) != 0, pt)) {
        if (measure_stage_ == 0 || measure_stage_ == 2) { measure_p1_ = pt; measure_stage_ = 1; }
        else { measure_p2_ = pt; measure_stage_ = 2; }
        update();
      }
      return;
    }
    if (pick_mode_ == PickMode::Edge) {
      const std::uint32_t eid = pick_edge_at(event->pos());
      set_selected_edge(eid);
      emit edge_selected(eid);
      return;
    }
    const auto hit = pick_at(event->pos());
    if (selected_edge_ != 0) { selected_edge_ = 0; sel_edge_dirty_ = true; }
    if (pick_mode_ == PickMode::Surface) {
      selected_surface_ = hit.hit ? hit.surface_id : 0;
      selected_volumes_.clear();
      recolor_mesh_vertices();
      update();
      emit surface_selected(selected_surface_);
      return;
    }
    const bool multi = (event->modifiers() & Qt::ControlModifier) != 0;
    selected_surface_ = 0;
    if (hit.hit) {
      if (multi) {
        if (selected_volumes_.count(hit.volume_id)) selected_volumes_.erase(hit.volume_id);
        else selected_volumes_.insert(hit.volume_id);
      } else {
        selected_volumes_ = {hit.volume_id};
      }
    } else if (!multi) {
      selected_volumes_.clear();
    }
    recolor_mesh_vertices();
    update();
    emit selection_changed(selected_volumes_);
  } else if (event->button() == Qt::RightButton) {
    const auto hit = pick_at(event->pos());
    if (hit.hit && selected_volumes_.count(hit.volume_id) == 0) {
      selected_volumes_ = {hit.volume_id};
      recolor_mesh_vertices();
      update();
      emit selection_changed(selected_volumes_);
    }
    show_context_menu(event->globalPosition().toPoint());
  }
}

void ViewportWidget::wheelEvent(QWheelEvent* event) {
  if (handle_region_wheel(event)) return;
  const float steps = static_cast<float>(event->angleDelta().y()) / 120.0f;
  if ((event->modifiers() & Qt::AltModifier) && clip_axis_ != ClipAxis::None) {
    set_clip_plane(clip_axis_, clip_pos_ + steps * 0.02f);
    return;
  }
  const QPoint mouse_pos = event->position().toPoint();
  const auto hit = pick_at(mouse_pos);
  if (hit.hit) { camera_.zoom_towards(steps, hit.hit_point); update(); return; }
  Vec3 orig, dir;
  if (screen_ray(mouse_pos, orig, dir)) {
    const Vec3 plane_pt = camera_.target(), plane_n = normalized(plane_pt - camera_.eye_position());
    const double denom = dot(dir, plane_n);
    if (std::abs(denom) > 1e-6) {
      const double t = dot(plane_pt - orig, plane_n) / denom;
      if (t > 0.0) { camera_.zoom_towards(steps, orig + dir * t); update(); return; }
    }
  }
  camera_.zoom(steps); update();
}

void ViewportWidget::keyPressEvent(QKeyEvent* event) {
  switch (event->key()) {
    case Qt::Key_F: fit_view(); return;
    case Qt::Key_V: set_pick_mode(PickMode::Volume); emit pick_mode_changed(0); return;
    case Qt::Key_S: set_pick_mode(PickMode::Surface); emit pick_mode_changed(1); return;
    case Qt::Key_C: set_pick_mode(PickMode::Edge); emit pick_mode_changed(7); return;
    case Qt::Key_M: set_pick_mode(PickMode::Measure); emit pick_mode_changed(2); return;
    case Qt::Key_B: set_pick_mode(PickMode::PaintRegion); emit pick_mode_changed(3); return;
    case Qt::Key_E: set_pick_mode(PickMode::EraseRegion); emit pick_mode_changed(6); return;
    case Qt::Key_L: set_pick_mode(PickMode::LassoRegion); emit pick_mode_changed(4); return;
    case Qt::Key_Z: set_pick_mode(PickMode::PlaceZone); emit pick_mode_changed(5); return;
    case Qt::Key_1: set_standard_view(-90, 0); return;
    case Qt::Key_3: set_standard_view(0, 0); return;
    case Qt::Key_7: set_standard_view(-90, 89); return;
    case Qt::Key_5: set_orthographic(!camera_.is_orthographic()); return;
    case Qt::Key_W: set_wireframe(render_mode_ != RenderMode::Wireframe); return;
    case Qt::Key_X: set_xray(render_mode_ != RenderMode::XRay); return;
    case Qt::Key_T: set_show_volume_edges(!show_volume_edges_); return;
    case Qt::Key_G: set_show_grid(!show_grid_); return;
    case Qt::Key_H: if (event->modifiers() & Qt::ShiftModifier) show_all_volumes(); else hide_selected(); return;
    case Qt::Key_I: isolate_selected(); return;
    case Qt::Key_Delete: emit delete_selected_requested(); return;
    case Qt::Key_Escape:
      if (is_region_pick_mode(pick_mode_) || pick_mode_ == PickMode::Measure) {
        set_pick_mode(PickMode::Volume); emit pick_mode_changed(0); return;
      }
      set_selected_volumes({}); emit selection_changed({}); return;
    default: break;
  }
  QOpenGLWidget::keyPressEvent(event);
}

}  // namespace meshx::gui
