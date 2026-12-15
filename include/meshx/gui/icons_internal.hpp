// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QColor>
#include <QPainter>
#include <QPolygonF>

#include "meshx/gui/icons.hpp"

namespace meshx::gui::detail {

struct IconPalette {
  QColor ink;
  QColor ink_soft;
  QColor surface;
  QColor blue;
  QColor sky;
  QColor teal;
  QColor green;
  QColor amber;
  QColor orange;
  QColor violet;
  QColor red;
  bool dark_bg = false;
  bool disabled = false;
};

inline QColor with_alpha(QColor c, int alpha) {
  c.setAlpha(alpha);
  return c;
}

inline IconPalette make_palette(const QColor& ink, bool disabled) {
  const bool dark_bg = ink.lightnessF() > 0.55;
  IconPalette p;
  p.dark_bg = dark_bg;
  p.disabled = disabled;

  if (disabled) {
    QColor muted = ink;
    muted.setAlpha(95);
    QColor faint = ink;
    faint.setAlpha(55);
    p.ink = muted;
    p.ink_soft = faint;
    p.surface = dark_bg ? QColor(36, 41, 55, 160) : QColor(245, 246, 248, 200);
    p.blue = muted;
    p.sky = faint;
    p.teal = muted;
    p.green = muted;
    p.amber = muted;
    p.orange = muted;
    p.violet = muted;
    p.red = muted;
    return p;
  }

  p.ink = ink;
  p.ink_soft = with_alpha(ink, dark_bg ? 130 : 120);
  p.surface = dark_bg ? QColor(28, 32, 43) : QColor(255, 255, 255);

  if (dark_bg) {
    p.blue = QColor(96, 165, 250);
    p.sky = QColor(125, 211, 252);
    p.teal = QColor(45, 212, 191);
    p.green = QColor(52, 211, 153);
    p.amber = QColor(251, 191, 36);
    p.orange = QColor(251, 146, 60);
    p.violet = QColor(167, 139, 250);
    p.red = QColor(248, 113, 113);
  } else {
    // Refined engineering slate-accent palette (balanced contrast, zero neon glare)
    p.blue = QColor(37, 99, 235);
    p.sky = QColor(14, 165, 233);
    p.teal = QColor(13, 148, 136);
    p.green = QColor(5, 150, 105);
    p.amber = QColor(217, 119, 6);
    p.orange = QColor(234, 88, 12);
    p.violet = QColor(124, 58, 237);
    p.red = QColor(220, 38, 38);
  }
  return p;
}

inline QPolygonF iso_top(qreal cx, qreal cy, qreal rx, qreal ry) {
  return QPolygonF({{cx, cy - ry * 2.0}, {cx + rx, cy - ry}, {cx, cy}, {cx - rx, cy - ry}});
}

inline QPolygonF iso_left(qreal cx, qreal cy, qreal rx, qreal ry) {
  return QPolygonF({{cx - rx, cy - ry}, {cx, cy}, {cx, cy + ry * 2.0}, {cx - rx, cy + ry}});
}

inline QPolygonF iso_right(qreal cx, qreal cy, qreal rx, qreal ry) {
  return QPolygonF({{cx + rx, cy - ry}, {cx, cy}, {cx, cy + ry * 2.0}, {cx + rx, cy + ry}});
}

inline void draw_iso_edges(QPainter& p, const QColor& stroke, qreal width,
                           qreal cx = 12.0, qreal cy = 12.0, qreal rx = 7.8, qreal ry = 4.4) {
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(stroke, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  p.drawPolygon(QPolygonF({{cx, cy - ry * 2.0}, {cx + rx, cy - ry}, {cx + rx, cy + ry},
                           {cx, cy + ry * 2.0}, {cx - rx, cy + ry}, {cx - rx, cy - ry}}));
  p.drawLine(QPointF(cx - rx, cy - ry), QPointF(cx, cy));
  p.drawLine(QPointF(cx + rx, cy - ry), QPointF(cx, cy));
  p.drawLine(QPointF(cx, cy), QPointF(cx, cy + ry * 2.0));
}

bool paint_cad_icon(QPainter& p, IconId id, const IconPalette& pal);

}  // namespace meshx::gui::detail
