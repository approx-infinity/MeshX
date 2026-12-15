// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/icons_internal.hpp"

#include <QPainterPath>
#include <QRadialGradient>

namespace meshx::gui::detail {

bool paint_cad_icon(QPainter& p, IconId id, const IconPalette& pal) {
  const int a_lo = pal.dark_bg ? 48 : 34;
  const int a_mid = pal.dark_bg ? 92 : 66;
  const int a_hi = pal.dark_bg ? 138 : 108;

  switch (id) {
    case IconId::FitView: {
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(pal.ink, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolyline(QPolygonF({{4.2, 8.6}, {4.2, 4.2}, {8.6, 4.2}}));
      p.drawPolyline(QPolygonF({{15.4, 4.2}, {19.8, 4.2}, {19.8, 8.6}}));
      p.drawPolyline(QPolygonF({{19.8, 15.4}, {19.8, 19.8}, {15.4, 19.8}}));
      p.drawPolyline(QPolygonF({{8.6, 19.8}, {4.2, 19.8}, {4.2, 15.4}}));
      p.setPen(QPen(pal.ink, 1.15, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.blue, a_lo));
      p.drawPolygon(iso_top(12.0, 12.0, 3.8, 2.15));
      p.setBrush(with_alpha(pal.blue, a_mid));
      p.drawPolygon(iso_left(12.0, 12.0, 3.8, 2.15));
      p.setBrush(with_alpha(pal.blue, a_hi));
      p.drawPolygon(iso_right(12.0, 12.0, 3.8, 2.15));
      return true;
    }
    case IconId::ShadedEdges: {
      p.setPen(Qt::NoPen);
      p.setBrush(with_alpha(pal.sky, a_lo));
      p.drawPolygon(iso_top(12.0, 12.0, 7.6, 4.3));
      p.setBrush(with_alpha(pal.blue, a_mid));
      p.drawPolygon(iso_left(12.0, 12.0, 7.6, 4.3));
      p.setBrush(with_alpha(pal.blue, a_hi));
      p.drawPolygon(iso_right(12.0, 12.0, 7.6, 4.3));
      draw_iso_edges(p, pal.ink, 1.45, 12.0, 12.0, 7.6, 4.3);
      return true;
    }
    case IconId::Shaded: {
      QRadialGradient rg(9.4, 8.8, 11.2);
      if (pal.disabled) {
        rg.setColorAt(0.0, with_alpha(pal.ink, 55));
        rg.setColorAt(1.0, with_alpha(pal.ink, 105));
      } else if (pal.dark_bg) {
        rg.setColorAt(0.0, QColor(224, 242, 254));
        rg.setColorAt(0.45, pal.blue);
        rg.setColorAt(1.0, QColor(30, 58, 138));
      } else {
        rg.setColorAt(0.0, QColor(219, 234, 254));
        rg.setColorAt(0.5, QColor(96, 165, 250));
        rg.setColorAt(1.0, QColor(30, 64, 175));
      }
      p.setBrush(rg);
      p.setPen(QPen(with_alpha(pal.blue, 145), 1.0));
      p.drawEllipse(QPointF(12.0, 12.0), 7.8, 7.8);
      return true;
    }
    case IconId::Wireframe: {
      // Axonometric 3D box (offset back/front quads so all 12 edges remain distinct)
      const QPointF f[4] = {{4.2, 8.4}, {14.6, 8.4}, {14.6, 18.8}, {4.2, 18.8}};
      const QPointF b[4] = {{9.4, 4.6}, {19.8, 4.6}, {19.8, 15.0}, {9.4, 15.0}};
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(pal.ink_soft, 1.1, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawLine(b[0], b[3]);
      p.drawLine(b[3], b[2]);
      p.drawLine(f[3], b[3]);

      p.setPen(QPen(pal.ink, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({f[0], f[1], f[2], f[3]}));
      p.drawLine(b[0], b[1]);
      p.drawLine(b[1], b[2]);
      p.drawLine(f[0], b[0]);
      p.drawLine(f[1], b[1]);
      p.drawLine(f[2], b[2]);
      return true;
    }
    case IconId::XRay: {
      p.setBrush(with_alpha(pal.violet, pal.dark_bg ? 36 : 24));
      p.setPen(Qt::NoPen);
      p.drawPolygon(QPolygonF({{12.0, 3.4}, {19.6, 7.7}, {19.6, 16.3},
                               {12.0, 20.6}, {4.4, 16.3}, {4.4, 7.7}}));
      // Inner core visible through translucent shell
      p.setPen(QPen(pal.violet, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.violet, a_mid));
      p.drawPolygon(iso_top(12.0, 12.0, 3.6, 2.0));
      p.setBrush(with_alpha(pal.violet, a_hi));
      p.drawPolygon(iso_left(12.0, 12.0, 3.6, 2.0));
      p.drawPolygon(iso_right(12.0, 12.0, 3.6, 2.0));
      // Dashed ghost shell
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(pal.ink_soft, 1.3, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{12.0, 3.4}, {19.6, 7.7}, {19.6, 16.3},
                               {12.0, 20.6}, {4.4, 16.3}, {4.4, 7.7}}));
      return true;
    }
    case IconId::VolumeEdges: {
      p.setPen(Qt::NoPen);
      p.setBrush(with_alpha(pal.teal, pal.dark_bg ? 36 : 22));
      p.drawPolygon(QPolygonF({{12.0, 3.4}, {19.6, 7.7}, {19.6, 16.3},
                               {12.0, 20.6}, {4.4, 16.3}, {4.4, 7.7}}));
      p.setPen(QPen(pal.teal, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawLine(QPointF(12.0, 3.4), QPointF(19.6, 16.3));
      p.drawLine(QPointF(12.0, 3.4), QPointF(4.4, 16.3));
      p.drawLine(QPointF(4.4, 7.7), QPointF(12.0, 20.6));
      p.drawLine(QPointF(19.6, 7.7), QPointF(12.0, 20.6));
      draw_iso_edges(p, pal.ink, 1.4, 12.0, 12.0, 7.6, 4.3);
      return true;
    }
    case IconId::ColorBy: {
      // Three stepped overlapping palette swatches
      p.setPen(QPen(pal.ink, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.teal, pal.dark_bg ? 175 : 150));
      p.drawRoundedRect(QRectF(4.2, 4.2, 8.6, 8.6), 2.0, 2.0);
      p.setBrush(with_alpha(pal.amber, pal.dark_bg ? 190 : 170));
      p.drawRoundedRect(QRectF(7.7, 7.7, 8.6, 8.6), 2.0, 2.0);
      p.setBrush(with_alpha(pal.blue, pal.dark_bg ? 200 : 185));
      p.drawRoundedRect(QRectF(11.2, 11.2, 8.6, 8.6), 2.0, 2.0);
      return true;
    }
    case IconId::ClipPlane: {
      const QPolygonF top_ghost({{12.0, 3.4}, {19.2, 7.4}, {12.0, 11.4}, {4.8, 7.4}});
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(pal.ink_soft, 1.15, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(top_ghost);
      p.drawLine(QPointF(4.8, 7.4), QPointF(4.8, 11.4));
      p.drawLine(QPointF(19.2, 7.4), QPointF(19.2, 11.4));

      // Solid clipped lower body
      p.setPen(QPen(pal.ink, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.blue, a_mid));
      p.drawPolygon(QPolygonF({{4.8, 11.4}, {12.0, 15.4}, {12.0, 20.2}, {4.8, 16.2}}));
      p.setBrush(with_alpha(pal.blue, a_hi));
      p.drawPolygon(QPolygonF({{19.2, 11.4}, {12.0, 15.4}, {12.0, 20.2}, {19.2, 16.2}}));

      // Section cut plane slicing across middle
      const QPolygonF slice({{12.0, 6.8}, {20.6, 11.4}, {12.0, 16.0}, {3.4, 11.4}});
      p.setBrush(with_alpha(pal.amber, pal.dark_bg ? 120 : 95));
      p.setPen(QPen(pal.amber, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(slice);
      return true;
    }
    case IconId::Grid: {
      // Perspective ground floor grid
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(pal.ink_soft, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawLine(QPointF(6.2, 6.2), QPointF(17.8, 6.2));
      p.drawLine(QPointF(4.8, 10.6), QPointF(19.2, 10.6));
      p.drawLine(QPointF(3.4, 16.0), QPointF(20.6, 16.0));
      p.drawLine(QPointF(6.8, 5.2), QPointF(3.6, 18.6));
      p.drawLine(QPointF(17.2, 5.2), QPointF(20.4, 18.6));
      p.setPen(QPen(pal.teal, 1.45, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(12.0, 5.0), QPointF(12.0, 18.8));
      p.drawLine(QPointF(4.0, 13.0), QPointF(20.0, 13.0));
      return true;
    }
    case IconId::Ortho: {
      // Parallel orthographic projection rays flanking a clean cube
      p.setPen(QPen(pal.blue, 1.35, Qt::DashLine, Qt::RoundCap));
      p.drawLine(QPointF(3.6, 5.6), QPointF(3.6, 18.4));
      p.drawLine(QPointF(20.4, 5.6), QPointF(20.4, 18.4));
      p.setPen(QPen(pal.blue, 1.25, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(3.6, 12.0), QPointF(6.2, 12.0));
      p.drawLine(QPointF(17.8, 12.0), QPointF(20.4, 12.0));
      p.setBrush(with_alpha(pal.sky, a_lo));
      p.setPen(Qt::NoPen);
      p.drawPolygon(iso_top(12.0, 12.0, 5.4, 3.1));
      draw_iso_edges(p, pal.ink, 1.4, 12.0, 12.0, 5.4, 3.1);
      return true;
    }
    case IconId::ViewIso:
      p.setPen(Qt::NoPen);
      p.setBrush(with_alpha(pal.sky, a_lo));
      p.drawPolygon(iso_top(12.0, 12.0, 7.4, 4.2));
      draw_iso_edges(p, pal.ink, 1.45, 12.0, 12.0, 7.4, 4.2);
      return true;
    case IconId::ViewFront:
      p.setPen(Qt::NoPen);
      p.setBrush(with_alpha(pal.blue, a_hi));
      p.drawPolygon(iso_left(12.0, 12.0, 7.4, 4.2));
      draw_iso_edges(p, pal.ink, 1.45, 12.0, 12.0, 7.4, 4.2);
      return true;
    case IconId::ViewRight:
      p.setPen(Qt::NoPen);
      p.setBrush(with_alpha(pal.teal, a_hi));
      p.drawPolygon(iso_right(12.0, 12.0, 7.4, 4.2));
      draw_iso_edges(p, pal.ink, 1.45, 12.0, 12.0, 7.4, 4.2);
      return true;
    case IconId::ViewTop:
      p.setPen(Qt::NoPen);
      p.setBrush(with_alpha(pal.sky, a_hi));
      p.drawPolygon(iso_top(12.0, 12.0, 7.4, 4.2));
      draw_iso_edges(p, pal.ink, 1.45, 12.0, 12.0, 7.4, 4.2);
      return true;
    case IconId::MouseCursor: {
      const QPolygonF ptr({{6.5, 4.0}, {6.5, 17.6}, {9.9, 14.3}, {12.8, 19.8},
                           {15.0, 18.7}, {12.1, 13.2}, {16.8, 12.8}});
      p.setBrush(pal.surface);
      p.setPen(QPen(pal.ink, 1.55, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(ptr);
      return true;
    }
    case IconId::PickVolume: {
      p.setPen(Qt::NoPen);
      p.setBrush(with_alpha(pal.blue, a_lo + 16));
      p.drawPolygon(iso_top(12.0, 12.0, 7.6, 4.3));
      p.setBrush(with_alpha(pal.blue, a_mid + 20));
      p.drawPolygon(iso_left(12.0, 12.0, 7.6, 4.3));
      p.setBrush(with_alpha(pal.blue, a_hi + 24));
      p.drawPolygon(iso_right(12.0, 12.0, 7.6, 4.3));
      draw_iso_edges(p, pal.blue, 1.5, 12.0, 12.0, 7.6, 4.3);
      return true;
    }
    case IconId::PickSurface: {
      draw_iso_edges(p, pal.ink_soft, 1.3, 12.0, 12.0, 7.6, 4.3);
      p.setBrush(with_alpha(pal.blue, pal.dark_bg ? 165 : 145));
      p.setPen(QPen(pal.blue, 1.55, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(iso_right(12.0, 12.0, 7.6, 4.3));
      return true;
    }
    case IconId::PickEdge: {
      const double cx = 12.0, cy = 12.0, dx = 7.6, dy = 4.3;
      draw_iso_edges(p, pal.ink_soft, 1.25, cx, cy, dx, dy);
      p.setPen(QPen(pal.blue, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawLine(QPointF(cx, cy), QPointF(cx + dx, cy - dy));
      return true;
    }
    case IconId::Measure: {
      // Sleek 45-deg precision caliper / straightedge
      p.save();
      p.translate(12.0, 12.0);
      p.rotate(-45.0);
      p.setPen(QPen(pal.ink, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.amber, a_mid));
      p.drawRoundedRect(QRectF(-9.0, -2.9, 18.0, 5.8), 1.3, 1.3);
      p.setPen(QPen(pal.amber, 1.35, Qt::SolidLine, Qt::RoundCap));
      for (qreal x : {-5.2, -1.7, 1.8, 5.3}) {
        p.drawLine(QPointF(x, -2.8), QPointF(x, (x < 0.0 && x > -2.5) ? 0.4 : -0.3));
      }
      p.restore();
      return true;
    }
    case IconId::PaintBrush: {
      p.setPen(QPen(pal.ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.teal, a_mid));
      QPainterPath tip;
      tip.moveTo(9.4, 14.6);
      tip.quadTo(5.6, 14.0, 4.4, 19.2);
      tip.quadTo(9.8, 19.0, 11.4, 16.0);
      tip.closeSubpath();
      p.drawPath(tip);
      p.setPen(QPen(pal.ink, 1.75, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(10.6, 13.4), QPointF(19.0, 5.0));
      p.setPen(QPen(pal.teal, 1.6, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(9.6, 14.4), QPointF(11.6, 12.4));
      return true;
    }
    case IconId::Lasso: {
      QPainterPath loop;
      loop.moveTo(6.2, 16.2);
      loop.cubicTo(3.5, 11.0, 7.4, 4.8, 13.4, 5.2);
      loop.cubicTo(19.4, 5.6, 20.6, 12.6, 16.2, 16.0);
      loop.cubicTo(12.6, 18.6, 8.2, 17.6, 6.2, 16.2);
      p.setBrush(with_alpha(pal.violet, pal.dark_bg ? 40 : 25));
      p.setPen(QPen(pal.violet, 1.55, Qt::DashLine, Qt::RoundCap));
      p.drawPath(loop);
      p.setBrush(pal.violet);
      p.setPen(Qt::NoPen);
      p.drawEllipse(QPointF(6.2, 16.2), 2.1, 2.1);
      return true;
    }
    case IconId::ZoneBox: {
      // Dashed isometric refinement bounding box + corner anchor nodes
      p.setBrush(with_alpha(pal.sky, a_lo));
      p.setPen(QPen(pal.blue, 1.35, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{12.0, 3.6}, {19.4, 7.8}, {19.4, 16.2},
                               {12.0, 20.4}, {4.6, 16.2}, {4.6, 7.8}}));
      p.drawLine(QPointF(4.6, 7.8), QPointF(12.0, 12.0));
      p.drawLine(QPointF(19.4, 7.8), QPointF(12.0, 12.0));
      p.drawLine(QPointF(12.0, 12.0), QPointF(12.0, 20.4));
      p.setBrush(pal.blue);
      p.setPen(Qt::NoPen);
      for (QPointF pt : {QPointF(12.0, 3.6), QPointF(19.4, 7.8), QPointF(12.0, 12.0),
                         QPointF(4.6, 16.2), QPointF(12.0, 20.4)}) {
        p.drawEllipse(pt, 1.5, 1.5);
      }
      return true;
    }
    case IconId::FemMesh: {
      // Subdivided 3D isometric FEM mesh cube (2x2 mesh lines across visible faces)
      const qreal cx = 12.0, cy = 12.0, rx = 7.6, ry = 4.3;
      p.setPen(Qt::NoPen);
      p.setBrush(with_alpha(pal.sky, a_lo));
      p.drawPolygon(iso_top(cx, cy, rx, ry));
      p.setBrush(with_alpha(pal.blue, a_mid));
      p.drawPolygon(iso_left(cx, cy, rx, ry));
      p.setBrush(with_alpha(pal.teal, a_mid));
      p.drawPolygon(iso_right(cx, cy, rx, ry));
      p.setPen(QPen(pal.ink_soft, 1.1, Qt::SolidLine, Qt::RoundCap));
      // Top midlines
      p.drawLine(QPointF(cx - rx * 0.5, cy - ry * 1.5), QPointF(cx + rx * 0.5, cy - ry * 0.5));
      p.drawLine(QPointF(cx + rx * 0.5, cy - ry * 1.5), QPointF(cx - rx * 0.5, cy - ry * 0.5));
      // Left midlines
      p.drawLine(QPointF(cx - rx * 0.5, cy - ry * 0.5), QPointF(cx - rx * 0.5, cy + ry * 1.5));
      p.drawLine(QPointF(cx - rx, cy), QPointF(cx, cy + ry));
      // Right midlines
      p.drawLine(QPointF(cx + rx * 0.5, cy - ry * 0.5), QPointF(cx + rx * 0.5, cy + ry * 1.5));
      p.drawLine(QPointF(cx + rx, cy), QPointF(cx, cy + ry));
      draw_iso_edges(p, pal.ink, 1.45, cx, cy, rx, ry);
      return true;
    }
    case IconId::FemRefine: {
      // Adaptive mesh refinement: coarse left cells -> dense 2x2 subdivided right cells
      p.setPen(QPen(pal.ink, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.blue, a_lo));
      p.drawRoundedRect(QRectF(4.2, 4.8, 15.6, 14.4), 1.8, 1.8);
      p.setBrush(with_alpha(pal.teal, a_mid));
      p.setPen(Qt::NoPen);
      p.drawRect(QRectF(12.0, 4.8, 7.8, 14.4));
      p.setPen(QPen(pal.ink, 1.35));
      p.drawLine(QPointF(12.0, 4.8), QPointF(12.0, 19.2));
      p.drawLine(QPointF(4.2, 12.0), QPointF(19.8, 12.0));
      p.setPen(QPen(pal.ink, 1.15));
      p.drawLine(QPointF(15.9, 4.8), QPointF(15.9, 19.2));
      p.drawLine(QPointF(12.0, 8.4), QPointF(19.8, 8.4));
      p.drawLine(QPointF(12.0, 15.6), QPointF(19.8, 15.6));
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(pal.ink, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawRoundedRect(QRectF(4.2, 4.8, 15.6, 14.4), 1.8, 1.8);
      return true;
    }
    case IconId::FemBlocks: {
      p.setPen(Qt::NoPen);
      p.setBrush(with_alpha(pal.blue, a_lo));
      p.drawPolygon(iso_top(12.0, 12.0, 7.8, 4.4));
      p.setBrush(with_alpha(pal.blue, a_mid));
      p.drawPolygon(iso_left(12.0, 12.0, 7.8, 4.4));
      p.setBrush(with_alpha(pal.blue, a_hi));
      p.drawPolygon(iso_right(12.0, 12.0, 7.8, 4.4));
      p.setPen(QPen(with_alpha(pal.surface, 200), 1.05));
      p.drawLine(QPointF(8.1, 5.4), QPointF(15.9, 9.8));
      p.drawLine(QPointF(15.9, 5.4), QPointF(8.1, 9.8));
      p.drawLine(QPointF(4.2, 12.0), QPointF(12.0, 16.4));
      p.drawLine(QPointF(12.0, 16.4), QPointF(19.8, 12.0));
      draw_iso_edges(p, pal.blue, 1.35, 12.0, 12.0, 7.8, 4.4);
      return true;
    }
    case IconId::FemBC: {
      p.setPen(QPen(pal.ink, 1.7, Qt::SolidLine, Qt::RoundCap));
      p.drawLine(QPointF(7.4, 4.0), QPointF(7.4, 20.0));
      p.setPen(QPen(pal.ink_soft, 1.25, Qt::SolidLine, Qt::RoundCap));
      for (qreal y : {6.4, 10.2, 14.0, 17.8}) {
        p.drawLine(QPointF(7.4, y), QPointF(4.0, y + 2.1));
      }
      p.setPen(QPen(pal.orange, 1.75, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      for (qreal y : {8.2, 15.8}) {
        p.drawLine(QPointF(19.8, y), QPointF(10.0, y));
        p.drawPolyline(QPolygonF({{13.0, y - 2.5}, {10.0, y}, {13.0, y + 2.5}}));
      }
      return true;
    }
    case IconId::FemMaterials: {
      p.setPen(QPen(pal.ink, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(with_alpha(pal.teal, a_mid));
      p.drawPolygon(iso_top(12.0, 19.0, 7.6, 3.6));
      p.setBrush(with_alpha(pal.amber, a_mid));
      p.drawPolygon(iso_top(12.0, 15.2, 7.6, 3.6));
      p.setBrush(with_alpha(pal.blue, a_hi));
      p.drawPolygon(iso_top(12.0, 11.4, 7.6, 3.6));
      return true;
    }
    case IconId::FemSideSets: {
      draw_iso_edges(p, pal.ink_soft, 1.3, 12.0, 12.0, 7.6, 4.3);
      p.setBrush(with_alpha(pal.orange, pal.dark_bg ? 165 : 145));
      p.setPen(QPen(pal.orange, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(iso_right(12.0, 12.0, 7.6, 4.3));
      return true;
    }
    case IconId::FemNodeSets: {
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(pal.ink_soft, 1.35));
      p.drawRect(QRectF(5.8, 5.8, 12.4, 12.4));
      p.drawLine(QPointF(5.8, 18.2), QPointF(18.2, 5.8));
      p.setPen(QPen(pal.ink, 1.2));
      p.setBrush(pal.orange);
      for (QPointF pt : {QPointF(5.8, 5.8), QPointF(18.2, 5.8),
                         QPointF(5.8, 18.2), QPointF(18.2, 18.2)}) {
        p.drawEllipse(pt, 2.5, 2.5);
      }
      return true;
    }
    case IconId::FemSizing: {
      p.setBrush(with_alpha(pal.sky, a_lo));
      p.setPen(QPen(pal.blue, 1.4));
      p.drawRoundedRect(QRectF(4.0, 4.6, 16.0, 14.8), 1.6, 1.6);
      p.drawLine(QPointF(12.0, 4.6), QPointF(12.0, 19.4));
      p.setPen(QPen(pal.teal, 1.25));
      p.drawLine(QPointF(8.0, 4.6), QPointF(8.0, 19.4));
      p.drawLine(QPointF(4.0, 8.3), QPointF(12.0, 8.3));
      p.drawLine(QPointF(4.0, 12.0), QPointF(20.0, 12.0));
      p.drawLine(QPointF(4.0, 15.7), QPointF(12.0, 15.7));
      return true;
    }
    case IconId::FemSurface: {
      p.setBrush(with_alpha(pal.orange, a_mid));
      p.setPen(QPen(pal.orange, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.drawPolygon(QPolygonF({{4.4, 7.2}, {16.4, 4.4}, {19.6, 16.8}, {7.6, 19.6}}));
      p.drawLine(QPointF(4.4, 7.2), QPointF(19.6, 16.8));
      return true;
    }
    default:
      return false;
  }
}

}  // namespace meshx::gui::detail
