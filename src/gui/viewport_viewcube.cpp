// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/viewport_viewcube.hpp"
#include "meshx/gui/viewport_overlay.hpp"
#include "meshx/gui/design_tokens.hpp"

#include <QFont>
#include <QLinearGradient>
#include <QPen>
#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <vector>

namespace meshx::gui {
namespace {

struct CubeFaceDef {
  const char* label;
  int idx[4];
  float nx, ny, nz;
  float yaw_deg;
  float pitch_deg;
};

const std::array<CubeFaceDef, 6>& cube_faces() {
  static constexpr std::array<CubeFaceDef, 6> kFaces = {{
      {"FRONT", {0, 1, 5, 4},  0, -1,  0, -90.0f,   0.0f},
      {"BACK",  {3, 2, 6, 7},  0,  1,  0,  90.0f,   0.0f},
      {"RIGHT", {1, 3, 7, 5},  1,  0,  0,   0.0f,   0.0f},
      {"LEFT",  {2, 0, 4, 6}, -1,  0,  0, 180.0f,   0.0f},
      {"TOP",   {4, 5, 7, 6},  0,  0,  1, -90.0f,  89.0f},
      {"BOT",   {0, 2, 3, 1},  0,  0, -1, -90.0f, -89.0f},
  }};
  return kFaces;
}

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

float view_z(const std::array<float, 16>& m, float vx, float vy, float vz) {
  return m[2] * vx + m[6] * vy + m[10] * vz;
}

QPointF view_cube_center(const QSize& size) {
  return QPointF(size.width() - 56.0, 62.0);
}

QRect home_btn_rect(const QSize& size) {
  return QRect(size.width() - 114, 12, 22, 22);
}

struct ProjectedFace {
  QPolygonF poly;
  QPointF center;
  float depth;
  const CubeFaceDef* def;
};

std::vector<ProjectedFace> build_visible_cube_faces(const QSize& size,
                                                    const std::array<float, 16>& m) {
  const QPointF ctr = view_cube_center(size);
  const float r = 20.5f;
  std::array<QPointF, 8> pts;
  for (int i = 0; i < 8; ++i) {
    const float x = (i & 1) ? 1.0f : -1.0f;
    const float y = (i & 2) ? 1.0f : -1.0f;
    const float z = (i & 4) ? 1.0f : -1.0f;
    pts[i] = project_dir(m, x, y, z, ctr, r);
  }

  std::vector<ProjectedFace> vis;
  for (const auto& f : cube_faces()) {
    const float nz = view_z(m, f.nx, f.ny, f.nz);
    if (nz <= 0.05f) continue;
    QPolygonF poly;
    QPointF avg(0, 0);
    for (int k = 0; k < 4; ++k) {
      poly << pts[f.idx[k]];
      avg += pts[f.idx[k]];
    }
    vis.push_back(ProjectedFace{poly, avg / 4.0, nz, &f});
  }
  std::sort(vis.begin(), vis.end(),
            [](const ProjectedFace& a, const ProjectedFace& b) { return a.depth < b.depth; });
  return vis;
}

}  // namespace

void draw_shaded_view_cube(QPainter& p,
                           const QSize& size,
                           const std::array<float, 16>& m,
                           const Tokens& tok,
                           const QPoint& hover_pos,
                           bool dark) {
  const QPointF ctr = view_cube_center(size);
  const auto faces = build_visible_cube_faces(size, m);

  // Frosted circular glass backdrop & subtle azimuth compass ring
  p.setBrush(dark ? QColor(15, 23, 42, 115) : QColor(255, 255, 255, 52));
  p.setPen(QPen(dark ? QColor(148, 163, 184, 58) : QColor(15, 23, 42, 42), 1.0));
  p.drawEllipse(ctr, 46.0, 46.0);
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(dark ? QColor(148, 163, 184, 42) : QColor(15, 23, 42, 34), 1.0));
  p.drawEllipse(ctr, 35.5, 35.5);

