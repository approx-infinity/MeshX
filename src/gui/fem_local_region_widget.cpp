// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/fem_local_region_widget.hpp"

#include <QColor>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QRegularExpression>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "meshx/gui/icons.hpp"
#include "meshx/gui/theme.hpp"

namespace meshx::gui {
namespace {

template <typename SpinBase>
struct CompactSpin : SpinBase {
  using SpinBase::SpinBase;
  QSize minimumSizeHint() const override {
    QSize s = SpinBase::minimumSizeHint();
    s.setWidth(std::min(s.width(), 68));
    return s;
  }
};

void mk_compact_combo(QComboBox* cb) {
  cb->setMinimumWidth(0);
  cb->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  cb->setMinimumContentsLength(4);
  cb->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

QPushButton* mk_tool_btn(QWidget* p, const QString& text, const QString& tip, bool checkable = true) {
  auto* b = new QPushButton(text, p);
  b->setMinimumWidth(0);
  b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  b->setIconSize(QSize(16, 16));
  b->setCheckable(checkable);
  b->setToolTip(tip);
  return b;
}

QDoubleSpinBox* mk_spin(QWidget* p, double lo, double hi, double val, int dec, const char* special = nullptr) {
  auto* sb = new CompactSpin<QDoubleSpinBox>(p);
  sb->setMinimumWidth(0);
  sb->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  sb->setRange(lo, hi);
  sb->setDecimals(dec);
  if (special) sb->setSpecialValueText(special);
  sb->setValue(val);
  return sb;
}

std::vector<std::uint32_t> parse_uint_csv(const QString& txt) {
  std::vector<std::uint32_t> out;
  std::set<std::uint32_t> seen;
  for (const QString& tok : txt.split(QRegularExpression("[,;\\s]+"), Qt::SkipEmptyParts)) {
    bool ok = false;
    const std::uint32_t v = tok.toUInt(&ok);
    if (ok && v > 0 && seen.insert(v).second) out.push_back(v);
  }
  return out;
}

QString fmt_uint_csv(const std::vector<std::uint32_t>& ids) {
  QStringList parts;
  for (std::uint32_t id : ids) parts << QString::number(id);
  return parts.join(", ");
}

}  // namespace

FemLocalRegionWidget::FemLocalRegionWidget(QWidget* parent) : QWidget(parent) {
  auto* lay = new QVBoxLayout(this);
  lay->setContentsMargins(0, 0, 0, 0);
  lay->setSpacing(4);
  auto* f = new QFormLayout();
  f->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
  f->setSpacing(4);

  auto* rrow = new QHBoxLayout();
  rrow->setSpacing(3);
  reg_cb_ = new QComboBox(this);
  mk_compact_combo(reg_cb_);
  reg_cb_->addItem("<New Region>", 0);
  auto* btn_new = new QPushButton("+", this);
  btn_new->setStyleSheet("padding: 2px 4px;");
  btn_new->setFixedWidth(28);
  btn_new->setToolTip("Start a new partial refinement region.");
  auto* btn_del = new QPushButton("Del", this);
  btn_del->setStyleSheet("padding: 2px 6px;");
  btn_del->setFixedWidth(40);
  btn_del->setToolTip("Delete selected refinement region.");
  rrow->addWidget(reg_cb_, 1);
  rrow->addWidget(btn_new);
  rrow->addWidget(btn_del);
  f->addRow("Region:", rrow);

  auto* tools_grid = new QGridLayout();
  tools_grid->setContentsMargins(0, 0, 0, 0);
  tools_grid->setSpacing(3);
  tools_grid->setColumnStretch(0, 1);
  tools_grid->setColumnStretch(1, 1);
  btn_paint_ = mk_tool_btn(this, "Paint", "Drag on 3D model to paint (click again to exit, Right-drag rotates).");
  btn_lasso_ = mk_tool_btn(this, "Lasso", "Freeform lasso (click again to exit, Right-drag rotates).");
  btn_zone_ = mk_tool_btn(this, "3D Zone", "Press & drag 3D zone (click again to exit, Right-drag rotates).");
  btn_erase_ = mk_tool_btn(this, "Eraser", "Drag on 3D model to erase selection (E, click again to exit).");
  tools_grid->addWidget(btn_paint_, 0, 0);
  tools_grid->addWidget(btn_lasso_, 0, 1);
  tools_grid->addWidget(btn_zone_, 1, 0);
  tools_grid->addWidget(btn_erase_, 1, 1);
  f->addRow("Tools:", tools_grid);

  zone_shape_cb_ = new QComboBox(this);
  mk_compact_combo(zone_shape_cb_);
  zone_shape_cb_->addItems({"Sphere", "Box", "Cylinder", "Painted"});
  f->addRow("Shape:", zone_shape_cb_);

  rad_sl_ = new QSlider(Qt::Horizontal, this);
  rad_sl_->setMinimumWidth(0);
  rad_sl_->setRange(1, 200);
  rad_sl_->setValue(15);
  f->addRow("Size / Rad:", rad_sl_);

  auto* sz_row = new QHBoxLayout();
  sz_row->setSpacing(3);
  rad_sb_ = mk_spin(this, 0.001, 1e5, 1.5, 3);
  auto* btn_pclr = new QPushButton("Clear", this);
  btn_pclr->setMinimumWidth(0);
  btn_pclr->setToolTip("Clear painted brush selection.");
  sz_row->addWidget(rad_sb_, 1);
  sz_row->addWidget(btn_pclr, 1);
  f->addRow("", sz_row);

  sel_info_lbl_ = new QLabel("Use Paint, Lasso, 3D Zone, or Eraser in view.", this);
  sel_info_lbl_->setProperty("role", "muted");
  sel_info_lbl_->setWordWrap(true);
  f->addRow(sel_info_lbl_);

  scope_cb_ = new QComboBox(this);
  mk_compact_combo(scope_cb_);
  scope_cb_->addItem("All Overlapping", false);
  scope_cb_->addItem("Scoped Vol / Surf", true);
  f->addRow("Scope:", scope_cb_);

  scope_ids_w_ = new QWidget(this);
  auto* sl = new QHBoxLayout(scope_ids_w_);
  sl->setContentsMargins(0, 0, 0, 0);
  sl->setSpacing(3);
  scope_vols_ed_ = new QLineEdit(scope_ids_w_);
  scope_vols_ed_->setMinimumWidth(0);
  scope_vols_ed_->setPlaceholderText("Vol IDs");
  scope_surfs_ed_ = new QLineEdit(scope_ids_w_);
  scope_surfs_ed_->setMinimumWidth(0);
  scope_surfs_ed_->setPlaceholderText("Surf IDs");
  sl->addWidget(scope_vols_ed_, 1); sl->addWidget(scope_surfs_ed_, 1);
  f->addRow("Scope IDs:", scope_ids_w_);
  connect(scope_cb_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
    scope_ids_w_->setEnabled(scope_cb_->currentData().toBool());
    emit region_preview_changed(current_region());
  });
  scope_ids_w_->setEnabled(false);

