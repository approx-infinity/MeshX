// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/viewport_overlay.hpp"
#include "meshx/gui/viewport_scene.hpp"
#include "meshx/gui/viewport_viewcube.hpp"

#include <QFont>
#include <QMatrix4x4>
#include <QPen>
#include <QPolygonF>
#include <QVector4D>

#include <algorithm>
#include <cmath>
#include <vector>

#include "meshx/gui/design_tokens.hpp"

namespace meshx::gui {
namespace {

QPointF project_dir(const std::array<float, 16>& m,
                    float vx,
                    float vy,
                    float vz,
                    const QPointF& center,
                    float radius) {
  const float sx = m[0] * vx + m[4] * vy + m[8] * vz;
  const float sy = m[1] * vx + m[5] * vy + m[9] * vz;
  return QPointF(center.x() + sx * radius, center.y() - sy * radius);
}

void draw_xyz_triad_and_scale(QPainter& p,
                              const QSize& size,
                              const std::array<float, 16>& m,
                              const OverlayStats& st,
                              const Tokens& tok) {
  const QPointF origin(48.0, size.height() - 48.0);
  const float r = 30.0f;

  struct Axis {
    float x, y, z;
    QColor col;
    const char* name;
    float depth;
  };
  std::array<Axis, 3> axes = {{
      {1, 0, 0, tok.axis_x, "X", m[2]},
      {0, 1, 0, tok.axis_y, "Y", m[6]},
      {0, 0, 1, tok.axis_z, "Z", m[10]},
  }};
  std::sort(axes.begin(), axes.end(),
            [](const Axis& a, const Axis& b) { return a.depth < b.depth; });

  QFont f = p.font();
  f.setPointSizeF(7.0);
  f.setBold(false);
  p.setFont(f);

  for (const auto& ax : axes) {
    const QPointF tip = project_dir(m, ax.x, ax.y, ax.z, origin, r);
    p.setPen(QPen(ax.col, 2.2, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(origin, tip);
    p.setBrush(ax.col);
    p.drawEllipse(tip, 2.5, 2.5);
    const QPointF lbl = project_dir(m, ax.x, ax.y, ax.z, origin, r + 9.0f);
    p.drawText(QRectF(lbl.x() - 7, lbl.y() - 7, 14, 14), Qt::AlignCenter, ax.name);
  }

  // Scale bar next to triad (GUI-4.9)
  if (st.world_units_per_px > 1e-6) {
    const double raw_len = st.world_units_per_px * 80.0;
    const double mag = std::pow(10.0, std::floor(std::log10(raw_len)));
    double nice = mag;
    if (raw_len / mag >= 5.0) nice = 5.0 * mag;
    else if (raw_len / mag >= 2.0) nice = 2.0 * mag;
    const int px_len = std::clamp(static_cast<int>(nice / st.world_units_per_px), 36, 140);
    const int bx = 100;
    const int by = size.height() - 18;
    p.setPen(QPen(QColor(tok.text_muted), 1.8));
    p.drawLine(bx, by, bx + px_len, by);
    p.drawLine(bx, by - 4, bx, by + 4);
    p.drawLine(bx + px_len, by - 4, bx + px_len, by + 4);
    f.setBold(false);
    p.setFont(f);
    p.drawText(QRect(bx, by - 18, px_len, 14), Qt::AlignCenter,
               QString("%1 cm").arg(nice, 0, 'g', 3));
  }
}

void draw_plane_axes_overlay(QPainter& p, const OverlayStats& st, const Tokens& tok) {
  if (!st.has_plane_axes || st.plane_mode < 1 || st.plane_mode > 3) return;
  const QColor c1 = (st.plane_mode == 2) ? tok.axis_y : tok.axis_x;
  const QColor c2 = (st.plane_mode == 1) ? tok.axis_y : tok.axis_z;
  const char* n1 = (st.plane_mode == 2) ? "Y" : "X";
  const char* n2 = (st.plane_mode == 1) ? "Y" : "Z";
  QFont f = p.font();
  f.setPointSizeF(8.0);
  p.setFont(f);
  p.setPen(QPen(c1, 1.8));
  p.drawLine(st.plane_ax1_neg, st.plane_ax1_pos);
  p.drawText(QRectF(st.plane_ax1_pos.x() - 18, st.plane_ax1_pos.y() - 18, 22, 16), Qt::AlignCenter, n1);
  p.setPen(QPen(c2, 1.8));
  p.drawLine(st.plane_ax2_neg, st.plane_ax2_pos);
  p.drawText(QRectF(st.plane_ax2_pos.x() + 4, st.plane_ax2_pos.y() - 8, 18, 16), Qt::AlignCenter, n2);
  p.setBrush(tok.overlay_pill_bg);
  p.setPen(QPen(QColor(tok.text_primary), 1.5));
  p.drawEllipse(st.plane_origin, 4.0, 4.0);
}

void draw_measure_overlay(QPainter& p, const OverlayStats& st, const Tokens& tok) {
  const QColor warn_col(tok.status_warn);
  if (st.has_measure_hover) {
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(warn_col, 1.5));
    p.drawEllipse(st.measure_hover_screen, 5.5, 5.5);
  }
  if (st.has_measure_p1 && !st.has_measure) {
    p.setBrush(warn_col);
    p.setPen(QPen(QColor(tok.text_on_accent), 1.5));
    p.drawEllipse(st.measure_screen_a, 4.5, 4.5);
    return;
  }
  if (!st.has_measure) return;
  p.setPen(QPen(warn_col, 2.4, Qt::DashLine, Qt::RoundCap));
  p.drawLine(st.measure_screen_a, st.measure_screen_b);
  p.setBrush(warn_col);
  p.setPen(QPen(QColor(tok.text_on_accent), 1.5));
  p.drawEllipse(st.measure_screen_a, 4.5, 4.5);
  p.drawEllipse(st.measure_screen_b, 4.5, 4.5);

  const QPointF mid = (st.measure_screen_a + st.measure_screen_b) * 0.5;
  QFont f = p.font();
  f.setPointSizeF(7.5);
  f.setBold(false);
  p.setFont(f);
  const QFontMetrics fm(f);
  const int w = fm.horizontalAdvance(st.measure_label) + 16;
  const QRectF badge(mid.x() - w * 0.5, mid.y() - 24, w, 22);
  p.setBrush(tok.toast_bg);
  p.setPen(QPen(warn_col, 1.2));
  p.drawRoundedRect(badge, 5, 5);
  p.setPen(tok.toast_text);
  p.drawText(badge, Qt::AlignCenter, st.measure_label);
}

void draw_stats_pill(QPainter& p,
                     const QSize& size,
                     const OverlayStats& st,
                     const Tokens& tok) {
  const QString proj = st.orthographic ? "Ortho" : "Persp";
  QString text = QString("%1 vols  |  %2 surfs  |  %3 tris  |  %4")
                     .arg(st.volumes).arg(st.surfaces).arg(st.triangles).arg(proj);
  if (st.open_edges > 0) {
    text += QString("  |  %1 open edges").arg(st.open_edges);
  }

  QFont f = p.font();
  f.setPointSizeF(7.5);
  f.setBold(false);
  p.setFont(f);
  const QFontMetrics fm(f);
  const int w = fm.horizontalAdvance(text) + 22;
  const int h = 24;
  const QRect rc(size.width() - w - 14, size.height() - h - 12, w, h);

  p.setBrush(tok.overlay_pill_bg);
  p.setPen(QPen(QColor(tok.border_subtle), 1.0));
  p.drawRoundedRect(rc, 6, 6);
  p.setPen(st.open_edges > 0 ? QColor(tok.status_error) : QColor(tok.text_muted));
  p.drawText(rc, Qt::AlignCenter, text);
}

}  // namespace

void paint_viewport_overlays(QPainter& p,
                             const QSize& size,
                             const std::array<float, 16>& view_mat,
                             const OverlayStats& stats) {
  const Tokens& tok = tokens_for(stats.dark_theme ? ThemeMode::Dark : ThemeMode::Light);
  p.setRenderHint(QPainter::Antialiasing, true);
  draw_plane_axes_overlay(p, stats, tok);
  draw_measure_overlay(p, stats, tok);
  draw_xyz_triad_and_scale(p, size, view_mat, stats, tok);
  draw_shaded_view_cube(p, size, view_mat, tok, stats.hover_pos, stats.dark_theme);
  draw_stats_pill(p, size, stats, tok);

  // Box select marquee (GUI-4.9)
  if (stats.has_box_select) {
    QColor fill(tok.accent_primary);
    fill.setAlpha(45);
    p.setBrush(fill);
    p.setPen(QPen(QColor(tok.accent_primary), 1.5, Qt::DashLine));
    p.drawRect(stats.box_select_rect.normalized());
  }

  // Hover tooltip badge (GUI-4.9)
  if (!stats.hover_tooltip.isEmpty()) {
    QFont f = p.font();
    f.setPointSizeF(7.5);
    f.setBold(false);
    p.setFont(f);
    const QFontMetrics fm(f);
    const int w = fm.horizontalAdvance(stats.hover_tooltip) + 14;
    const QRect rc(stats.hover_pos.x() + 14, stats.hover_pos.y() + 14, w, 20);
    p.setBrush(tok.overlay_pill_bg);
    p.setPen(QPen(QColor(tok.border_strong), 1.0));
    p.drawRoundedRect(rc, 4, 4);
    p.setPen(QColor(tok.text_primary));
    p.drawText(rc, Qt::AlignCenter, stats.hover_tooltip);
  }
}

namespace {
void append_line_vert(std::vector<float>& buf, const Vec3& p, const Rgb& c) {
  buf.push_back(static_cast<float>(p.x)); buf.push_back(static_cast<float>(p.y)); buf.push_back(static_cast<float>(p.z));
  buf.push_back(0.0f); buf.push_back(0.0f); buf.push_back(1.0f);
  buf.push_back(c.r); buf.push_back(c.g); buf.push_back(c.b);
}
}  // namespace

void populate_measure_overlay(OverlayStats& stats,
                              const std::array<float, 16>& proj_mat,
                              const std::array<float, 16>& view_mat,
                              const QSize& size,
                              const BBox& bbox,
                              bool show_plane_axes,
                              int plane_mode,
                              int measure_stage,
                              const Vec3& p1,
                              const Vec3& p2,
                              bool has_hover,
                              const Vec3& hover_pt) {
  QMatrix4x4 m_proj, m_view;
  for (int c = 0; c < 4; ++c)
    for (int r = 0; r < 4; ++r) { m_proj(r, c) = proj_mat[c * 4 + r]; m_view(r, c) = view_mat[c * 4 + r]; }
  const QMatrix4x4 vp = m_proj * m_view;
  auto to_screen = [&](const Vec3& p) {
    const QVector4D clip = vp * QVector4D(static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z), 1.0f);
    const float w = (std::abs(clip.w()) > 1e-6f) ? clip.w() : 1.0f;
    return QPointF((clip.x() / w * 0.5f + 0.5f) * size.width(), (0.5f - clip.y() / w * 0.5f) * size.height());
  };
  if (show_plane_axes && plane_mode >= 1 && plane_mode <= 3) {
    const Vec3 ctr = bbox.empty() ? Vec3{0, 0, 0} : bbox.center();
    const double span = bbox.empty() ? 10.0 : std::max(1.0, bbox.diagonal() * 0.65);
    const Vec3 a1 = (plane_mode == 2) ? Vec3{0, span, 0} : Vec3{span, 0, 0};
    const Vec3 a2 = (plane_mode == 1) ? Vec3{0, span, 0} : Vec3{0, 0, span};
    stats.has_plane_axes = true;
    stats.plane_mode = plane_mode;
    stats.plane_origin = to_screen(ctr);
    stats.plane_ax1_neg = to_screen(ctr - a1);
    stats.plane_ax1_pos = to_screen(ctr + a1);
    stats.plane_ax2_neg = to_screen(ctr - a2);
    stats.plane_ax2_pos = to_screen(ctr + a2);
  }
  if (has_hover) {
    stats.has_measure_hover = true;
    stats.measure_hover_screen = to_screen(hover_pt);
  }
  const bool live_seg = (measure_stage == 1 && has_hover);
  if (measure_stage == 1 && !live_seg) {
    stats.has_measure_p1 = true;
    stats.measure_screen_a = to_screen(p1);
  } else if (measure_stage == 2 || live_seg) {
    const Vec3 end_pt = live_seg ? hover_pt : p2;
    const Vec3 d = end_pt - p1;
    Vec3 vis_b = end_pt;
    QString lbl;
    if (plane_mode == 1) {
      vis_b.z = p1.z;
      lbl = QString("XY: %1 cm  (dX:%2 dY:%3)").arg(std::hypot(d.x, d.y), 0, 'g', 5).arg(std::abs(d.x), 0, 'g', 4).arg(std::abs(d.y), 0, 'g', 4);
    } else if (plane_mode == 2) {
      vis_b.x = p1.x;
      lbl = QString("YZ: %1 cm  (dY:%2 dZ:%3)").arg(std::hypot(d.y, d.z), 0, 'g', 5).arg(std::abs(d.y), 0, 'g', 4).arg(std::abs(d.z), 0, 'g', 4);
    } else if (plane_mode == 3) {
      vis_b.y = p1.y;
      lbl = QString("XZ: %1 cm  (dX:%2 dZ:%3)").arg(std::hypot(d.x, d.z), 0, 'g', 5).arg(std::abs(d.x), 0, 'g', 4).arg(std::abs(d.z), 0, 'g', 4);
    } else {
      lbl = QString("3D: %1 cm  (dX:%2 dY:%3 dZ:%4)").arg(length(d), 0, 'g', 5).arg(std::abs(d.x), 0, 'g', 4).arg(std::abs(d.y), 0, 'g', 4).arg(std::abs(d.z), 0, 'g', 4);
    }
    stats.has_measure = true;
    stats.measure_screen_a = to_screen(p1);
    stats.measure_screen_b = to_screen(vis_b);
    stats.measure_label = lbl;
  }
}

std::vector<float> build_ground_grid(const BBox& bbox, bool dark_theme, int plane_mode) {
  std::vector<float> out;
  const Vec3 ctr = bbox.empty() ? Vec3{0, 0, 0} : bbox.center();
  const double diag = bbox.empty() ? 20.0 : std::max(1.0, bbox.diagonal());
  const double half = std::pow(10.0, std::floor(std::log10(diag))) * 2.0;
  constexpr int kMajorSteps = 10;
  constexpr int kSubDiv = 5;
  constexpr int kTotalSteps = kMajorSteps * kSubDiv;
  const double step = (2.0 * half) / kTotalSteps;
  const Tokens& tok = tokens_for(dark_theme ? ThemeMode::Dark : ThemeMode::Light);
  auto mix_col = [](const Rgb& a, const Rgb& b, float t) {
    return Rgb{a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
  };
  auto to_rgb = [](const QColor& q) {
    return Rgb{static_cast<float>(q.redF()), static_cast<float>(q.greenF()), static_cast<float>(q.blueF())};
  };
  const Rgb minor_col = mix_col(tok.grid_minor, tok.viewport_bottom, dark_theme ? 0.32f : 0.38f);
  const Rgb major_col = mix_col(tok.grid_minor, tok.grid_major, 0.55f);
  const Rgb ax_h = mix_col(tok.grid_major, to_rgb(plane_mode == 2 ? tok.axis_y : tok.axis_x), 0.50f);
  const Rgb ax_v = mix_col(tok.grid_major, to_rgb((plane_mode == 2 || plane_mode == 3) ? tok.axis_z : tok.axis_y), 0.50f);

  auto emit_pair = [&](double off, const Rgb& ch, const Rgb& cv) {
    if (plane_mode == 2) {
      append_line_vert(out, {ctr.x, ctr.y - half, ctr.z + off}, ch); append_line_vert(out, {ctr.x, ctr.y + half, ctr.z + off}, ch);
      append_line_vert(out, {ctr.x, ctr.y + off, ctr.z - half}, cv); append_line_vert(out, {ctr.x, ctr.y + off, ctr.z + half}, cv);
    } else if (plane_mode == 3) {
      append_line_vert(out, {ctr.x - half, ctr.y, ctr.z + off}, ch); append_line_vert(out, {ctr.x + half, ctr.y, ctr.z + off}, ch);
      append_line_vert(out, {ctr.x + off, ctr.y, ctr.z - half}, cv); append_line_vert(out, {ctr.x + off, ctr.y, ctr.z + half}, cv);
    } else {
      const double z = (plane_mode == 1 || bbox.empty()) ? ctr.z : (bbox.lo.z - diag * 0.005);
      append_line_vert(out, {ctr.x - half, ctr.y + off, z}, ch); append_line_vert(out, {ctr.x + half, ctr.y + off, z}, ch);
      append_line_vert(out, {ctr.x + off, ctr.y - half, z}, cv); append_line_vert(out, {ctr.x + off, ctr.y + half, z}, cv);
    }
  };

  for (int i = -kTotalSteps / 2; i <= kTotalSteps / 2; ++i) {
    if (i % kSubDiv != 0) emit_pair(i * step, minor_col, minor_col);
  }
  for (int i = -kTotalSteps / 2; i <= kTotalSteps / 2; ++i) {
    if (i != 0 && i % kSubDiv == 0) emit_pair(i * step, major_col, major_col);
  }
  emit_pair(0.0, ax_h, ax_v);
  return out;
}

std::vector<float> build_graveyard_wireframe(const BBox& bbox, double margin_fraction, double thickness) {
  std::vector<float> out;
  if (bbox.empty()) return out;
  const Vec3 ext = bbox.hi - bbox.lo;
  const double diag = std::max(1e-3, bbox.diagonal());
  const Vec3 pad{std::max(ext.x * margin_fraction, diag * 0.05),
                 std::max(ext.y * margin_fraction, diag * 0.05),
                 std::max(ext.z * margin_fraction, diag * 0.05)};
  const Vec3 in_lo = bbox.lo - pad, in_hi = bbox.hi + pad;
  const Vec3 thick{thickness, thickness, thickness};
  auto append_box = [&](const Vec3& lo, const Vec3& hi, const Rgb& c) {
    const std::array<Vec3, 8> p = {{{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z},
                                    {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {lo.x, hi.y, hi.z}, {hi.x, hi.y, hi.z}}};
    static constexpr int kEdges[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3},
                                          {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const auto& e : kEdges) { append_line_vert(out, p[e[0]], c); append_line_vert(out, p[e[1]], c); }
  };
  append_box(in_lo, in_hi, Rgb{0.85f, 0.47f, 0.02f});
  append_box(in_lo - thick, in_hi + thick, Rgb{0.96f, 0.62f, 0.04f});
  return out;
}

std::vector<float> build_clip_gizmo_quad(const BBox& bbox, int axis, float normalized_pos) {
  std::vector<float> out;
  if (bbox.empty() || axis <= 0 || axis > 3) return out;
  const Vec3 pad = (bbox.hi - bbox.lo) * 0.08, lo = bbox.lo - pad, hi = bbox.hi + pad;
  const Rgb c{0.15f, 0.58f, 0.92f};
  std::array<Vec3, 4> q;
  if (axis == 1) {
    const double x = bbox.lo.x + normalized_pos * (bbox.hi.x - bbox.lo.x);
    q = {{{x, lo.y, lo.z}, {x, hi.y, lo.z}, {x, hi.y, hi.z}, {x, lo.y, hi.z}}};
  } else if (axis == 2) {
    const double y = bbox.lo.y + normalized_pos * (bbox.hi.y - bbox.lo.y);
    q = {{{lo.x, y, lo.z}, {hi.x, y, lo.z}, {hi.x, y, hi.z}, {lo.x, y, hi.z}}};
  } else {
    const double z = bbox.lo.z + normalized_pos * (bbox.hi.z - bbox.lo.z);
    q = {{{lo.x, lo.y, z}, {hi.x, lo.y, z}, {hi.x, hi.y, z}, {lo.x, hi.y, z}}};
  }
  const int kPairs[4][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}};
  for (const auto& e : kPairs) { append_line_vert(out, q[e[0]], c); append_line_vert(out, q[e[1]], c); }
  return out;
}

}  // namespace meshx::gui
