// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/properties_panel.hpp"

#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>

namespace meshx::gui {

namespace {
void update_valid_badge(QLabel* lbl, const QString& text) {
  const int len = text.trimmed().toUtf8().size();
  const char* role = (len == 0) ? "warn" : ((len > 27) ? "error" : "pass");
  lbl->setText(len == 0 ? "Unassigned"
                        : (len > 27 ? QString("%1/27 (>27ch!)").arg(len)
                                    : QString("%1/27 OK").arg(len)));
  lbl->setProperty("role", role);
  lbl->style()->unpolish(lbl);
  lbl->style()->polish(lbl);
}

QFormLayout* make_inspector_form(QWidget* page) {
  auto* f = new QFormLayout(page);
  f->setContentsMargins(2, 2, 2, 2);
  f->setHorizontalSpacing(10);
  f->setVerticalSpacing(5);
  f->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  f->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
  return f;
}

QLabel* make_key_lbl(const QString& text, QWidget* p) {
  auto* k = new QLabel(text, p);
  k->setProperty("role", "muted");
  return k;
}

QLabel* make_val_lbl(const QString& text, QWidget* p) {
  auto* v = new QLabel(text, p);
  v->setProperty("role", "kpi-val");
  v->setTextInteractionFlags(Qt::TextSelectableByMouse);
  return v;
}
}  // namespace

PropertiesPanel::PropertiesPanel(QWidget* parent) : QWidget(parent) {
  setMinimumWidth(215);
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(6, 0, 6, 6);
  root->setSpacing(0);

  auto* card = new QFrame(this);
  card->setObjectName("InspectorCard");
  auto* card_lay = new QVBoxLayout(card);
  card_lay->setContentsMargins(0, 0, 0, 0);
  card_lay->setSpacing(0);

  auto* hdr = new QFrame(card);
  hdr->setObjectName("InspectorHeader");
  auto* hdr_lay = new QHBoxLayout(hdr);
  hdr_lay->setContentsMargins(9, 5, 9, 5);
  title_lbl_ = new QLabel("Inspector — Project Summary", hdr);
  title_lbl_->setProperty("role", "accent");
  hdr_lay->addWidget(title_lbl_);
  card_lay->addWidget(hdr);

  auto* scroll = new QScrollArea(card);
  scroll->setObjectName("InspectorScroll");
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setWidgetResizable(true);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  auto* body = new QWidget(scroll);
  body->setObjectName("InspectorBody");
  auto* body_lay = new QVBoxLayout(body);
  body_lay->setContentsMargins(8, 6, 8, 8);
  body_lay->setSpacing(0);

  stack_ = new QStackedWidget(body);
  stack_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  body_lay->addWidget(stack_);
  body_lay->addStretch();
  scroll->setWidget(body);
  card_lay->addWidget(scroll, 1);
  root->addWidget(card, 1);

  // Page 0: Project / FEM Summary (No Selection)
  auto* p0 = new QWidget(stack_);
  auto* f0 = make_inspector_form(p0);
  sum_units_lbl_ = make_val_lbl("cm (DAGMC)", p0);
  sum_vols_lbl_ = make_val_lbl("0", p0);
  sum_surfs_lbl_ = make_val_lbl("0", p0);
  sum_tris_lbl_ = make_val_lbl("0", p0);
  sum_unassigned_lbl_ = make_val_lbl("0", p0);
  sum_overrides_lbl_ = make_val_lbl("0", p0);
  sum_row3_key_ = make_key_lbl("Triangles:", p0);
  sum_row4_key_ = make_key_lbl("Unassigned Mats:", p0);
  sum_row5_key_ = make_key_lbl("Mesh Overrides:", p0);
  f0->addRow(make_key_lbl("Units:", p0), sum_units_lbl_);
  f0->addRow(make_key_lbl("Volumes:", p0), sum_vols_lbl_);
  f0->addRow(make_key_lbl("Surfaces:", p0), sum_surfs_lbl_);
  f0->addRow(sum_row3_key_, sum_tris_lbl_);
  f0->addRow(sum_row4_key_, sum_unassigned_lbl_);
  f0->addRow(sum_row5_key_, sum_overrides_lbl_);
  stack_->addWidget(p0);

  // Page 1: Single Volume
  auto* p1 = new QWidget(stack_);
  auto* f1 = make_inspector_form(p1);
  v1_id_lbl_ = make_val_lbl("—", p1);
  v1_name_edit_ = new QLineEdit(p1);
  connect(v1_name_edit_, &QLineEdit::editingFinished, this, [this] {
    if (current_ids_.size() == 1 && !v1_name_edit_->text().trimmed().isEmpty()) {
      emit volume_rename_requested(current_ids_.front(), v1_name_edit_->text().trimmed());
    }
  });

  auto* mat1_row = new QHBoxLayout();
  v1_mat_combo_ = new QComboBox(p1);
  v1_mat_combo_->setEditable(true);
  v1_mat_valid_ = new QLabel("0/27", p1);
  auto* v1_apply = new QPushButton("Apply", p1);
  mat1_row->addWidget(v1_mat_combo_, 1);
  mat1_row->addWidget(v1_apply);
  connect(v1_mat_combo_, &QComboBox::editTextChanged, this, [this](const QString& t) {
    update_valid_badge(v1_mat_valid_, t);
  });
  connect(v1_apply, &QPushButton::clicked, this, [this] {
    const QString m = v1_mat_combo_->currentText().trimmed();
    const bool len_ok = (mode_ == WorkbenchMode::Fem) || (m.toUtf8().size() <= 27);
    if (!current_ids_.empty() && !m.isEmpty() && len_ok) {
      emit material_assign_requested(current_ids_, m);
    }
  });

  v1_vol_lbl_ = make_val_lbl("—", p1);
  v1_bbox_lbl_ = make_val_lbl("—", p1);
  v1_surfs_lbl_ = make_val_lbl("—", p1);

  auto* mesh1_row = new QHBoxLayout();
  mesh1_row->setSpacing(3);
  auto init_sb = [](QDoubleSpinBox* sb, const char* prefix) {
    sb->setDecimals(3);
    sb->setRange(0.0, 1e5);
    sb->setPrefix(prefix);
    sb->setButtonSymbols(QAbstractSpinBox::NoButtons);
    sb->setMinimumWidth(52);
    sb->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  };
  v1_min_sb_ = new QDoubleSpinBox(p1);
  init_sb(v1_min_sb_, "min:");
  v1_max_sb_ = new QDoubleSpinBox(p1);
  init_sb(v1_max_sb_, "max:");
  auto* v1_mesh_btn = new QPushButton("Set", p1);
  v1_mesh_btn->setMinimumWidth(36);
  mesh1_row->addWidget(v1_min_sb_, 1);
  mesh1_row->addWidget(v1_max_sb_, 1);
  mesh1_row->addWidget(v1_mesh_btn);
  connect(v1_mesh_btn, &QPushButton::clicked, this, [this] {
    if (!current_ids_.empty()) {
      emit local_mesh_size_requested(current_ids_, v1_min_sb_->value(), v1_max_sb_->value());
    }
  });

  v1_dagmc_tag_key_ = make_key_lbl("DAGMC Tag:", p1);
  v1_mesh_key_ = make_key_lbl("Facet Override:", p1);
  f1->addRow(make_key_lbl("Volume ID:", p1), v1_id_lbl_);
  f1->addRow(make_key_lbl("Name:", p1), v1_name_edit_);
  f1->addRow(make_key_lbl("Material:", p1), mat1_row);
  f1->addRow(v1_dagmc_tag_key_, v1_mat_valid_);
  f1->addRow(make_key_lbl("Volume (cm³):", p1), v1_vol_lbl_);
  f1->addRow(make_key_lbl("Size (XYZ):", p1), v1_bbox_lbl_);
  f1->addRow(make_key_lbl("Surfaces:", p1), v1_surfs_lbl_);
  f1->addRow(v1_mesh_key_, mesh1_row);
  stack_->addWidget(p1);

  // Page 2: Multi-Volume
  auto* p2 = new QWidget(stack_);
  auto* f2 = make_inspector_form(p2);
  vm_count_lbl_ = make_val_lbl("0 volumes", p2);
  vm_vol_lbl_ = make_val_lbl("—", p2);
  vm_surfs_lbl_ = make_val_lbl("—", p2);
  auto* matm_row = new QHBoxLayout();
  vm_mat_combo_ = new QComboBox(p2);
  vm_mat_combo_->setEditable(true);
  auto* vm_apply = new QPushButton("Assign All", p2);
  matm_row->addWidget(vm_mat_combo_, 1);
  matm_row->addWidget(vm_apply);
  connect(vm_apply, &QPushButton::clicked, this, [this] {
    const QString m = vm_mat_combo_->currentText().trimmed();
    const bool len_ok = (mode_ == WorkbenchMode::Fem) || (m.toUtf8().size() <= 27);
    if (!current_ids_.empty() && !m.isEmpty() && len_ok) {
      emit material_assign_requested(current_ids_, m);
    }
  });
  auto* meshm_row = new QHBoxLayout();
  vm_min_sb_ = new QDoubleSpinBox(p2);
  init_sb(vm_min_sb_, "min:");
  vm_max_sb_ = new QDoubleSpinBox(p2);
  init_sb(vm_max_sb_, "max:");
  auto* vm_mesh_btn = new QPushButton("Set All", p2);
  meshm_row->addWidget(vm_min_sb_, 1);
  meshm_row->addWidget(vm_max_sb_, 1);
  meshm_row->addWidget(vm_mesh_btn);
  connect(vm_mesh_btn, &QPushButton::clicked, this, [this] {
    if (!current_ids_.empty()) {
      emit local_mesh_size_requested(current_ids_, vm_min_sb_->value(), vm_max_sb_->value());
    }
  });
  vm_mesh_key_ = make_key_lbl("Facet Override:", p2);
  f2->addRow(make_key_lbl("Selected:", p2), vm_count_lbl_);
  f2->addRow(make_key_lbl("Bulk Material:", p2), matm_row);
  f2->addRow(make_key_lbl("Total Volume:", p2), vm_vol_lbl_);
  f2->addRow(make_key_lbl("Adj Surfaces:", p2), vm_surfs_lbl_);
  f2->addRow(vm_mesh_key_, meshm_row);
  stack_->addWidget(p2);

  // Page 3: Surface
  auto* p3 = new QWidget(stack_);
  auto* f3 = make_inspector_form(p3);
  sf_id_lbl_ = make_val_lbl("—", p3);
  sf_area_lbl_ = make_val_lbl("—", p3);
  sf_bc_combo_ = new QComboBox(p3);
  sf_bc_combo_->addItems({"none", "reflecting", "vacuum", "white"});
  connect(sf_bc_combo_, &QComboBox::textActivated, this, [this](const QString& t) {
    if (current_surface_id_ != 0) {
      emit surface_bc_assign_requested(current_surface_id_, t == "none" ? "" : t);
    }
  });
  sf_fem_bc_lbl_ = new QLabel("none", p3);
  sf_fem_bc_lbl_->setVisible(false);
  auto* bc_row = new QHBoxLayout();
  bc_row->setContentsMargins(0, 0, 0, 0);
  bc_row->addWidget(sf_bc_combo_);
  bc_row->addWidget(sf_fem_bc_lbl_);
  auto* link_row = new QHBoxLayout();
  sf_fwd_btn_ = new QPushButton("Fwd: —", p3);
  sf_rev_btn_ = new QPushButton("Rev: —", p3);
  link_row->addWidget(sf_fwd_btn_);
  link_row->addWidget(sf_rev_btn_);
  connect(sf_fwd_btn_, &QPushButton::clicked, this, [this] {
    if (current_fwd_vol_ != 0) emit jump_to_volume_requested(current_fwd_vol_);
  });
  connect(sf_rev_btn_, &QPushButton::clicked, this, [this] {
    if (current_rev_vol_ != 0) emit jump_to_volume_requested(current_rev_vol_);
  });
  auto* meshs_row = new QHBoxLayout();
  meshs_row->setSpacing(3);
  sf_min_sb_ = new QDoubleSpinBox(p3);
  init_sb(sf_min_sb_, "min:");
  sf_max_sb_ = new QDoubleSpinBox(p3);
  init_sb(sf_max_sb_, "max:");
  auto* sf_mesh_btn = new QPushButton("Set", p3);
  sf_mesh_btn->setMinimumWidth(36);
  meshs_row->addWidget(sf_min_sb_, 1);
  meshs_row->addWidget(sf_max_sb_, 1);
  meshs_row->addWidget(sf_mesh_btn);
  connect(sf_mesh_btn, &QPushButton::clicked, this, [this] {
    if (current_surface_id_ != 0) {
      emit surface_mesh_size_requested(current_surface_id_, sf_min_sb_->value(),
                                       sf_max_sb_->value());
    }
  });
  sf_bc_key_ = make_key_lbl("Boundary Cond:", p3);
  sf_mesh_key_ = make_key_lbl("Facet Override:", p3);
  f3->addRow(make_key_lbl("Surface ID:", p3), sf_id_lbl_);
  f3->addRow(sf_bc_key_, bc_row);
  f3->addRow(make_key_lbl("Area (cm²):", p3), sf_area_lbl_);
  f3->addRow(make_key_lbl("Parent Vols:", p3), link_row);
  f3->addRow(sf_mesh_key_, meshs_row);
  stack_->addWidget(p3);
  setup_edge_page();

  set_known_materials({"steel", "water", "uo2", "zircaloy", "graphite",
                       "copper", "tungsten", "vacuum"});
}

void PropertiesPanel::set_known_materials(const QStringList& materials) {
  for (QComboBox* cb : {v1_mat_combo_, vm_mat_combo_}) {
    if (!cb) continue;
    const QString cur = cb->currentText();
    cb->blockSignals(true);
    cb->clear();
    cb->addItems(materials);
    cb->setEditText(cur);
    cb->blockSignals(false);
  }
}

void PropertiesPanel::set_workbench(WorkbenchMode mode) {
  mode_ = mode;
  const bool is_fem = (mode_ == WorkbenchMode::Fem);
  sum_units_lbl_->setText(is_fem ? "cm (FEM)" : "cm (DAGMC)");
  sum_row3_key_->setText(is_fem ? "Tetrahedra:" : "Triangles:");
  sum_row4_key_->setText(is_fem ? "Blocks / Sidesets:" : "Unassigned Mats:");
  sum_row5_key_->setText(is_fem ? "Sizing / Nodesets:" : "Mesh Overrides:");
  v1_dagmc_tag_key_->setVisible(!is_fem);
  v1_mat_valid_->setVisible(!is_fem);
  v1_mesh_key_->setText(is_fem ? "Mesh Sizing:" : "Facet Override:");
  vm_mesh_key_->setText(is_fem ? "Mesh Sizing:" : "Facet Override:");
  sf_bc_key_->setText(is_fem ? "Assigned Set:" : "Boundary Cond:");
  sf_mesh_key_->setText(is_fem ? "Mesh Sizing:" : "Facet Override:");
  if (sf_bc_combo_) sf_bc_combo_->setVisible(!is_fem);
  if (sf_fem_bc_lbl_) sf_fem_bc_lbl_->setVisible(is_fem);
  if (stack_->currentIndex() == 0) {
    title_lbl_->setText(is_fem ? "Inspector — FEM Summary" : "Inspector — Project Summary");
  }
  set_project_summary(last_snap_);
}

void PropertiesPanel::set_project_summary(const ProjectSnapshot& snap) {
  last_snap_ = snap;
  if (sum_units_lbl_) {
    const bool is_fem = (mode_ == WorkbenchMode::Fem);
    if ((snap.has_geometry || snap.has_facets) && std::abs(snap.unit_scale - 1.0) > 1e-9) {
      sum_units_lbl_->setText(
          QString("cm (from %1, ×%2)")
              .arg(QString::fromStdString(snap.source_unit_name))
              .arg(snap.unit_scale, 0, 'g', 4));
    } else {
      sum_units_lbl_->setText(is_fem ? "cm (FEM)" : "cm (DAGMC)");
    }
  }
  if (current_surface_id_ != 0 && stack_ && stack_->currentIndex() == 3) {
    for (const auto& s : snap.surfaces) {
      if (s.id == current_surface_id_) {
        set_surface_selection(s, snap.surf_mesh_sizes);
        break;
      }
    }
  }
  if (current_edge_id_ != 0 && stack_ && stack_->currentIndex() == 4) {
    const api::CurveSummary* hit_c = nullptr;
    for (const auto& c : snap.curves) if (c.id == current_edge_id_) { hit_c = &c; break; }
    set_edge_selection(current_edge_id_, hit_c, snap.curve_mesh_sizes);
  }
  sum_vols_lbl_->setText(QString::number(snap.volumes.size()));
  sum_surfs_lbl_->setText(QString::number(snap.surfaces.size()));
  if (mode_ == WorkbenchMode::Fem) {
    if (snap.tet_count > 0 || snap.triangle_count == 0) {
      sum_tris_lbl_->setText(QString::number(snap.tet_count));
    } else {
      sum_tris_lbl_->setText(QString("0 (%1 tris)").arg(snap.triangle_count));
    }
    const std::size_t blk_cnt =
        !snap.fem_blocks.empty() ? snap.fem_blocks.size() : snap.volumes.size();
    sum_unassigned_lbl_->setText(
        QString("%1 / %2").arg(blk_cnt).arg(snap.sidesets.size()));
    const std::size_t sizing_cnt = snap.vol_mesh_sizes.size() +
                                   snap.surf_mesh_sizes.size() +
                                   snap.curve_mesh_sizes.size();
    sum_overrides_lbl_->setText(
        QString("%1 / %2").arg(sizing_cnt).arg(snap.nodesets.size()));
    return;
  }
  sum_tris_lbl_->setText(QString::number(snap.triangle_count));
  std::size_t un = 0;
  for (const auto& v : snap.volumes) {
    if (v.material.empty()) ++un;
  }
  sum_unassigned_lbl_->setText(QString::number(un));
  sum_overrides_lbl_->setText(
      QString::number(snap.vol_mesh_sizes.size() + snap.surf_mesh_sizes.size() +
                      snap.curve_mesh_sizes.size()));
}

void PropertiesPanel::set_surface_selection(
    const api::SurfaceSummary& surf,
    const std::map<std::uint32_t, api::MeshSizeOverride>& surf_overrides) {
  current_ids_.clear();
  current_edge_id_ = 0;
  current_surface_id_ = surf.id;
  current_fwd_vol_ = surf.fwd_vol;
  current_rev_vol_ = surf.rev_vol;
  title_lbl_->setText(QString("Inspector — Surface #%1").arg(surf.id));
  sf_id_lbl_->setText(QString("#%1").arg(surf.id));
  sf_area_lbl_->setText(QString::number(surf.area, 'g', 6));
  sf_bc_combo_->blockSignals(true);
  sf_bc_combo_->setCurrentText(surf.bc.empty() ? "none" : QString::fromStdString(surf.bc));
  sf_bc_combo_->blockSignals(false);
  QStringList fem_sets;
  for (const auto& ss : last_snap_.sidesets) {
    if (std::find(ss.surface_ids.begin(), ss.surface_ids.end(), surf.id) !=
        ss.surface_ids.end()) {
      const QString sname = ss.name.empty() ? QString("SideSet %1").arg(ss.id)
                                            : QString::fromStdString(ss.name);
      fem_sets.append("Side Set: " + sname);
    }
  }
  for (const auto& ns : last_snap_.nodesets) {
    if (std::find(ns.surface_ids.begin(), ns.surface_ids.end(), surf.id) !=
        ns.surface_ids.end()) {
      const QString nname = ns.name.empty() ? QString("NodeSet %1").arg(ns.id)
                                            : QString::fromStdString(ns.name);
      fem_sets.append("Node Set: " + nname);
    }
  }
  if (sf_fem_bc_lbl_) {
    sf_fem_bc_lbl_->setText(fem_sets.isEmpty() ? "none" : fem_sets.join(" / "));
  }
  sf_fwd_btn_->setText(surf.fwd_vol ? QString("Fwd Vol #%1").arg(surf.fwd_vol) : "Fwd: none");
  sf_fwd_btn_->setEnabled(surf.fwd_vol != 0);
  sf_rev_btn_->setText(surf.rev_vol ? QString("Rev Vol #%1").arg(surf.rev_vol) : "Rev: none");
  sf_rev_btn_->setEnabled(surf.rev_vol != 0);
  if (auto it = surf_overrides.find(surf.id); it != surf_overrides.end()) {
    sf_min_sb_->setValue(it->second.min_size);
    sf_max_sb_->setValue(it->second.max_size);
  } else {
    sf_min_sb_->setValue(0.0);
    sf_max_sb_->setValue(0.0);
  }
  stack_->setCurrentIndex(3);
}

void PropertiesPanel::set_selection(
    const std::vector<api::VolumeSummary>& selected_volumes,
    std::size_t adjacent_surfaces,
    const std::map<std::uint32_t, api::MeshSizeOverride>& overrides) {
  current_surface_id_ = 0;
  current_edge_id_ = 0;
  current_ids_.clear();
  for (const auto& v : selected_volumes) current_ids_.push_back(v.id);

  if (selected_volumes.empty()) {
    title_lbl_->setText(mode_ == WorkbenchMode::Fem ? "Inspector — FEM Summary"
                                                    : "Inspector — Project Summary");
    stack_->setCurrentIndex(0);
    return;
  }

  if (selected_volumes.size() == 1) {
    const auto& v = selected_volumes.front();
    title_lbl_->setText("Inspector — Volume #" + QString::number(v.id));
    v1_id_lbl_->setText(QString("#%1").arg(v.id));
    v1_name_edit_->setText(QString::fromStdString(v.name));
    v1_mat_combo_->setEditText(QString::fromStdString(v.material));
    update_valid_badge(v1_mat_valid_, v1_mat_combo_->currentText());
    v1_vol_lbl_->setText(QString::number(v.volume, 'g', 6));
    if (!v.bbox.empty()) {
      const Vec3 ext = v.bbox.hi - v.bbox.lo;
      v1_bbox_lbl_->setText(QString("%1 × %2 × %3")
                                .arg(ext.x, 0, 'g', 4)
                                .arg(ext.y, 0, 'g', 4)
                                .arg(ext.z, 0, 'g', 4));
    } else {
      v1_bbox_lbl_->setText("—");
    }
    v1_surfs_lbl_->setText(QString::number(adjacent_surfaces));
    if (auto it = overrides.find(v.id); it != overrides.end()) {
      v1_min_sb_->setValue(it->second.min_size);
      v1_max_sb_->setValue(it->second.max_size);
    } else {
      v1_min_sb_->setValue(0.0);
      v1_max_sb_->setValue(0.0);
    }
    stack_->setCurrentIndex(1);
    return;
  }

  double total_vol = 0.0;
  for (const auto& v : selected_volumes) total_vol += v.volume;
  title_lbl_->setText(
      QString("Inspector — %1 Volumes Selected").arg(selected_volumes.size()));
  vm_count_lbl_->setText(QString("%1 volumes").arg(selected_volumes.size()));
  vm_vol_lbl_->setText(QString::number(total_vol, 'g', 6) + " (sum)");
  vm_surfs_lbl_->setText(QString::number(adjacent_surfaces));
  vm_min_sb_->setValue(0.0);
  vm_max_sb_->setValue(0.0);
  stack_->setCurrentIndex(2);
}

}  // namespace meshx::gui