  min_sz_sb_ = mk_spin(this, 0.0, 1e5, 0.0, 5, "Auto");
  max_sz_sb_ = mk_spin(this, 0.0, 1e5, 0.25, 5, "Auto");
  max_elems_sb_ = new CompactSpin<QSpinBox>(this);
  max_elems_sb_->setMinimumWidth(0);
  max_elems_sb_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  max_elems_sb_->setRange(0, 50000000);
  max_elems_sb_->setSingleStep(5000);
  max_elems_sb_->setSpecialValueText("Auto");
  cur_elems_lbl_ = new QLabel("—", this);
  f->addRow("Min Size:", min_sz_sb_);
  f->addRow("Max Size:", max_sz_sb_);
  f->addRow("Max Elems:", max_elems_sb_);
  f->addRow("Cur Elems:", cur_elems_lbl_);

  auto* b_row = new QHBoxLayout();
  b_row->setSpacing(4);
  auto* btn_apply = new QPushButton("Save Region", this);
  btn_apply->setMinimumWidth(0);
  auto* btn_clear = new QPushButton("Clear All", this);
  btn_clear->setMinimumWidth(0);
  b_row->addWidget(btn_apply, 2);
  b_row->addWidget(btn_clear, 1);

  lay->addLayout(f);
  lay->addLayout(b_row);

