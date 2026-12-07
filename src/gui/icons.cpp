// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/icons.hpp"

#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

#include <cstdint>

#include "meshx/gui/design_tokens.hpp"

namespace meshx::gui {
namespace {

std::uint64_t cache_key(IconId id, const QColor& c, int size) {
  return (static_cast<std::uint64_t>(id) << 48) |
         (static_cast<std::uint64_t>(size & 0xFFFF) << 32) |
         static_cast<std::uint64_t>(c.rgba());
}

void draw_cube_outline(QPainter& p) {
  QPolygonF top({{12, 3.5}, {20, 8}, {12, 12.5}, {4, 8}});
  QPolygonF left({{4, 8}, {12, 12.5}, {12, 20.5}, {4, 16}});
  QPolygonF right({{20, 8}, {12, 12.5}, {12, 20.5}, {20, 16}});
  p.drawPolygon(top);
  p.drawPolygon(left);
  p.drawPolygon(right);
}

}  // namespace

QIcon make_icon(IconId id, const QColor& color, int size) {
  static QHash<std::uint64_t, QIcon> cache;
  const std::uint64_t key = cache_key(id, color, size);
  if (auto it = cache.find(key); it != cache.end()) {
    return it.value();
  }

  constexpr qreal kDpr = 2.0;
  QPixmap pm(static_cast<int>(size * kDpr), static_cast<int>(size * kDpr));
  pm.setDevicePixelRatio(kDpr);
  pm.fill(Qt::transparent);

  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.scale(size / 24.0, size / 24.0);

  QPen pen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  p.setPen(pen);
  p.setBrush(Qt::NoBrush);

  const Tokens& tok = active_tokens();
  const QColor blue(37, 99, 235);
  const QColor sky(56, 189, 248);
  const QColor green(22, 163, 74);
  const QColor mint(74, 222, 128);
  const QColor amber(245, 158, 11);
  const QColor gold(253, 224, 71);
  const QColor orange(249, 115, 22);
  const QColor violet(124, 58, 237);
  const QColor teal(13, 148, 136);
  const QColor red(220, 38, 38);
  const QColor slate(203, 213, 225);
  const QColor white(255, 255, 255);
  QColor fill_subtle = sky;
  fill_subtle.setAlpha(75);

  switch (id) {
    case IconId::AppLogo: {
      QPolygonF top({{12, 3}, {20, 7.5}, {12, 12}, {4, 7.5}});
      QPolygonF left({{4, 7.5}, {12, 12}, {12, 21}, {4, 16.5}});
      QPolygonF right({{20, 7.5}, {12, 12}, {12, 21}, {20, 16.5}});
      p.setBrush(QColor(tok.accent_primary));
      p.setPen(QPen(QColor(tok.accent_hover), 1.3));
      p.drawPolygon(top);
      p.setBrush(QColor(tok.status_info));
      p.drawPolygon(left);
      p.setBrush(QColor(tok.status_pass));
      p.drawPolygon(right);
      p.setPen(QPen(white, 1.2));
      p.drawLine(QPointF(12, 12), QPointF(20, 16.5));
      p.drawLine(QPointF(20, 7.5), QPointF(12, 21));
      break;
    }
    case IconId::Import:
      p.setBrush(QColor(219, 234, 254));
      p.setPen(QPen(blue, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawRoundedRect(QRectF(3.5, 13.5, 17, 6.5), 2, 2);
      p.setPen(QPen(green, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawLine(QPointF(12, 3), QPointF(12, 14.5));
      p.drawPolyline(QPolygonF({{8.2, 10.8}, {12, 14.8}, {15.8, 10.8}}));
      break;
    case IconId::Export:
      p.setBrush(QColor(224, 242, 254));
      p.setPen(QPen(teal, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawRoundedRect(QRectF(3.5, 13.5, 17, 6.5), 2, 2);
      p.setPen(QPen(violet, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawLine(QPointF(12, 14.5), QPointF(12, 3.2));
      p.drawPolyline(QPolygonF({{8.2, 7.0}, {12, 3.0}, {15.8, 7.0}}));
      break;
    case IconId::Open:
      p.setBrush(amber);
      p.setPen(QPen(QColor(180, 83, 9), 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{3, 6}, {9, 6}, {11, 8.5}, {20, 8.5}, {20, 18.5}, {3, 18.5}}));
      p.setBrush(gold);
      p.drawPolygon(QPolygonF({{3, 10}, {21, 10}, {19.5, 19}, {3, 19}}));
      break;
    case IconId::Save:
      p.setBrush(blue);
      p.setPen(QPen(QColor(30, 64, 175), 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{4, 4}, {17, 4}, {20, 7}, {20, 20}, {4, 20}}));
      p.setBrush(slate);
      p.drawRect(QRectF(7.5, 4, 8, 5));
      p.setBrush(white);
      p.drawRect(QRectF(6.5, 12.5, 11, 7.5));
      break;
    case IconId::Recipe:
      p.setBrush(QColor(254, 249, 195));
      p.setPen(QPen(amber, 1.5));
      p.drawRoundedRect(QRectF(5, 3.5, 14, 17), 2, 2);
      p.setPen(QPen(color, 1.5));
      p.drawLine(QPointF(8, 8.5), QPointF(16, 8.5));
      p.drawLine(QPointF(8, 12), QPointF(16, 12));
      p.drawLine(QPointF(8, 15.5), QPointF(13, 15.5));
      break;
    case IconId::Script:
      p.setBrush(QColor(30, 41, 59));
      p.setPen(QPen(slate, 1.4));
      p.drawRoundedRect(QRectF(3.5, 4.5, 17, 15), 2, 2);
      p.setPen(QPen(mint, 1.8));
      p.drawPolyline(QPolygonF({{7, 9.5}, {10.5, 12}, {7, 14.5}}));
      p.setPen(QPen(sky, 1.8));
      p.drawLine(QPointF(12, 14.5), QPointF(16.5, 14.5));
      break;
    case IconId::RunAll:
    case IconId::Play:
      p.setBrush(green);
      p.setPen(QPen(QColor(21, 128, 61), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{6.5, 4.5}, {19.5, 12}, {6.5, 19.5}}));
      break;
    case IconId::Heal:
      p.setBrush(QColor(220, 252, 231));
      p.setPen(QPen(green, 1.6));
      p.drawRoundedRect(QRectF(4, 4, 16, 16), 4, 4);
      p.setPen(QPen(green, 2.2));
      p.drawLine(QPointF(12, 8), QPointF(12, 16));
      p.drawLine(QPointF(8, 12), QPointF(16, 12));
      break;
    case IconId::Imprint:
      p.setBrush(QColor(191, 219, 254));
      p.setPen(QPen(blue, 1.6));
      p.drawRoundedRect(QRectF(3.5, 5.5, 10, 10), 1.5, 1.5);
      p.setBrush(QColor(254, 215, 170));
      p.setPen(QPen(orange, 1.6));
      p.drawRoundedRect(QRectF(10.5, 8.5, 10, 10), 1.5, 1.5);
      break;
    case IconId::Materials:
      p.setBrush(QColor(254, 215, 170)); p.setPen(QPen(orange, 1.4));
      p.drawEllipse(QPointF(9, 10), 5, 5);
      p.setBrush(QColor(191, 219, 254)); p.setPen(QPen(blue, 1.4));
      p.drawEllipse(QPointF(15, 10), 5, 5);
      p.setBrush(QColor(187, 247, 208)); p.setPen(QPen(green, 1.4));
      p.drawEllipse(QPointF(12, 15), 5, 5);
      break;
    case IconId::Boundary:
      p.setPen(QPen(teal, 2.0));
      p.drawLine(QPointF(5, 4), QPointF(5, 20));
      p.setPen(QPen(orange, 1.8));
      p.drawPolyline(QPolygonF({{17, 6}, {9, 12}, {17, 18}}));
      p.drawPolyline(QPolygonF({{14, 15}, {17, 18}, {13.5, 18.5}}));
      break;
    case IconId::Graveyard:
      p.setPen(QPen(amber, 1.8));
      p.drawRect(QRectF(3, 3, 18, 18));
      p.setBrush(fill_subtle);
      p.setPen(QPen(blue, 1.6));
      p.drawRect(QRectF(7, 7, 10, 10));
      break;
    case IconId::Facet:
      p.setBrush(QColor(204, 251, 241));
      p.setPen(QPen(teal, 1.5));
      p.drawPolygon(QPolygonF({{12, 3}, {20, 7.5}, {20, 16.5}, {12, 21}, {4, 16.5}, {4, 7.5}}));
      p.drawLine(QPointF(12, 3), QPointF(12, 21));
      p.drawLine(QPointF(4, 7.5), QPointF(20, 16.5));
      p.drawLine(QPointF(20, 7.5), QPointF(4, 16.5));
      break;
    case IconId::Verify:
      p.setBrush(green);
      p.setPen(QPen(QColor(21, 128, 61), 1.4));
      p.drawEllipse(QPointF(12, 12), 8.5, 8.5);
      p.setPen(QPen(white, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolyline(QPolygonF({{8.0, 12.2}, {11.0, 15.2}, {16.4, 9.0}}));
      break;
    case IconId::PickVolume:
      p.setPen(QPen(QColor(30, 64, 175), 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(QColor(147, 197, 253));
      p.drawPolygon(QPolygonF({{12, 3.5}, {20, 8}, {12, 12.5}, {4, 8}}));
      p.setBrush(QColor(96, 165, 250));
      p.drawPolygon(QPolygonF({{4, 8}, {12, 12.5}, {12, 20.5}, {4, 16}}));
      p.setBrush(blue);
      p.drawPolygon(QPolygonF({{20, 8}, {12, 12.5}, {12, 20.5}, {20, 16}}));
      break;
    case IconId::PickSurface:
      p.setPen(QPen(color, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(QColor(226, 232, 240));
      p.drawPolygon(QPolygonF({{12, 3.5}, {20, 8}, {12, 12.5}, {4, 8}}));
      p.drawPolygon(QPolygonF({{4, 8}, {12, 12.5}, {12, 20.5}, {4, 16}}));
      p.setBrush(orange);
      p.setPen(QPen(QColor(194, 65, 12), 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{20, 8}, {12, 12.5}, {12, 20.5}, {20, 16}}));
      break;
    case IconId::Measure:
      p.setBrush(QColor(254, 240, 138));
      p.setPen(QPen(QColor(180, 83, 9), 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{3.5, 15.5}, {15.5, 3.5}, {20.5, 8.5}, {8.5, 20.5}}));
      p.setPen(QPen(QColor(146, 64, 14), 1.4));
      p.drawLine(QPointF(7.5, 11.5), QPointF(10.0, 14.0));
      p.drawLine(QPointF(10.5, 8.5), QPointF(13.0, 11.0));
      p.drawLine(QPointF(13.5, 5.5), QPointF(16.0, 8.0));
      break;
    case IconId::ShadedEdges:
      p.setBrush(QColor(147, 197, 253));
      p.setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      draw_cube_outline(p);
      break;
    case IconId::Shaded:
      p.setBrush(QColor(96, 165, 250));
      p.setPen(QPen(blue, 1.5));
      p.drawEllipse(QPointF(12, 12), 8, 8);
      break;
    case IconId::ColorBy:
      p.setPen(QPen(color, 1.2));
      p.setBrush(blue);
      p.drawChord(QRectF(4, 4, 16, 16), 90 * 16, 120 * 16);
      p.setBrush(orange);
      p.drawChord(QRectF(4, 4, 16, 16), 210 * 16, 120 * 16);
      p.setBrush(green);
      p.drawChord(QRectF(4, 4, 16, 16), 330 * 16, 120 * 16);
      p.setBrush(white);
      p.drawEllipse(QPointF(12, 12), 2.8, 2.8);
      break;
    case IconId::Wireframe:
      p.setPen(QPen(teal, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawRect(QRectF(4, 7.5, 11, 11));
      p.drawRect(QRectF(9, 4, 11, 11));
      p.setPen(QPen(sky, 1.5));
      p.drawLine(QPointF(4, 7.5), QPointF(9, 4));
      p.drawLine(QPointF(15, 7.5), QPointF(20, 4));
      p.drawLine(QPointF(15, 18.5), QPointF(20, 15));
      p.drawLine(QPointF(4, 18.5), QPointF(9, 15));
      break;
    case IconId::XRay:
      p.setBrush(QColor(237, 233, 254));
      p.setPen(QPen(violet, 1.7));
      p.drawEllipse(QPointF(12, 12), 8.5, 5.5);
      p.setBrush(sky);
      p.setPen(QPen(blue, 1.4));
      p.drawEllipse(QPointF(12, 12), 2.8, 2.8);
      break;
    case IconId::VolumeEdges:
      // 3D cube outline with internal tetrahedral edges highlighted in teal
      p.setPen(QPen(teal, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{12, 3.5}, {20, 8}, {12, 20.5}, {4, 8}}));
      p.drawLine(QPointF(4, 8), QPointF(20, 8));
      p.drawLine(QPointF(12, 3.5), QPointF(12, 20.5));
      p.setPen(QPen(sky, 1.2, Qt::DashLine, Qt::RoundCap));
      p.drawLine(QPointF(4, 16), QPointF(20, 8));
      p.drawLine(QPointF(4, 16), QPointF(12, 20.5));
      p.setPen(QPen(color, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      draw_cube_outline(p);
      break;
    case IconId::FitView:
      p.setPen(QPen(blue, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolyline(QPolygonF({{4, 9}, {4, 4}, {9, 4}}));
      p.drawPolyline(QPolygonF({{15, 4}, {20, 4}, {20, 9}}));
      p.drawPolyline(QPolygonF({{20, 15}, {20, 20}, {15, 20}}));
      p.drawPolyline(QPolygonF({{9, 20}, {4, 20}, {4, 15}}));
      p.setBrush(orange);
      p.setPen(QPen(QColor(194, 65, 12), 1.3));
      p.drawRect(QRectF(8.5, 8.5, 7, 7));
      break;
    case IconId::ViewIso:
      p.setBrush(fill_subtle);
      draw_cube_outline(p);
      break;
    case IconId::ViewFront:
      draw_cube_outline(p);
      p.setBrush(blue);
      p.drawPolygon(QPolygonF({{4, 8}, {12, 12.5}, {12, 20.5}, {4, 16}}));
      break;
    case IconId::ViewRight:
      draw_cube_outline(p);
      p.setBrush(teal);
      p.drawPolygon(QPolygonF({{20, 8}, {12, 12.5}, {12, 20.5}, {20, 16}}));
      break;
    case IconId::ViewTop:
      draw_cube_outline(p);
      p.setBrush(sky);
      p.drawPolygon(QPolygonF({{12, 3.5}, {20, 8}, {12, 12.5}, {4, 8}}));
      break;
    case IconId::Grid:
      p.setPen(QPen(teal, 1.6));
      p.drawRect(QRectF(4, 4, 16, 16));
      p.drawLine(QPointF(9.3, 4), QPointF(9.3, 20));
      p.drawLine(QPointF(14.6, 4), QPointF(14.6, 20));
      p.drawLine(QPointF(4, 9.3), QPointF(20, 9.3));
      p.drawLine(QPointF(4, 14.6), QPointF(20, 14.6));
      break;
    case IconId::Ortho:
      p.setBrush(fill_subtle);
      p.setPen(QPen(blue, 1.6));
      p.drawRect(QRectF(5, 5, 14, 14));
      p.drawLine(QPointF(5, 12), QPointF(19, 12));
      p.drawLine(QPointF(12, 5), QPointF(12, 19));
      break;
    case IconId::ClipPlane: {
      // Shaded lower volume + dashed clipped-away top + protruding teal/amber section slice
      p.setPen(QPen(QColor(148, 163, 184), 1.15, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{12, 3.2}, {19.5, 7.4}, {12, 11.6}, {4.5, 7.4}}));
      p.drawLine(QPointF(4.5, 7.4), QPointF(4.5, 11.6)); p.drawLine(QPointF(19.5, 7.4), QPointF(19.5, 11.6));
      p.setPen(QPen(QColor(30, 64, 175), 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(QColor(147, 197, 253)); p.drawPolygon(QPolygonF({{4.5, 11.6}, {12, 15.8}, {12, 20.6}, {4.5, 16.4}}));
      p.setBrush(QColor(96, 165, 250)); p.drawPolygon(QPolygonF({{19.5, 11.6}, {12, 15.8}, {12, 20.6}, {19.5, 16.4}}));
      p.setBrush(QColor(254, 243, 199)); p.setPen(QPen(orange, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{12, 7.4}, {19.5, 11.6}, {12, 15.8}, {4.5, 11.6}}));
      p.setPen(QPen(orange, 1.05, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(7.5, 10.2), QPointF(9.6, 14.1));
      p.drawLine(QPointF(10.5, 8.7), QPointF(13.5, 14.5));
      p.drawLine(QPointF(14.4, 9.1), QPointF(16.5, 13.0));
      p.setBrush(Qt::NoBrush); p.setPen(QPen(teal, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{12, 6.2}, {21.5, 11.6}, {12, 17.0}, {2.5, 11.6}}));
      break;
    }
    case IconId::EyeOn:
      p.setPen(QPen(teal, 1.7));
      p.drawEllipse(QPointF(12, 12), 8, 5);
      p.setBrush(blue);
      p.drawEllipse(QPointF(12, 12), 2.3, 2.3);
      break;
    case IconId::EyeOff:
      p.setPen(QPen(red, 1.7));
      p.drawEllipse(QPointF(12, 12), 8, 5);
      p.drawLine(QPointF(4, 20), QPointF(20, 4));
      break;
    case IconId::ThemeToggle:
      p.setBrush(QColor(99, 102, 241));
      p.setPen(QPen(QColor(67, 56, 202), 1.4));
      p.drawEllipse(QPointF(12, 12), 7.8, 7.8);
      p.setBrush(gold);
      p.setPen(QPen(amber, 1.2));
      p.drawChord(QRectF(4.2, 4.2, 15.6, 15.6), 90 * 16, 180 * 16);
      break;
    case IconId::Cancel:
      p.setPen(QPen(red, 2.1, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(6, 6), QPointF(18, 18));
      p.drawLine(QPointF(18, 6), QPointF(6, 18));
      break;
    case IconId::Trash:
      p.setPen(QPen(red, 1.7));
      p.drawLine(QPointF(5, 7), QPointF(19, 7));
      p.drawRoundedRect(QRectF(7, 7, 10, 13), 1.5, 1.5);
      p.drawLine(QPointF(9.5, 4.5), QPointF(14.5, 4.5));
      break;
    case IconId::Eraser:
      p.setBrush(QColor(254, 205, 211));
      p.setPen(QPen(red, 1.6));
      p.drawPolygon(QPolygonF({{5, 16}, {13, 6}, {19, 11}, {11, 20}, {5, 19}}));
      p.drawLine(QPointF(11, 20), QPointF(20, 20));
      break;
    case IconId::FemBlocks:
      // Isometric 3D volumetric block with 3 shaded faces and element subdivisions
      p.setPen(QPen(QColor(30, 64, 175), 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(QColor(147, 197, 253));
      p.drawPolygon(QPolygonF({{12, 3.0}, {20.5, 7.5}, {12, 12.0}, {3.5, 7.5}}));
      p.setBrush(QColor(96, 165, 250));
      p.drawPolygon(QPolygonF({{3.5, 7.5}, {12, 12.0}, {12, 21.0}, {3.5, 16.5}}));
      p.setBrush(blue);
      p.drawPolygon(QPolygonF({{20.5, 7.5}, {12, 12.0}, {12, 21.0}, {20.5, 16.5}}));
      p.setPen(QPen(QColor(219, 234, 254), 1.1));
      p.drawLine(QPointF(7.75, 5.25), QPointF(16.25, 9.75));
      p.drawLine(QPointF(16.25, 5.25), QPointF(7.75, 9.75));
      p.drawLine(QPointF(3.5, 12.0), QPointF(12, 16.5));
      p.drawLine(QPointF(12, 16.5), QPointF(20.5, 12.0));
      break;
    case IconId::FemBC:
      // Engineering fixed support wall (with hatch ticks) + applied load arrows
      p.setPen(QPen(QColor(71, 85, 105), 2.0, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(7.5, 3.5), QPointF(7.5, 20.5));
      p.setPen(QPen(QColor(100, 116, 139), 1.4, Qt::SolidLine, Qt::RoundCap));
      for (double y : {6.5, 10.5, 14.5, 18.5}) {
        p.drawLine(QPointF(7.5, y), QPointF(3.5, y + 2.5));
      }
      p.setPen(QPen(orange, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      for (double y : {8.0, 16.0}) {
        p.drawLine(QPointF(20.5, y), QPointF(9.5, y));
        p.drawPolyline(QPolygonF({{13.0, y - 2.8}, {9.5, y}, {13.0, y + 2.8}}));
      }
      break;
    case IconId::FemMaterials:
      // Stacked 3-layer isometric material strata (metal / ceramic / base)
      p.setPen(QPen(QColor(21, 128, 61), 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(QColor(134, 239, 172));
      p.drawPolygon(QPolygonF({{12, 11.5}, {20.5, 15.5}, {12, 19.5}, {3.5, 15.5}}));
      p.setPen(QPen(QColor(180, 83, 9), 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(QColor(253, 224, 71));
      p.drawPolygon(QPolygonF({{12, 8.0}, {20.5, 12.0}, {12, 16.0}, {3.5, 12.0}}));
      p.setPen(QPen(QColor(30, 64, 175), 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(QColor(147, 197, 253));
      p.drawPolygon(QPolygonF({{12, 4.5}, {20.5, 8.5}, {12, 12.5}, {3.5, 8.5}}));
      break;
    case IconId::FemSideSets:
      // 3D cube with the front-right SIDE face highlighted in bright orange
      p.setPen(QPen(QColor(100, 116, 139), 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(QColor(226, 232, 240));
      p.drawPolygon(QPolygonF({{12, 3.0}, {20.5, 7.5}, {12, 12.0}, {3.5, 7.5}}));
      p.drawPolygon(QPolygonF({{3.5, 7.5}, {12, 12.0}, {12, 21.0}, {3.5, 16.5}}));
      p.setBrush(orange);
      p.setPen(QPen(QColor(194, 65, 12), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{20.5, 7.5}, {12, 12.0}, {12, 21.0}, {20.5, 16.5}}));
      break;
    case IconId::FemNodeSets:
      // Mesh cell wireframe with 4 bold highlighted corner vertex NODES
      p.setPen(QPen(QColor(100, 116, 139), 1.4));
      p.drawRect(QRectF(5.5, 5.5, 13.0, 13.0));
      p.drawLine(QPointF(5.5, 18.5), QPointF(18.5, 5.5));
      p.setPen(QPen(QColor(15, 118, 110), 1.3));
      p.setBrush(orange);
      for (QPointF pt : {QPointF(5.5, 5.5), QPointF(18.5, 5.5), QPointF(5.5, 18.5), QPointF(18.5, 18.5)}) {
        p.drawEllipse(pt, 2.8, 2.8);
      }
      break;
    case IconId::FemSizing:
      // Graded mesh (fine cells on left -> coarse cell on right) showing mesh size transition
      p.setBrush(QColor(224, 242, 254));
      p.setPen(QPen(blue, 1.4));
      p.drawRect(QRectF(3.5, 4.0, 17.0, 16.0));
      p.drawLine(QPointF(12.0, 4.0), QPointF(12.0, 20.0));
      p.setPen(QPen(teal, 1.3));
      p.drawLine(QPointF(7.75, 4.0), QPointF(7.75, 20.0));
      p.drawLine(QPointF(3.5, 8.0), QPointF(12.0, 8.0));
      p.drawLine(QPointF(3.5, 12.0), QPointF(20.5, 12.0));
      p.drawLine(QPointF(3.5, 16.0), QPointF(12.0, 16.0));
      break;
    case IconId::FemSurface:
      // Single shaded 3D surface patch with diagonal triangulation edge
      p.setBrush(QColor(254, 215, 170));
      p.setPen(QPen(orange, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{4.0, 7.0}, {16.5, 4.0}, {20.0, 17.0}, {7.5, 20.0}}));
      p.drawLine(QPointF(4.0, 7.0), QPointF(20.0, 17.0));
      break;
    case IconId::MouseCursor:
      p.setBrush(white);
      p.setPen(QPen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{6, 3.5}, {6, 18.5}, {10.2, 14.5}, {13.6, 20.5}, {16.2, 19.2}, {12.8, 13.2}, {18, 12.8}}));
      break;
    case IconId::PaintBrush:
      p.setPen(QPen(teal, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(QColor(153, 246, 228));
      p.drawEllipse(QPointF(10.0, 14.0), 5.5, 5.5);
      p.drawLine(QPointF(14.0, 10.0), QPointF(20.0, 4.0));
      break;
    case IconId::Lasso:
      p.setPen(QPen(violet, 1.7, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{5.0, 9.0}, {13.0, 4.0}, {19.5, 11.0}, {15.0, 19.0}, {6.0, 17.0}}));
      p.setPen(QPen(violet, 1.6));
      p.setBrush(violet);
      p.drawEllipse(QPointF(6.0, 17.0), 2.0, 2.0);
      break;
    case IconId::ZoneBox:
      p.setPen(QPen(sky, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(fill_subtle);
      p.drawEllipse(QPointF(12.0, 12.0), 7.5, 7.5);
      p.drawLine(QPointF(12.0, 4.5), QPointF(12.0, 19.5));
      p.drawLine(QPointF(4.5, 12.0), QPointF(19.5, 12.0));
      break;
    case IconId::Undo: {
      p.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      QPainterPath path; path.moveTo(5.5, 9.0); path.lineTo(13.5, 9.0);
      path.quadTo(19.0, 9.0, 19.0, 13.8); path.quadTo(19.0, 18.5, 13.5, 18.5); path.lineTo(9.0, 18.5);
      p.drawPath(path);
      p.drawPolyline(QPolygonF({{9.2, 5.2}, {5.0, 9.0}, {9.2, 12.8}}));
      break;
    }
    case IconId::Redo: {
      p.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      QPainterPath path; path.moveTo(18.5, 9.0); path.lineTo(10.5, 9.0);
      path.quadTo(5.0, 9.0, 5.0, 13.8); path.quadTo(5.0, 18.5, 10.5, 18.5); path.lineTo(15.0, 18.5);
      p.drawPath(path);
      p.drawPolyline(QPolygonF({{14.8, 5.2}, {19.0, 9.0}, {14.8, 12.8}}));
      break;
    }
  }

  QIcon out(pm);
  cache.insert(key, out);
  return out;
}

}  // namespace meshx::gui
