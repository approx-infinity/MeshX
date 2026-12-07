// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QPainter>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>

#include <array>
#include <cstddef>
#include <optional>
#include <utility>

#include "meshx/core/bvh.hpp"

namespace meshx::gui {

struct OverlayStats {
  std::size_t volumes = 0;
  std::size_t surfaces = 0;
  std::size_t triangles = 0;
  std::size_t open_edges = 0;
  bool orthographic = false;
  bool dark_theme = false;
  bool has_measure = false;
  bool has_measure_p1 = false;
  bool has_measure_hover = false;
  QPointF measure_screen_a;
  QPointF measure_screen_b;
  QPointF measure_hover_screen;
  QString measure_label;
  bool has_plane_axes = false;
  int plane_mode = 0;  // 1=XY, 2=YZ, 3=XZ
  QPointF plane_origin;
  QPointF plane_ax1_neg;
  QPointF plane_ax1_pos;
  QPointF plane_ax2_neg;
  QPointF plane_ax2_pos;
  // GUI-4.9: box select marquee, hover tooltip, scale bar
  bool has_box_select = false;
  QRect box_select_rect;
  QString hover_tooltip;
  QPoint hover_pos;
  double world_units_per_px = 0.0;
};

struct ViewCubeHit {
  float yaw_deg = -45.0f;
  float pitch_deg = 30.0f;
  QString name;
};

// Draws the bottom-left XYZ axis triad, top-right shaded clickable 3D View Cube,
// 3D measurement overlay, bottom-right stats pill, and welcome card.
// Draws the bottom-left XYZ axis triad + scale bar, top-right shaded clickable 3D View Cube v2,
// 3D measurement overlay, box select marquee, hover tooltip, and bottom-right stats pill.
void paint_viewport_overlays(QPainter& p,
                             const QSize& size,
                             const std::array<float, 16>& view_mat,
                             const OverlayStats& stats);

// Populates 2D plane center axes and 2D/3D measurement overlay coordinates & label.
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
                              bool has_hover = false,
                              const Vec3& hover_pt = Vec3{});

// Returns a standard view if the user clicked a face on the shaded 3D View Cube
// or one of the quick-view pills.
// Returns a standard view if the user clicked a face, edge/corner, or Home/Iso pill on View Cube v2 (GUI-4.7).
std::optional<ViewCubeHit> hit_test_view_cube(const QPoint& pos,
                                              const QSize& size,
                                              const std::array<float, 16>& view_mat);

}  // namespace meshx::gui