  connect(btn_paint_, &QPushButton::clicked, this, [this](bool checked) {
    if (!checked) { emit pick_mode_off_requested(); return; }
    btn_erase_->setChecked(false); btn_lasso_->setChecked(false); btn_zone_->setChecked(false);
    zone_shape_cb_->blockSignals(true); zone_shape_cb_->setCurrentIndex(3); zone_shape_cb_->blockSignals(false);
    emit brush_radius_changed(rad_sb_->value());
    emit paint_tool_requested();
  });
  connect(btn_erase_, &QPushButton::clicked, this, [this](bool checked) {
    if (!checked) { emit pick_mode_off_requested(); return; }
    btn_paint_->setChecked(false); btn_lasso_->setChecked(false); btn_zone_->setChecked(false);
    emit brush_radius_changed(rad_sb_->value());
    emit erase_tool_requested();
  });
  connect(btn_lasso_, &QPushButton::clicked, this, [this](bool checked) {
    if (!checked) { emit pick_mode_off_requested(); return; }
    btn_paint_->setChecked(false); btn_erase_->setChecked(false); btn_zone_->setChecked(false);
    zone_shape_cb_->blockSignals(true); zone_shape_cb_->setCurrentIndex(3); zone_shape_cb_->blockSignals(false);
    emit lasso_tool_requested();
  });
  connect(btn_zone_, &QPushButton::clicked, this, [this](bool checked) {
    if (!checked) { emit pick_mode_off_requested(); return; }
    btn_paint_->setChecked(false); btn_erase_->setChecked(false); btn_lasso_->setChecked(false);
    if (zone_shape_cb_->currentIndex() == 3) {
      zone_shape_cb_->blockSignals(true);
      zone_shape_cb_->setCurrentIndex(last_zone_shape_);
      zone_shape_cb_->blockSignals(false);
    }
    draft_.shape = zone_shape_cb_->currentIndex();
    emit pick_zone_tool_requested(zone_shape_cb_->currentIndex());
  });
  connect(btn_pclr, &QPushButton::clicked, this, [this] {
    draft_.points.clear();
    cur_elems_lbl_->setText("—");
    update_preview_summary();
    emit paint_clear_requested();
  });
  connect(zone_shape_cb_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int sh) {
    draft_.shape = sh;
    if (sh < 3) last_zone_shape_ = sh;
    update_preview_summary();
    if (sh < 3) emit region_preview_changed(current_region());
  });
  connect(rad_sl_, &QSlider::valueChanged, this, [this](int v) {
    const double r = std::max(0.05, static_cast<double>(v) * 0.2);
    rad_sb_->blockSignals(true); rad_sb_->setValue(r); rad_sb_->blockSignals(false);
    set_size_radius(r);
  });
  connect(rad_sb_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double r) {
    rad_sl_->blockSignals(true);
    rad_sl_->setValue(std::clamp(static_cast<int>(std::lround(r / 0.2)), 1, 200));
    rad_sl_->blockSignals(false);
    set_size_radius(r);
  });
  connect(btn_new, &QPushButton::clicked, this, [this] {
    reg_cb_->setCurrentIndex(0);
    draft_ = api::RefinementRegionInfo{};
    cur_elems_lbl_->setText("—");
    update_preview_summary();
    emit active_region_changed(0);
  });
  connect(btn_del, &QPushButton::clicked, this, [this] {
    const std::uint32_t rid = selected_region_id();
    if (rid != 0) emit region_delete_requested(rid);
  });
  connect(btn_apply, &QPushButton::clicked, this, [this] {
    emit region_upsert_requested(current_region());
  });
  connect(btn_clear, &QPushButton::clicked, this, &FemLocalRegionWidget::regions_clear_requested);
  connect(reg_cb_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
    const std::uint32_t rid = selected_region_id();
    for (const auto& r : cached_regions_) {
      if (r.id == rid) { load_region_into_form(r); break; }
    }
    auto cit = cached_counts_.find(rid);
    set_live_element_count(cit != cached_counts_.end() ? cit->second : 0);
    if (rid == 0) cur_elems_lbl_->setText("—");
    emit active_region_changed(rid);
  });
  refresh_icons(icon_color_for_theme(ThemeMode::Light));
}

