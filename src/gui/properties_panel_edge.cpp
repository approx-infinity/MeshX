// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/properties_panel.hpp"

#include <QFormLayout>
#include <QHBoxLayout>

namespace meshx::gui {

void PropertiesPanel::setup_edge_page() {
  auto* p4 = new QWidget(stack_);
  auto* f4 = new QFormLayout(p4);
  f4->setContentsMargins(2, 2, 2, 2);
  f4->setHorizontalSpacing(10);
  f4->setVerticalSpacing(5);
  f4->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  f4->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

  auto mk_key = [p4](const QString& txt) {
    auto* k = new QLabel(txt, p4);
    k->setProperty("role", "muted");
    return k;
  };
  auto mk_val = [p4](const QString& txt) {
    auto* v = new QLabel(txt, p4);
    v->setProperty("role", "kpi-val");
    v->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return v;
  };

  ed_id_lbl_ = mk_val("#0");
  ed_len_lbl_ = mk_val("—");
  ed_min_sb_ = new QDoubleSpinBox(p4);
  ed_min_sb_->setRange(0.0, 1000.0);
  ed_min_sb_->setDecimals(4);
  ed_min_sb_->setSpecialValueText("Auto");
  ed_max_sb_ = new QDoubleSpinBox(p4);
  ed_max_sb_->setRange(0.0, 1000.0);
  ed_max_sb_->setDecimals(4);
  ed_max_sb_->setSpecialValueText("Auto");

  auto* ed_btn = new QPushButton("Apply Curve Sizing", p4);
  auto* sz_row = new QHBoxLayout;
  sz_row->setContentsMargins(0, 0, 0, 0);
  sz_row->setSpacing(4);
  sz_row->addWidget(ed_min_sb_, 1);
  sz_row->addWidget(ed_max_sb_, 1);
  sz_row->addWidget(ed_btn);
  connect(ed_btn, &QPushButton::clicked, this, [this] {
    if (current_edge_id_ != 0) {
      emit curve_mesh_size_requested(current_edge_id_, ed_min_sb_->value(),
                                     ed_max_sb_->value());
    }
  });

  f4->addRow(mk_key("Curve ID:"), ed_id_lbl_);
  f4->addRow(mk_key("Length (cm):"), ed_len_lbl_);
  f4->addRow(mk_key("Curve Sizing:"), sz_row);
  stack_->addWidget(p4);
}

void PropertiesPanel::set_edge_selection(
    std::uint32_t edge_id,
    const api::CurveSummary* curve,
    const std::map<std::uint32_t, api::MeshSizeOverride>& curve_overrides) {
  current_ids_.clear();
  current_surface_id_ = 0;
  current_edge_id_ = edge_id;
  title_lbl_->setText(QString("Inspector — Edge #%1").arg(edge_id));
  ed_id_lbl_->setText(QString("#%1").arg(edge_id));
  ed_len_lbl_->setText(curve ? QString::number(curve->length, 'g', 6) : "—");
  if (auto it = curve_overrides.find(edge_id); it != curve_overrides.end()) {
    ed_min_sb_->setValue(it->second.min_size);
    ed_max_sb_->setValue(it->second.max_size);
  } else {
    ed_min_sb_->setValue(0.0);
    ed_max_sb_->setValue(0.0);
  }
  stack_->setCurrentIndex(4);
}

}  // namespace meshx::gui
