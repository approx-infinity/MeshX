// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QPainter>
#include <QPoint>
#include <QSize>
#include <array>

namespace meshx::gui {

struct Tokens;

void draw_shaded_view_cube(QPainter& p,
                           const QSize& size,
                           const std::array<float, 16>& view_mat,
                           const Tokens& tok,
                           const QPoint& hover_pos,
                           bool dark);

}  // namespace meshx::gui