void FemLocalRegionWidget::refresh_icons(const QColor& color) {
  if (btn_paint_) btn_paint_->setIcon(make_icon(IconId::PaintBrush, color, 16));
  if (btn_lasso_) btn_lasso_->setIcon(make_icon(IconId::Lasso, color, 16));
  if (btn_zone_) btn_zone_->setIcon(make_icon(IconId::ZoneBox, color, 16));
  if (btn_erase_) btn_erase_->setIcon(make_icon(IconId::Eraser, color, 16));
}

std::uint32_t FemLocalRegionWidget::selected_region_id() const {
  return reg_cb_ ? reg_cb_->currentData().toUInt() : 0;
}

void FemLocalRegionWidget::set_size_radius(double r) {
  const double clamped = std::max(0.01, r);
  draft_.radius = clamped;
  if (draft_.shape == 1) draft_.size = {clamped * 2.0, clamped * 2.0, clamped * 2.0};
  else if (draft_.shape == 2) draft_.size.y = std::max(clamped * 2.0, draft_.size.y);
  emit brush_radius_changed(clamped);
  if (draft_.shape < 3) emit region_preview_changed(current_region());
  update_preview_summary();
}

void FemLocalRegionWidget::set_live_element_count(std::size_t count) {
  if (cur_elems_lbl_) cur_elems_lbl_->setText(QString("%L1 elems").arg(static_cast<qulonglong>(count)));
}

void FemLocalRegionWidget::update_preview_summary() {
  if (!sel_info_lbl_) return;
  const int sh = zone_shape_cb_->currentIndex();
  if (sh == 3) {
    sel_info_lbl_->setText(draft_.points.empty()
                               ? "Drag Paint or Lasso directly on 3D model."
                               : QString("%1 pts selected visually").arg(draft_.points.size()));
    return;
  }
  static const char* kSh[] = {"Sphere", "Box", "Cylinder"};
  sel_info_lbl_->setText(QString("%1 R=%2 (drag on model or adjust slider)")
                             .arg(kSh[std::clamp(sh, 0, 2)]).arg(rad_sb_->value(), 0, 'g', 3));
}

api::RefinementRegionInfo FemLocalRegionWidget::current_region() const {
  api::RefinementRegionInfo r = draft_;
  r.id = selected_region_id();
  r.shape = zone_shape_cb_->currentIndex();
  r.radius = rad_sb_->value();
  if (r.shape == 1 && r.size.x <= 1e-6) r.size = {r.radius * 2.0, r.radius * 2.0, r.radius * 2.0};
  r.min_mesh_size = min_sz_sb_->value();
  r.max_mesh_size = max_sz_sb_->value();
  r.max_elements = static_cast<std::size_t>(max_elems_sb_->value());
  r.scoped_only = scope_cb_->currentData().toBool();
  r.scope_volumes = parse_uint_csv(scope_vols_ed_->text());
  r.scope_surfaces = parse_uint_csv(scope_surfs_ed_->text());
  return r;
}

void FemLocalRegionWidget::load_region_into_form(const api::RefinementRegionInfo& r) {
  draft_ = r;
  zone_shape_cb_->blockSignals(true);
  zone_shape_cb_->setCurrentIndex(std::clamp(r.shape, 0, 3));
  zone_shape_cb_->blockSignals(false);
  rad_sb_->blockSignals(true); rad_sb_->setValue(std::max(0.01, r.radius)); rad_sb_->blockSignals(false);
  min_sz_sb_->setValue(r.min_mesh_size);
  max_sz_sb_->setValue(r.max_mesh_size);
  max_elems_sb_->setValue(static_cast<int>(r.max_elements));
  scope_cb_->blockSignals(true); scope_cb_->setCurrentIndex(r.scoped_only ? 1 : 0); scope_cb_->blockSignals(false);
  scope_ids_w_->setEnabled(r.scoped_only);
  scope_vols_ed_->setText(fmt_uint_csv(r.scope_volumes));
  scope_surfs_ed_->setText(fmt_uint_csv(r.scope_surfaces));
  update_preview_summary();
}

