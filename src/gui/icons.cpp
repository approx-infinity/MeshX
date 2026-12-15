// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/icons.hpp"

#include <QHash>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

#include <cstdint>

#include "meshx/gui/icons_internal.hpp"

namespace meshx::gui {
namespace {

using detail::IconPalette;
using detail::draw_iso_edges;
using detail::iso_left;
using detail::iso_right;
using detail::iso_top;
using detail::make_palette;
using detail::with_alpha;

std::uint64_t cache_key(IconId id, const QColor& c, int size) {
  return (static_cast<std::uint64_t>(id) << 48) |
         (static_cast<std::uint64_t>(size & 0xFFFF) << 32) |
         static_cast<std::uint64_t>(c.rgba());
}

void draw_tray_arrow(QPainter& p, const IconPalette& pal, const QColor& arrow_col, bool down) {
  QPainterPath tray;
  tray.moveTo(4.5, 14.5);
  tray.lineTo(4.5, 17.6);
  tray.quadTo(4.5, 19.6, 6.5, 19.6);
  tray.lineTo(17.5, 19.6);
  tray.quadTo(19.5, 19.6, 19.5, 17.6);
  tray.lineTo(19.5, 14.5);
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(pal.ink, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  p.drawPath(tray);

  p.setPen(QPen(arrow_col, 1.85, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  if (down) {
    p.drawLine(QPointF(12.0, 4.2), QPointF(12.0, 14.5));
    p.drawPolyline(QPolygonF({{8.4, 11.1}, {12.0, 14.7}, {15.6, 11.1}}));
  } else {
    p.drawLine(QPointF(12.0, 14.8), QPointF(12.0, 4.5));
    p.drawPolyline(QPolygonF({{8.4, 7.9}, {12.0, 4.3}, {15.6, 7.9}}));
  }
}

void paint_core_icon(QPainter& p, IconId id, const IconPalette& pal) {
  const int a_fill = pal.dark_bg ? 72 : 48;
  const int a_mid = pal.dark_bg ? 105 : 78;

  switch (id) {
    case IconId::AppLogo: {
      p.setPen(QPen(pal.ink, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.blue, pal.dark_bg ? 190 : 170));
      p.drawPolygon(iso_top(12.0, 12.0, 8.0, 4.5));
      p.setBrush(with_alpha(pal.sky, pal.dark_bg ? 160 : 140));
      p.drawPolygon(iso_left(12.0, 12.0, 8.0, 4.5));
      p.setBrush(with_alpha(pal.teal, pal.dark_bg ? 190 : 170));
      p.drawPolygon(iso_right(12.0, 12.0, 8.0, 4.5));
      p.setPen(QPen(with_alpha(pal.surface, 230), 1.15, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(12.0, 12.0), QPointF(20.0, 16.5));
      p.drawLine(QPointF(20.0, 7.5), QPointF(12.0, 21.0));
      p.drawLine(QPointF(4.0, 7.5), QPointF(12.0, 12.0));
      break;
    }
    case IconId::Import:
      draw_tray_arrow(p, pal, pal.blue, true);
      break;
    case IconId::Export:
      draw_tray_arrow(p, pal, pal.teal, false);
      break;
    case IconId::Open: {
      QPainterPath back;
      back.moveTo(3.8, 7.2);
      back.quadTo(3.8, 5.6, 5.4, 5.6);
      back.lineTo(9.4, 5.6);
      back.lineTo(11.3, 7.8);
      back.lineTo(18.6, 7.8);
      back.quadTo(20.2, 7.8, 20.2, 9.4);
      back.lineTo(20.2, 17.2);
      back.quadTo(20.2, 18.6, 18.8, 18.6);
      back.lineTo(5.2, 18.6);
      back.quadTo(3.8, 18.6, 3.8, 17.2);
      back.closeSubpath();
      p.setPen(QPen(pal.ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.amber, pal.dark_bg ? 48 : 34));
      p.drawPath(back);

      QPainterPath front;
      front.moveTo(3.8, 10.6);
      front.lineTo(20.2, 10.6);
      front.lineTo(19.2, 17.4);
      front.quadTo(19.0, 18.6, 17.8, 18.6);
      front.lineTo(5.0, 18.6);
      front.quadTo(3.8, 18.6, 3.8, 17.4);
      front.closeSubpath();
      p.setBrush(with_alpha(pal.amber, pal.dark_bg ? 92 : 68));
      p.drawPath(front);
      break;
    }
    case IconId::Save: {
      QPainterPath body;
      body.moveTo(5.5, 4.2);
      body.lineTo(16.2, 4.2);
      body.lineTo(19.8, 7.8);
      body.lineTo(19.8, 18.3);
      body.quadTo(19.8, 19.8, 18.3, 19.8);
      body.lineTo(5.7, 19.8);
      body.quadTo(4.2, 19.8, 4.2, 18.3);
      body.lineTo(4.2, 5.7);
      body.quadTo(4.2, 4.2, 5.5, 4.2);
      p.setPen(QPen(pal.ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.blue, pal.dark_bg ? 42 : 28));
      p.drawPath(body);
      p.setBrush(with_alpha(pal.blue, a_mid));
      p.setPen(QPen(pal.ink, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawRoundedRect(QRectF(7.6, 4.2, 6.8, 4.6), 0.8, 0.8);
      p.setBrush(with_alpha(pal.surface, pal.dark_bg ? 185 : 225));
      p.drawRoundedRect(QRectF(7.2, 13.0, 9.6, 6.8), 1.0, 1.0);
      p.setPen(QPen(pal.ink_soft, 1.15, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(9.0, 15.6), QPointF(15.0, 15.6));
      p.drawLine(QPointF(9.0, 17.8), QPointF(13.2, 17.8));
      break;
    }
    case IconId::Recipe: {
      p.setPen(QPen(pal.ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.amber, pal.dark_bg ? 45 : 32));
      p.drawRoundedRect(QRectF(5.2, 3.8, 13.6, 16.4), 2.0, 2.0);
      p.setPen(QPen(pal.amber, 1.6, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(8.2, 8.2), QPointF(15.8, 8.2));
      p.setPen(QPen(pal.ink_soft, 1.35, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(8.2, 12.0), QPointF(15.8, 12.0));
      p.drawLine(QPointF(8.2, 15.8), QPointF(13.2, 15.8));
      break;
    }
    case IconId::Script: {
      p.setPen(QPen(pal.ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.blue, pal.dark_bg ? 48 : 24));
      p.drawRoundedRect(QRectF(3.8, 4.8, 16.4, 14.4), 2.4, 2.4);
      p.setPen(QPen(pal.teal, 1.75, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolyline(QPolygonF({{7.6, 9.2}, {10.8, 12.0}, {7.6, 14.8}}));
      p.setPen(QPen(pal.blue, 1.7, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(12.2, 14.8), QPointF(16.4, 14.8));
      break;
    }
    case IconId::RunAll:
    case IconId::Play: {
      QPainterPath tri;
      tri.moveTo(7.4, 5.4);
      tri.lineTo(18.2, 11.4);
      tri.quadTo(19.0, 12.0, 18.2, 12.6);
      tri.lineTo(7.4, 18.6);
      tri.quadTo(6.5, 19.0, 6.5, 18.0);
      tri.lineTo(6.5, 6.0);
      tri.quadTo(6.5, 5.0, 7.4, 5.4);
      p.setBrush(with_alpha(pal.green, pal.dark_bg ? 82 : 56));
      p.setPen(QPen(pal.green, 1.75, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPath(tri);
      break;
    }
    case IconId::Heal: {
      // CAD surface seam stitch / repair
      p.setPen(QPen(pal.ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.green, a_fill));
      p.drawRoundedRect(QRectF(4.4, 4.4, 15.2, 15.2), 3.0, 3.0);
      p.setPen(QPen(pal.green, 1.65, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(12.0, 5.2), QPointF(12.0, 18.8));
      p.drawLine(QPointF(9.2, 9.2), QPointF(14.8, 9.2));
      p.drawLine(QPointF(9.2, 14.8), QPointF(14.8, 14.8));
      break;
    }
    case IconId::Imprint: {
      p.setPen(QPen(pal.blue, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.blue, a_fill));
      p.drawRoundedRect(QRectF(4.0, 5.0, 10.5, 10.5), 1.8, 1.8);
      p.setPen(QPen(pal.teal, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.teal, a_fill));
      p.drawRoundedRect(QRectF(9.5, 8.5, 10.5, 10.5), 1.8, 1.8);
      p.setPen(QPen(pal.ink, 1.45, Qt::SolidLine, Qt::RoundCap));
      p.drawRect(QRectF(9.5, 8.5, 5.0, 7.0));
      break;
    }
    case IconId::Materials: {
      p.setPen(QPen(pal.ink, 1.35));
      p.setBrush(with_alpha(pal.amber, a_mid));
      p.drawEllipse(QPointF(9.2, 9.8), 4.6, 4.6);
      p.setBrush(with_alpha(pal.blue, a_mid));
      p.drawEllipse(QPointF(14.8, 9.8), 4.6, 4.6);
      p.setBrush(with_alpha(pal.teal, a_mid));
      p.drawEllipse(QPointF(12.0, 14.8), 4.6, 4.6);
      break;
    }
    case IconId::Boundary: {
      p.setPen(QPen(pal.ink, 1.65, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(5.5, 4.5), QPointF(5.5, 19.5));
      p.setPen(QPen(pal.ink_soft, 1.2, Qt::SolidLine, Qt::RoundCap));
      for (qreal y : {6.5, 10.5, 14.5, 18.0}) {
        p.drawLine(QPointF(5.5, y), QPointF(3.5, y + 1.8));
      }
      p.setPen(QPen(pal.orange, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolyline(QPolygonF({{18.2, 6.2}, {9.4, 12.0}, {18.2, 17.8}}));
      p.drawPolyline(QPolygonF({{15.4, 14.4}, {18.4, 17.8}, {14.2, 18.6}}));
      break;
    }
    case IconId::Graveyard: {
      p.setPen(QPen(pal.amber, 1.5, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(Qt::NoBrush);
      p.drawRoundedRect(QRectF(3.8, 3.8, 16.4, 16.4), 1.8, 1.8);
      p.setPen(QPen(pal.ink, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.blue, a_fill));
      p.drawRoundedRect(QRectF(7.6, 7.6, 8.8, 8.8), 1.2, 1.2);
      break;
    }
    case IconId::Facet: {
      p.setPen(QPen(pal.ink, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.teal, a_fill));
      p.drawPolygon(QPolygonF({{12.0, 3.3}, {19.8, 7.7}, {19.8, 16.3},
                               {12.0, 20.7}, {4.2, 16.3}, {4.2, 7.7}}));
      p.setPen(QPen(pal.teal, 1.25, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(12.0, 3.3), QPointF(12.0, 20.7));
      p.drawLine(QPointF(4.2, 7.7), QPointF(19.8, 16.3));
      p.drawLine(QPointF(19.8, 7.7), QPointF(4.2, 16.3));
      break;
    }
    case IconId::Verify: {
      QPainterPath shield;
      shield.moveTo(12.0, 3.6);
      shield.lineTo(18.8, 6.2);
      shield.lineTo(18.8, 11.4);
      shield.quadTo(18.8, 16.8, 12.0, 20.4);
      shield.quadTo(5.2, 16.8, 5.2, 11.4);
      shield.lineTo(5.2, 6.2);
      shield.closeSubpath();
      p.setBrush(with_alpha(pal.green, pal.dark_bg ? 70 : 42));
      p.setPen(QPen(pal.green, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPath(shield);
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(pal.green, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolyline(QPolygonF({{8.6, 12.1}, {11.1, 14.7}, {15.7, 9.4}}));
      break;
    }
    case IconId::EyeOn: {
      QPainterPath eye;
      eye.moveTo(3.6, 12.0);
      eye.quadTo(12.0, 5.2, 20.4, 12.0);
      eye.quadTo(12.0, 18.8, 3.6, 12.0);
      p.setPen(QPen(pal.ink, 1.55, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.sky, pal.dark_bg ? 40 : 25));
      p.drawPath(eye);
      p.setBrush(pal.blue);
      p.setPen(Qt::NoPen);
      p.drawEllipse(QPointF(12.0, 12.0), 2.5, 2.5);
      break;
    }
    case IconId::EyeOff: {
      QPainterPath eye;
      eye.moveTo(3.6, 12.0);
      eye.quadTo(12.0, 5.2, 20.4, 12.0);
      eye.quadTo(12.0, 18.8, 3.6, 12.0);
      p.setPen(QPen(pal.ink_soft, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(Qt::NoBrush);
      p.drawPath(eye);
      p.setPen(QPen(pal.red, 1.75, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(5.0, 19.0), QPointF(19.0, 5.0));
      break;
    }
    case IconId::ThemeToggle: {
      // Minimalist tilted half-contrast disc
      p.save();
      p.translate(12.0, 12.0);
      p.rotate(-28.0);
      p.setPen(QPen(pal.ink, 1.55));
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(QPointF(0.0, 0.0), 7.4, 7.4);
      QPainterPath half;
      half.moveTo(0.0, -7.4);
      half.arcTo(QRectF(-7.4, -7.4, 14.8, 14.8), 90.0, 180.0);
      half.closeSubpath();
      p.setBrush(with_alpha(pal.ink, 220));
      p.setPen(Qt::NoPen);
      p.drawPath(half);
      p.restore();
      break;
    }
    case IconId::Cancel:
      p.setPen(QPen(pal.red, 1.9, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(6.5, 6.5), QPointF(17.5, 17.5));
      p.drawLine(QPointF(17.5, 6.5), QPointF(6.5, 17.5));
      break;
    case IconId::Trash:
      p.setPen(QPen(pal.red, 1.55, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawLine(QPointF(5.2, 7.2), QPointF(18.8, 7.2));
      p.drawLine(QPointF(9.6, 4.6), QPointF(14.4, 4.6));
      p.setBrush(with_alpha(pal.red, pal.dark_bg ? 40 : 24));
      p.drawRoundedRect(QRectF(7.0, 7.2, 10.0, 12.4), 1.6, 1.6);
      p.setPen(QPen(pal.red, 1.2, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(10.2, 10.4), QPointF(10.2, 16.4));
      p.drawLine(QPointF(13.8, 10.4), QPointF(13.8, 16.4));
      break;
    case IconId::Eraser: {
      p.setPen(QPen(pal.ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.red, a_fill));
      p.drawPolygon(QPolygonF({{5.2, 14.8}, {13.6, 5.8}, {19.2, 10.8}, {11.6, 19.2}, {7.0, 19.2}}));
      p.setPen(QPen(pal.ink_soft, 1.35, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(9.6, 10.1), QPointF(15.2, 15.1));
      p.drawLine(QPointF(11.6, 19.2), QPointF(19.6, 19.2));
      break;
    }
    case IconId::Undo: {
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(pal.ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      QPainterPath path;
      path.moveTo(6.2, 9.2);
      path.lineTo(13.8, 9.2);
      path.quadTo(18.8, 9.2, 18.8, 13.7);
      path.quadTo(18.8, 18.2, 13.8, 18.2);
      path.lineTo(9.4, 18.2);
      p.drawPath(path);
      p.drawPolyline(QPolygonF({{9.6, 5.8}, {5.8, 9.2}, {9.6, 12.6}}));
      break;
    }
    case IconId::Redo: {
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(pal.ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      QPainterPath path;
      path.moveTo(17.8, 9.2);
      path.lineTo(10.2, 9.2);
      path.quadTo(5.2, 9.2, 5.2, 13.7);
      path.quadTo(5.2, 18.2, 10.2, 18.2);
      path.lineTo(14.6, 18.2);
      p.drawPath(path);
      p.drawPolyline(QPolygonF({{14.4, 5.8}, {18.2, 9.2}, {14.4, 12.6}}));
      break;
    }
    case IconId::PoorMarkers: {
      // Subtle warning tetrahedron frame behind a 3-axis red indicator crosshair
      p.setPen(QPen(pal.ink_soft, 1.15, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.red, pal.dark_bg ? 42 : 26));
      p.drawPolygon(QPolygonF({{12.0, 3.6}, {20.0, 17.6}, {4.0, 17.6}}));
      p.setPen(QPen(pal.red, 1.85, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(12.0, 4.8), QPointF(12.0, 19.6));
      p.drawLine(QPointF(5.2, 16.0), QPointF(18.8, 8.6));
      p.drawLine(QPointF(5.2, 8.6), QPointF(18.8, 16.0));
      p.setBrush(pal.amber);
      p.setPen(Qt::NoPen);
      p.drawEllipse(QPointF(12.0, 12.3), 2.1, 2.1);
      break;
    }
    case IconId::VsCode: {
      // Iconic folded code ribbon silhouette
      p.setBrush(with_alpha(pal.blue, pal.dark_bg ? 110 : 85));
      p.setPen(QPen(pal.blue, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      QPainterPath ribbon;
      ribbon.moveTo(4.6, 8.2);
      ribbon.lineTo(16.6, 18.8);
      ribbon.lineTo(19.6, 17.3);
      ribbon.lineTo(19.6, 6.7);
      ribbon.lineTo(16.6, 5.2);
      ribbon.lineTo(4.6, 15.8);
      ribbon.closeSubpath();
      p.drawPath(ribbon);
      p.setPen(QPen(pal.sky, 1.55, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(16.6, 5.6), QPointF(16.6, 18.4));
      break;
    }
    default:
      detail::paint_cad_icon(p, id, pal);
      break;
  }
}

QPixmap render_icon_pixmap(IconId id, const QColor& color, int size, qreal dpr, bool disabled) {
  QPixmap pm(static_cast<int>(size * dpr), static_cast<int>(size * dpr));
  pm.setDevicePixelRatio(dpr);
  pm.fill(Qt::transparent);

  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  p.scale(size / 24.0, size / 24.0);

  const IconPalette pal = make_palette(color, disabled);
  paint_core_icon(p, id, pal);
  return pm;
}

}  // namespace

QIcon make_icon(IconId id, const QColor& color, int size) {
  static QHash<std::uint64_t, QIcon> cache;
  const std::uint64_t key = cache_key(id, color, size);
  if (auto it = cache.find(key); it != cache.end()) {
    return it.value();
  }

  QIcon out;
  out.addPixmap(render_icon_pixmap(id, color, size, 1.0, false), QIcon::Normal);
  out.addPixmap(render_icon_pixmap(id, color, size, 2.0, false), QIcon::Normal);
  out.addPixmap(render_icon_pixmap(id, color, size, 1.0, true), QIcon::Disabled);
  out.addPixmap(render_icon_pixmap(id, color, size, 2.0, true), QIcon::Disabled);
  cache.insert(key, out);
  return out;
}

}  // namespace meshx::gui
