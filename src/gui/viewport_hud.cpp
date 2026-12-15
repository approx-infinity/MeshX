// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/viewport_hud.hpp"

#include <QHBoxLayout>
#include <QVBoxLayout>

#include "meshx/gui/design_tokens.hpp"
#include "meshx/gui/icons.hpp"
#include "meshx/gui/theme.hpp"

namespace meshx::gui {

ViewportHud::ViewportHud(QWidget* parent) : QFrame(parent) {
  setObjectName("ViewportHud");
  auto* clip_lay = new QHBoxLayout(this);
  clip_lay->setContentsMargins(8, 4, 8, 4);
  clip_lay->setSpacing(8);

  clip_axis_lbl_ = new QLabel("Section:", this);
  clip_axis_lbl_->setProperty("role", "muted");
  clip_slider_ = new QSlider(Qt::Horizontal, this);
  clip_slider_->setRange(0, 1000);
  clip_slider_->setValue(500);
  clip_slider_->setTracking(true);
  clip_slider_->setMinimumWidth(180);
  clip_coord_lbl_ = new QLabel("0.00 cm", this);
  clip_coord_lbl_->setProperty("role", "mono");
  clip_flip_btn_ = new QToolButton(this);
  clip_flip_btn_->setText("Flip");
  clip_flip_btn_->setToolTip("Flip clipping plane normal direction");
  clip_flip_btn_->setFixedHeight(22);
  clip_close_btn_ = new QToolButton(this);
  clip_close_btn_->setText("Off");
  clip_close_btn_->setToolTip("Disable section clipping");
  clip_close_btn_->setFixedHeight(22);

  clip_lay->addWidget(clip_axis_lbl_);
  clip_lay->addWidget(clip_slider_, 1);
  clip_lay->addWidget(clip_coord_lbl_);
  clip_lay->addWidget(clip_flip_btn_);
  clip_lay->addWidget(clip_close_btn_);

  connect(clip_slider_, &QSlider::valueChanged, this, [this](int val) {
    emit clip_pos_changed(val / 1000.0f);
  });
  connect(clip_flip_btn_, &QToolButton::clicked, this, &ViewportHud::clip_flipped);
  connect(clip_close_btn_, &QToolButton::clicked, this, &ViewportHud::clip_closed);

  set_dark_theme(false);
  setVisible(false);
  adjustSize();
}

void ViewportHud::set_dark_theme(bool dark) {
  const Tokens& t = tokens_for(dark ? ThemeMode::Dark : ThemeMode::Light);
  setStyleSheet(QString("QFrame#ViewportHud { background-color: %1;"
                        " border: 1px solid %2; border-radius: 6px; }")
                    .arg(t.bg_surface, t.border_strong));
}

void ViewportHud::set_clip_state(int axis_idx, int slider_val, double world_coord_cm) {
  static const char* kAxisNames[] = {"Off", "YZ", "ZX", "XY", "View"};
  const char* ax = (axis_idx >= 0 && axis_idx <= 4) ? kAxisNames[axis_idx] : "Section";
  clip_axis_lbl_->setText(QString("Section (%1):").arg(ax));
  clip_slider_->blockSignals(true);
  clip_slider_->setValue(slider_val);
  clip_slider_->blockSignals(false);
  clip_coord_lbl_->setText(QString("%1 cm").arg(world_coord_cm, 0, 'f', 2));
  setVisible(axis_idx != 0);
  adjustSize();
}

ViewportLeftToolbar::ViewportLeftToolbar(QWidget* parent) : QFrame(parent) {
  setObjectName("ViewportHud");
  auto* lay = new QVBoxLayout(this);
  lay->setContentsMargins(4, 6, 4, 6);
  lay->setSpacing(4);

  pick_grp_ = new QButtonGroup(this);
  pick_grp_->setExclusive(true);

  auto add_btn = [&](IconId icon, const QString& tip, int pick_id = -1) {
    auto* b = new QToolButton(this);
    b->setFixedSize(28, 28);
    b->setToolTip(tip);
    b->setAccessibleName(tip);
    b->setProperty("icon_id", static_cast<int>(icon));
    if (pick_id >= 0) {
      b->setCheckable(true);
      pick_grp_->addButton(b, pick_id);
    }
    buttons_.append(b);
    lay->addWidget(b);
    return b;
  };

  auto* b_vol = add_btn(IconId::PickVolume, "Pick Volumes (V)", 0);
  add_btn(IconId::PickSurface, "Pick Surfaces (S)", 1);
  add_btn(IconId::PickEdge, "Pick Edges (C)", 7);
  add_btn(IconId::Measure, "Measure Distance (M)", 2);
  add_btn(IconId::PaintBrush, "Paint Refinement Patch (B)", 3);
  add_btn(IconId::Eraser, "Erase Painted Selection (E)", 6);
  add_btn(IconId::Lasso, "Lasso Partial Region (L)", 4);
  add_btn(IconId::ZoneBox, "Place 3D Refinement Zone (Z)", 5);
  b_vol->setChecked(true);

  auto* sep = new QFrame(this);
  sep->setFrameShape(QFrame::HLine);
  lay->addWidget(sep);

  connect(add_btn(IconId::FitView, "Fit View (F)"), &QToolButton::clicked,
          this, &ViewportLeftToolbar::fit_requested);
  connect(add_btn(IconId::ViewIso, "Isometric View"), &QToolButton::clicked,
          this, &ViewportLeftToolbar::view_iso_requested);
  connect(add_btn(IconId::ViewFront, "Front View (+X, 1)"), &QToolButton::clicked,
          this, &ViewportLeftToolbar::view_front_requested);
  connect(add_btn(IconId::ViewRight, "Right View (+Y, 3)"), &QToolButton::clicked,
          this, &ViewportLeftToolbar::view_right_requested);
  connect(add_btn(IconId::ViewTop, "Top View (+Z, 7)"), &QToolButton::clicked,
          this, &ViewportLeftToolbar::view_top_requested);
  connect(add_btn(IconId::Export, "Save Viewport PNG Screenshot"), &QToolButton::clicked,
          this, &ViewportLeftToolbar::screenshot_requested);

  connect(pick_grp_, &QButtonGroup::idClicked, this, [this](int id) {
    if (id >= 3 && id == active_pick_id_) {
      set_pick_mode(0);
      emit pick_mode_requested(0);
      return;
    }
    active_pick_id_ = id;
    emit pick_mode_requested(id);
  });
  set_dark_theme(false);
  adjustSize();
}

void ViewportLeftToolbar::set_dark_theme(bool dark) {
  const ThemeMode mode = dark ? ThemeMode::Dark : ThemeMode::Light;
  const Tokens& t = tokens_for(mode);
  setStyleSheet(QString("QFrame#ViewportHud { background-color: %1;"
                        " border: 1px solid %2; border-radius: 9px; }")
                    .arg(t.bg_surface, t.border_subtle));
  const QColor col = icon_color_for_theme(mode);
  for (QToolButton* b : buttons_) {
    const auto id = static_cast<IconId>(b->property("icon_id").toInt());
    b->setIcon(make_icon(id, col, 18));
  }
}

void ViewportLeftToolbar::set_pick_mode(int mode) {
  active_pick_id_ = mode;
  if (auto* b = pick_grp_->button(mode)) {
    pick_grp_->blockSignals(true);
    b->setChecked(true);
    pick_grp_->blockSignals(false);
  }
}

}  // namespace meshx::gui