void FemLocalRegionWidget::refresh_regions(const ProjectSnapshot& snap) {
  const std::size_t old_count = cached_regions_.size();
  cached_regions_ = snap.refinement_regions;
  cached_counts_ = snap.region_elem_counts;
  const std::uint32_t prev = selected_region_id();
  reg_cb_->blockSignals(true);
  reg_cb_->clear();
  reg_cb_->addItem("<New Region>", 0);
  static const char* kShapes[] = {"Sphere", "Box", "Cylinder", "Painted"};
  for (const auto& r : snap.refinement_regions) {
    const QString pend = snap.pending_local_regions.count(r.id) ? " *" : "";
    reg_cb_->addItem(QString("#%1 %2 (%3)%4")
                         .arg(r.id).arg(kShapes[std::clamp(r.shape, 0, 3)])
                         .arg(r.scoped_only ? "Scoped" : "All").arg(pend),
                     r.id);
  }
  int idx = reg_cb_->findData(prev);
  if (!snap.refinement_regions.empty() &&
      ((prev == 0 && snap.refinement_regions.size() > old_count) || idx < 0)) {
    idx = reg_cb_->count() - 1;
  }
  reg_cb_->setCurrentIndex(std::max(0, idx));
  reg_cb_->blockSignals(false);
  const std::uint32_t cur = selected_region_id();
  if (auto cit = cached_counts_.find(cur); cit != cached_counts_.end()) {
    set_live_element_count(cit->second);
  }
}

void FemLocalRegionWidget::set_active_pick_mode(int mode) {
  if (btn_paint_) btn_paint_->setChecked(mode == 3);
  if (btn_erase_) btn_erase_->setChecked(mode == 6);
  if (btn_lasso_) btn_lasso_->setChecked(mode == 4);
  if (btn_zone_) btn_zone_->setChecked(mode == 5);
  if (mode == 5 && zone_shape_cb_ && zone_shape_cb_->currentIndex() == 3) {
    zone_shape_cb_->blockSignals(true);
    zone_shape_cb_->setCurrentIndex(last_zone_shape_);
    zone_shape_cb_->blockSignals(false);
    draft_.shape = last_zone_shape_;
  }
}

void FemLocalRegionWidget::reset_for_next_region() {
  if (!reg_cb_) return;
  reg_cb_->blockSignals(true);
  reg_cb_->setCurrentIndex(0);
  reg_cb_->blockSignals(false);
  draft_.id = 0;
}

void FemLocalRegionWidget::set_drawn_zone(const api::RefinementRegionInfo& draft,
                                          const std::set<std::uint32_t>& hit_vols,
                                          const std::set<std::uint32_t>& hit_surfs) {
  draft_.shape = draft.shape;
  if (draft.shape >= 0 && draft.shape < 3) last_zone_shape_ = draft.shape;
  draft_.center = draft.center;
  draft_.size = draft.size;
  draft_.axis = draft.axis;
  draft_.radius = draft.radius;
  zone_shape_cb_->blockSignals(true); zone_shape_cb_->setCurrentIndex(std::clamp(draft.shape, 0, 2)); zone_shape_cb_->blockSignals(false);
  rad_sb_->blockSignals(true); rad_sb_->setValue(draft.radius); rad_sb_->blockSignals(false);
  rad_sl_->blockSignals(true); rad_sl_->setValue(std::clamp(static_cast<int>(std::lround(draft.radius / 0.2)), 1, 200)); rad_sl_->blockSignals(false);
  if (!hit_vols.empty()) scope_vols_ed_->setText(fmt_uint_csv({hit_vols.begin(), hit_vols.end()}));
  if (!hit_surfs.empty()) scope_surfs_ed_->setText(fmt_uint_csv({hit_surfs.begin(), hit_surfs.end()}));
  update_preview_summary();
}

void FemLocalRegionWidget::set_painted_points(const std::vector<Vec3>& pts,
                                              const std::set<std::uint32_t>& hit_vols,
                                              const std::set<std::uint32_t>& hit_surfs) {
  draft_.shape = 3;
  draft_.points = pts;
  zone_shape_cb_->blockSignals(true); zone_shape_cb_->setCurrentIndex(3); zone_shape_cb_->blockSignals(false);
  if (!hit_vols.empty()) scope_vols_ed_->setText(fmt_uint_csv({hit_vols.begin(), hit_vols.end()}));
  if (!hit_surfs.empty()) scope_surfs_ed_->setText(fmt_uint_csv({hit_surfs.begin(), hit_surfs.end()}));
  update_preview_summary();
}

}  // namespace meshx::gui