  // Subtle horizontal orientation ticks (+X, +Y, -X, -Y) in ring channel
  auto draw_dir_tick = [&](float vx, float vy, const QColor& c, const char* lbl) {
    const float sx = m[0] * vx + m[4] * vy;
    const float sy = -(m[1] * vx + m[5] * vy);
    const float len = std::hypot(sx, sy);
    if (len < 1e-3f) return;
    const QPointF dir(sx / len, sy / len);
    p.setPen(QPen(c, 1.4, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(ctr + dir * 34.0, ctr + dir * 37.0);
    if (lbl) {
      QFont tf = p.font();
      tf.setPointSizeF(5.3);
      tf.setWeight(QFont::DemiBold);
      p.setFont(tf);
      p.setPen(c);
      const QPointF lp = ctr + dir * 41.2;
      p.drawText(QRectF(lp.x() - 6, lp.y() - 6, 12, 12), Qt::AlignCenter, lbl);
    }
  };
  draw_dir_tick(1, 0, tok.axis_x, "X");
  draw_dir_tick(0, 1, tok.axis_y, "Y");
  draw_dir_tick(-1, 0, QColor(tok.text_muted), nullptr);
  draw_dir_tick(0, -1, QColor(tok.text_muted), nullptr);

  // Determine hovered face or corner snap zone
  int hover_face = -1;
  bool hover_corner = false;
  QPointF hover_snap_pt;
  for (int i = static_cast<int>(faces.size()) - 1; i >= 0; --i) {
    if (faces[i].poly.containsPoint(QPointF(hover_pos), Qt::OddEvenFill)) {
      hover_face = i;
      if (std::hypot(hover_pos.x() - faces[i].center.x(), hover_pos.y() - faces[i].center.y()) > 13.5) {
        hover_corner = true;
        double best_d = 1e9;
        for (const QPointF& v : faces[i].poly) {
          const double d = std::hypot(hover_pos.x() - v.x(), hover_pos.y() - v.y());
          if (d < best_d) { best_d = d; hover_snap_pt = v; }
        }
      }
      break;
    }
  }

  QFont f = p.font();
  f.setPointSizeF(5.2);
  f.setWeight(QFont::DemiBold);
  f.setLetterSpacing(QFont::AbsoluteSpacing, 0.25);
  p.setFont(f);

  const QColor accent(tok.accent_primary);
  for (int i = 0; i < static_cast<int>(faces.size()); ++i) {
    const auto& pf = faces[i];
    const float t = std::clamp(pf.depth, 0.0f, 1.0f);
    QLinearGradient grad(pf.poly[0], pf.poly[2]);
    if (dark) {
      const int base = static_cast<int>(30 + 28 * t);
      grad.setColorAt(0.0, QColor(base + 14, base + 20, base + 34, 240));
      grad.setColorAt(1.0, QColor(base - 4, base, base + 12, 240));
    } else {
      const int hi = static_cast<int>(224 + 28 * t);
      const int lo = static_cast<int>(192 + 28 * t);
      grad.setColorAt(0.0, QColor(hi, hi + 2, std::min(255, hi + 5), 245));
      grad.setColorAt(1.0, QColor(lo, lo + 5, std::min(255, lo + 12), 245));
    }
    p.setBrush(grad);
    p.setPen(QPen(dark ? QColor(90, 106, 134, 220) : QColor(148, 163, 184, 220),
                  1.15, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolygon(pf.poly);

    const bool is_face_hover = (i == hover_face && !hover_corner);
    if (is_face_hover) {
      QColor wash = accent;
      wash.setAlpha(dark ? 85 : 42);
      p.setBrush(wash);
      p.setPen(QPen(accent, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(pf.poly);
    }

    if (pf.depth >= 0.28f) {
      QColor txt = is_face_hover ? (dark ? QColor(191, 219, 254) : accent)
                                 : (dark ? QColor(226, 232, 240) : QColor(51, 65, 85));
      txt.setAlphaF(std::clamp((pf.depth - 0.25f) / 0.35f, 0.0f, 1.0f));
      p.setPen(txt);
      p.drawText(QRectF(pf.center.x() - 20, pf.center.y() - 7, 40, 14),
                 Qt::AlignCenter, pf.def->label);
    }
  }

  if (hover_corner) {
    p.setBrush(accent);
    p.setPen(QPen(QColor(255, 255, 255, 210), 1.2));
    p.drawEllipse(hover_snap_pt, 3.6, 3.6);
  }

  // Sleek circular glass Home button
  const QRect hr = home_btn_rect(size);
  const bool home_hov = hr.contains(hover_pos);
  p.setBrush(home_hov ? (dark ? QColor(37, 99, 235, 200) : QColor(219, 234, 254, 240))
                      : tok.overlay_pill_bg);
  p.setPen(QPen(home_hov ? accent : QColor(tok.border_strong), home_hov ? 1.3 : 1.0));
  p.drawEllipse(hr);
  const double cx = hr.center().x() + 0.5, cy = hr.center().y() + 0.5;
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(home_hov ? (dark ? QColor(255, 255, 255) : accent) : QColor(tok.text_primary),
                1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  p.drawPolyline(QPolygonF({{cx - 4.5, cy - 0.5}, {cx, cy - 4.8}, {cx + 4.5, cy - 0.5}}));
  p.drawPolyline(QPolygonF({{cx - 3.2, cy + 0.5}, {cx - 3.2, cy + 4.2},
                            {cx + 3.2, cy + 4.2}, {cx + 3.2, cy + 0.5}}));
}

std::optional<ViewCubeHit> hit_test_view_cube(const QPoint& pos,
                                              const QSize& size,
                                              const std::array<float, 16>& view_mat) {
  if (home_btn_rect(size).contains(pos)) {
    return ViewCubeHit{-45.0f, 30.0f, "Iso"};
  }
  const QPointF ctr = view_cube_center(size);
  const auto faces = build_visible_cube_faces(size, view_mat);
  for (auto it = faces.rbegin(); it != faces.rend(); ++it) {
    if (it->poly.containsPoint(QPointF(pos), Qt::OddEvenFill)) {
      const QPointF d = QPointF(pos) - it->center;
      if (std::hypot(d.x(), d.y()) > 13.5) {
        const float yaw = it->def->yaw_deg + (pos.x() >= ctr.x() ? 45.0f : -45.0f);
        const float pitch = (pos.y() < ctr.y()) ? 30.0f : -30.0f;
        return ViewCubeHit{yaw, pitch, "Corner"};
      }
      return ViewCubeHit{it->def->yaw_deg, it->def->pitch_deg, it->def->label};
    }
  }
  return std::nullopt;
}

}  // namespace meshx::gui
