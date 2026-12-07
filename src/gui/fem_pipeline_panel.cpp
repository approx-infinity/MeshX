// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/fem_pipeline_panel.hpp"

#include <algorithm>
#include <set>

#include <QAbstractSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QSizePolicy>
#include <QVBoxLayout>

namespace meshx::gui {
namespace {

void configure_compact_combo(QComboBox* cb) {
  cb->setMinimumWidth(0);
  cb->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  cb->setMinimumContentsLength(6);
  cb->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void configure_field_spin(QAbstractSpinBox* sb) {
  sb->setMinimumWidth(0);
  sb->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

QFormLayout* make_form_layout() {
  auto* f = new QFormLayout();
  f->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
  f->setSpacing(4);
  return f;
}

QDoubleSpinBox* make_size_spin(QWidget* p, double val, const char* special = nullptr) {
  auto* sb = new QDoubleSpinBox(p);
  configure_field_spin(sb);
  sb->setDecimals(5);
  sb->setRange(0.0, 1e5);
  if (special) sb->setSpecialValueText(special);
  sb->setValue(val);
  return sb;
}

QSpinBox* make_cap_spin(QWidget* p, int step, int val, const char* special) {
  auto* sb = new QSpinBox(p);
  configure_field_spin(sb);
  sb->setRange(0, 50000000);
  sb->setSingleStep(step);
  sb->setSpecialValueText(special);
  sb->setValue(val);
  return sb;
}

}  // namespace

FemPipelinePanel::FemPipelinePanel(QWidget* parent) : QWidget(parent) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);

  auto* scroll = new QScrollArea(this);
  scroll->setWidgetResizable(true);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

  auto* panel = new QWidget(scroll);
  auto* lay = new QVBoxLayout(panel);
  lay->setSizeConstraint(QLayout::SetMinimumSize);
  lay->setContentsMargins(5, 6, 5, 6);
  lay->setSpacing(6);

  // 1. Import
  cards_[0] = new CollapsibleCard("1.", "Import CAD / Exodus", false, panel);
  auto* btn_imp = new QPushButton("Import CAD or .exo...", cards_[0]);
  connect(btn_imp, &QPushButton::clicked, this, &FemPipelinePanel::import_requested);
  auto* uform = make_form_layout();
  source_unit_cb_ = new QComboBox(cards_[0]);
  configure_compact_combo(source_unit_cb_);
  source_unit_cb_->addItem("Auto (from file)", "");
  source_unit_cb_->addItem("cm (1:1 — Paramak / DAGMC)", "cm");
  source_unit_cb_->addItem("mm (×0.1 → cm)", "mm");
  source_unit_cb_->addItem("m (×100 → cm)", "m");
  source_unit_cb_->addItem("in (×2.54 → cm)", "in");
  source_unit_cb_->addItem("ft (×30.48 → cm)", "ft");
  connect(source_unit_cb_, &QComboBox::currentIndexChanged, this, [this] {
    emit source_unit_changed(source_unit_cb_->currentData().toString());
  });
  uform->addRow("Source Unit:", source_unit_cb_);
  file_unit_lbl_ = new QLabel("File unit: — (working: cm)", cards_[0]);
  file_unit_lbl_->setProperty("role", "muted");
  file_unit_lbl_->setWordWrap(true);
  cards_[0]->body_layout()->addWidget(btn_imp);
  cards_[0]->body_layout()->addLayout(uform);
  cards_[0]->body_layout()->addWidget(file_unit_lbl_);
  lay->addWidget(cards_[0]);

  // 2. Heal
  cards_[1] = new CollapsibleCard("2.", "Heal Geometry", true, panel);
  auto* heal_form = make_form_layout();
  heal_tol_sb_ = new QDoubleSpinBox(cards_[1]);
  configure_field_spin(heal_tol_sb_);
  heal_tol_sb_->setDecimals(7);
  heal_tol_sb_->setRange(1e-9, 1.0);
  heal_tol_sb_->setValue(1e-6);
  heal_form->addRow("Tolerance:", heal_tol_sb_);
  auto* btn_heal = new QPushButton("Heal Geometry", cards_[1]);
  connect(btn_heal, &QPushButton::clicked, this, [this] { emit heal_requested(heal_tol_sb_->value()); });
  cards_[1]->body_layout()->addLayout(heal_form);
  cards_[1]->body_layout()->addWidget(btn_heal);
  lay->addWidget(cards_[1]);

  // 3. Imprint & Interfaces
  cards_[2] = new CollapsibleCard("3.", "Imprint && Interfaces", true, panel);
  auto* imp_form = make_form_layout();
  overlap_cb_ = new QComboBox(cards_[2]);
  configure_compact_combo(overlap_cb_);
  overlap_cb_->addItems({"error", "ignore", "priority", "split"});
  interface_cb_ = new QComboBox(cards_[2]);
  configure_compact_combo(interface_cb_);
  interface_cb_->addItem("Conformal (Shared Nodes)", "conformal");
  interface_cb_->addItem("Split Contact Pairs", "split_contact");
  imp_form->addRow("Overlaps:", overlap_cb_);
  imp_form->addRow("Interfaces:", interface_cb_);
  auto* btn_imprint = new QPushButton("Imprint && Merge", cards_[2]);
  connect(btn_imprint, &QPushButton::clicked, this, [this] {
    emit imprint_requested(overlap_cb_->currentText(), interface_cb_->currentData().toString());
  });
  cards_[2]->body_layout()->addLayout(imp_form);
  cards_[2]->body_layout()->addWidget(btn_imprint);
  lay->addWidget(cards_[2]);

  // 4. Blocks, Sidesets & Nodesets
  cards_[3] = new CollapsibleCard("4.", "Blocks, Sidesets && Nodesets", true, panel);
  auto* sets_hint = new QLabel("Configure blocks, sidesets & sizing fields in Explorer.", cards_[3]);
  sets_hint->setWordWrap(true);
  auto* btn_sync = new QPushButton("Sync Sets from CAD/BCs", cards_[3]);
  connect(btn_sync, &QPushButton::clicked, this, &FemPipelinePanel::sync_sets_requested);
  cards_[3]->body_layout()->addWidget(sets_hint);
  cards_[3]->body_layout()->addWidget(btn_sync);
  lay->addWidget(cards_[3]);

  // 5. 3D Volume Meshing
  cards_[4] = new CollapsibleCard("5.", "3D Volume Meshing", false, panel);
  auto* mform = make_form_layout();
  order_cb_ = new QComboBox(cards_[4]);
  configure_compact_combo(order_cb_);
  order_cb_->setObjectName("femOrderCombo");
  order_cb_->addItem("Linear TET4 (Order 1)", 1);
  order_cb_->addItem("TET10 (Curved CAD)", 2);
  order_cb_->addItem("TET10 (Fast Straight)", 3);
  order_cb_->setToolTip(
      "TET10 (Curved CAD) projects mid-edge nodes onto CAD faces (exact geometry, slow on large NURBS shells).\n"
      "TET10 (Fast Straight) promotes optimized TET4 to TET10 (~15x faster, full P2 shape functions).");
  mesher_cb_ = new QComboBox(cards_[4]);
  configure_compact_combo(mesher_cb_);
  mesher_cb_->addItem("Gmsh 3D", "gmsh");
  mesher_cb_->addItem("OCCT Surface Only", "occt");
  mesher_cb_->setToolTip("3D volume mesher backend (Gmsh HXT/Delaunay or OCCT surface only).");
  gmsh_algorithm_2d_cb_ = new QComboBox(cards_[4]);
  configure_compact_combo(gmsh_algorithm_2d_cb_);
  for (const auto& [lbl, id] : std::initializer_list<std::pair<const char*, int>>{
           {"Delaunay (5)", 5}, {"Frontal-Delaunay (6)", 6}, {"MeshAdapt (1)", 1}, {"Automatic (2)", 2}, {"BAMG (7)", 7}}) {
    gmsh_algorithm_2d_cb_->addItem(lbl, id);
  }
  gmsh_algorithm_2d_cb_->setToolTip("Gmsh 2D surface algorithm (Mesh.Algorithm). Try Frontal-Delaunay (6) on curved thin shells.");
  connect(gmsh_algorithm_2d_cb_, qOverload<int>(&QComboBox::currentIndexChanged),
          this, [this](int) { emit gmsh_algorithm_2d_changed(gmsh_algorithm_2d_cb_->currentData().toInt()); });
  gmsh_algorithm_3d_cb_ = new QComboBox(cards_[4]);
  configure_compact_combo(gmsh_algorithm_3d_cb_);
  gmsh_algorithm_3d_cb_->addItem("HXT", 10);
  gmsh_algorithm_3d_cb_->addItem("Delaunay", 1);
  gmsh_algorithm_3d_cb_->setToolTip("Gmsh 3D tetrahedral algorithm (Mesh.Algorithm3D).");
  connect(gmsh_algorithm_3d_cb_, qOverload<int>(&QComboBox::currentIndexChanged),
          this, [this](int) {
            emit gmsh_algorithm_3d_changed(gmsh_algorithm_3d_cb_->currentData().toInt());
          });
  gmsh_threads_sb_ = new QSpinBox(cards_[4]);
  configure_field_spin(gmsh_threads_sb_);
  gmsh_threads_sb_->setRange(1, 64);
  gmsh_threads_sb_->setValue(4);
  gmsh_threads_sb_->setToolTip("Number of Gmsh 3D meshing threads. More threads can use more memory.");
  connect(gmsh_threads_sb_, qOverload<int>(&QSpinBox::valueChanged),
          this, &FemPipelinePanel::gmsh_threads_changed);
  connect(mesher_cb_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
    const bool is_gmsh = mesher_cb_->currentData().toString() == "gmsh";
    gmsh_algorithm_2d_cb_->setEnabled(is_gmsh);
    gmsh_algorithm_3d_cb_->setEnabled(is_gmsh);
    gmsh_threads_sb_->setEnabled(is_gmsh);
  });
  min_size_sb_ = make_size_spin(cards_[4], 0.0);
  max_size_sb_ = make_size_spin(cards_[4], 0.0);
  curvature_cb_ = new QCheckBox("Curvature-adaptive sizing", cards_[4]);
  curvature_cb_->setChecked(true);
  gradation_sb_ = new QDoubleSpinBox(cards_[4]);
  configure_field_spin(gradation_sb_);
  gradation_sb_->setRange(0.0, 1.0);
  gradation_sb_->setSingleStep(0.1);
  gradation_sb_->setValue(1.0);
  optimize_cb_ = new QCheckBox("Optimize + Netgen smooth", cards_[4]);
  optimize_cb_->setChecked(true);

  mform->addRow("Element Order:", order_cb_);
  mform->addRow("Mesher:", mesher_cb_);
  mform->addRow("Gmsh 2D Algo:", gmsh_algorithm_2d_cb_);
  mform->addRow("Gmsh 3D Algo:", gmsh_algorithm_3d_cb_);
  mform->addRow("Gmsh threads:", gmsh_threads_sb_);
  mform->addRow("Min Size (0=auto):", min_size_sb_);
  mform->addRow("Max Size (0=auto):", max_size_sb_);
  mform->addRow("Boundary Extend:", gradation_sb_);
  auto* btn_mesh = new QPushButton("Generate 3D FEM Mesh", cards_[4]);
  btn_mesh->setProperty("primary", true);
  connect(btn_mesh, &QPushButton::clicked, this, &FemPipelinePanel::mesh_requested);
  cards_[4]->body_layout()->addLayout(mform);
  cards_[4]->body_layout()->addWidget(curvature_cb_);
  cards_[4]->body_layout()->addWidget(optimize_cb_);
  cards_[4]->body_layout()->addWidget(btn_mesh);
  lay->addWidget(cards_[4]);

  // 6. Global Quality Audit & Global Auto-Refine
  cards_[5] = new CollapsibleCard("6.", "Global Quality && Auto-Refine", false, panel);
  auto* qform = make_form_layout();
  min_sj_sb_ = new QDoubleSpinBox(cards_[5]);
  configure_field_spin(min_sj_sb_);
  min_sj_sb_->setRange(0.01, 0.90);
  min_sj_sb_->setSingleStep(0.05);
  min_sj_sb_->setValue(0.15);
  max_iters_sb_ = new QSpinBox(cards_[5]);
  configure_field_spin(max_iters_sb_);
  max_iters_sb_->setRange(1, 10);
  max_iters_sb_->setValue(4);
  max_elements_sb_ = make_cap_spin(cards_[5], 50000, 2000000, "Unlimited");
  cur_elems_lbl_ = new QLabel("0 tets", cards_[5]);
  qform->addRow("Min Jacobian:", min_sj_sb_);
  qform->addRow("Max Iters:", max_iters_sb_);
  qform->addRow("Max Elements:", max_elements_sb_);
  qform->addRow("Current Tets:", cur_elems_lbl_);

  auto* qbtns = new QHBoxLayout();
  auto* btn_check = new QPushButton("Check Quality", cards_[5]);
  auto* btn_refine = new QPushButton("Global Auto-Refine", cards_[5]);
  btn_refine->setToolTip("Globally adapt the entire mesh within the Max Elements budget.");
  connect(btn_check, &QPushButton::clicked, this, &FemPipelinePanel::verify_requested);
  connect(btn_refine, &QPushButton::clicked, this, &FemPipelinePanel::auto_refine_requested);
  qbtns->addWidget(btn_check);
  qbtns->addWidget(btn_refine);

  quality_lbl_ = new QLabel("Not yet audited.", cards_[5]);
  quality_lbl_->setWordWrap(true);
  btn_zoom_worst_ = new QPushButton("Zoom to Worst Tet", cards_[5]);
  btn_zoom_worst_->setEnabled(false);
  connect(btn_zoom_worst_, &QPushButton::clicked, this, [this] {
    if (has_worst_) emit zoom_worst_requested(worst_pt_);
  });

  cards_[5]->body_layout()->addLayout(qform);
  cards_[5]->body_layout()->addLayout(qbtns);
  cards_[5]->body_layout()->addWidget(quality_lbl_);
  cards_[5]->body_layout()->addWidget(btn_zoom_worst_);
  lay->addWidget(cards_[5]);

  // 7. Local Auto-Refine (Entity Overrides OR Partial 3D Region)
  cards_[6] = new CollapsibleCard("7.", "Local Auto-Refine", false, panel);
  local_mode_cb_ = new QComboBox(cards_[6]);
  configure_compact_combo(local_mode_cb_);
  local_mode_cb_->addItem("Whole Volume / Surface");
  local_mode_cb_->addItem("Partial Region (Zone / Paint / Lasso)");
  local_ent_page_ = new QWidget(cards_[6]);
  auto* ent_page = local_ent_page_;
  auto* lform = make_form_layout();
  auto* lt_row = new QHBoxLayout();
  lt_row->setSpacing(4);
  local_kind_cb_ = new QComboBox(ent_page);
  configure_compact_combo(local_kind_cb_);
  local_kind_cb_->addItems({"Volume", "Surface"});
  local_ids_ed_ = new QLineEdit(ent_page);
  local_ids_ed_->setMinimumWidth(0);
  local_ids_ed_->setPlaceholderText("IDs: 1, 2");
  local_ids_ed_->setToolTip("Comma or space separated Volume or Surface IDs.");
  lt_row->addWidget(local_kind_cb_, 1);
  lt_row->addWidget(local_ids_ed_, 1);

  local_min_size_sb_ = make_size_spin(ent_page, 0.0, "Auto");
  local_max_size_sb_ = make_size_spin(ent_page, 0.5, "Auto");
  local_max_elems_sb_ = make_cap_spin(ent_page, 5000, 0, "Auto");

  lform->addRow("Target:", lt_row);
  lform->addRow("Min Size:", local_min_size_sb_);
  lform->addRow("Max Size:", local_max_size_sb_);
  lform->addRow("Max Elements:", local_max_elems_sb_);
  local_cur_elems_lbl_ = new QLabel("—", ent_page);
  lform->addRow("Current Elems:", local_cur_elems_lbl_);
  connect(local_kind_cb_, qOverload<int>(&QComboBox::currentIndexChanged),
          this, [this](int) { refresh_local_element_count(); });
  connect(local_ids_ed_, &QLineEdit::textChanged,
          this, [this](const QString&) { refresh_local_element_count(); });

  local_status_lbl_ = new QLabel("Select Volume/Surface or enter IDs.", ent_page);
  local_status_lbl_->setProperty("role", "muted");
  local_status_lbl_->setWordWrap(true);

  auto* lbtns = new QHBoxLayout();
  auto* btn_set_local = new QPushButton("Set Target", ent_page);
  btn_set_local->setMinimumWidth(0);
  auto* btn_clr_local = new QPushButton("Clear", ent_page);
  btn_clr_local->setMinimumWidth(0);
  connect(btn_set_local, &QPushButton::clicked, this, [this] {
    const auto in = local_target_input();
    emit local_target_apply_requested(in.kind, in.ids, in.min_size, in.max_size, in.max_elements);
  });
  connect(btn_clr_local, &QPushButton::clicked, this, &FemPipelinePanel::local_clear_requested);
  lbtns->addWidget(btn_set_local, 2);
  lbtns->addWidget(btn_clr_local, 1);

  auto* ent_lay = new QVBoxLayout(ent_page);
  ent_lay->setContentsMargins(0, 0, 0, 0);
  ent_lay->setSpacing(4);
  ent_lay->addLayout(lform);
  ent_lay->addWidget(local_status_lbl_);
  ent_lay->addLayout(lbtns);

  region_widget_ = new FemLocalRegionWidget(cards_[6]);
  region_widget_->setVisible(false);
  connect(local_mode_cb_, qOverload<int>(&QComboBox::currentIndexChanged), this,
          [this](int idx) {
            if (local_ent_page_) local_ent_page_->setVisible(idx == 0);
            if (region_widget_) region_widget_->setVisible(idx == 1);
            if (cards_[6]) {
              if (auto* bl = cards_[6]->body_widget()->layout()) bl->invalidate();
              if (auto* ol = cards_[6]->layout()) { ol->invalidate(); ol->activate(); }
              cards_[6]->updateGeometry();
              cards_[6]->adjustSize();
            }
          });

  btn_local_refine_ = new QPushButton("Local Auto-Refine", cards_[6]);
  btn_local_refine_->setMinimumWidth(0);
  btn_local_refine_->setToolTip(
      "Refine only newly modified/targeted volumes, surfaces, or partial regions.");
  connect(btn_local_refine_, &QPushButton::clicked, this, &FemPipelinePanel::local_refine_requested);

  cards_[6]->body_layout()->addWidget(local_mode_cb_);
  cards_[6]->body_layout()->addWidget(local_ent_page_);
  cards_[6]->body_layout()->addWidget(region_widget_);
  cards_[6]->body_layout()->addWidget(btn_local_refine_);
  lay->addWidget(cards_[6]);

  // 8. Export (.exo / .msh / .vtu)
  cards_[7] = new CollapsibleCard("8.", "Export Exodus II && FEM", false, panel);
  auto* btn_exo = new QPushButton("Export Exodus (.exo)", cards_[7]);
  btn_exo->setProperty("primary", true);
  connect(btn_exo, &QPushButton::clicked, this, &FemPipelinePanel::export_exodus_requested);
  auto* row_ex = new QHBoxLayout();
  auto* btn_vtu = new QPushButton("Export .vtu", cards_[7]);
  auto* btn_msh = new QPushButton("Export .msh", cards_[7]);
  connect(btn_vtu, &QPushButton::clicked, this, &FemPipelinePanel::export_vtu_requested);
  connect(btn_msh, &QPushButton::clicked, this, &FemPipelinePanel::export_msh_requested);
  row_ex->addWidget(btn_vtu);
  row_ex->addWidget(btn_msh);
  cards_[7]->body_layout()->addWidget(btn_exo);
  cards_[7]->body_layout()->addLayout(row_ex);
  lay->addWidget(cards_[7]);

  lay->addStretch();
  scroll->setWidget(panel);
  outer->addWidget(scroll);
}

api::FemMeshSpec FemPipelinePanel::current_mesh_spec() const {
  api::FemMeshSpec s;
  const int ord_mode = order_cb_->currentData().toInt();
  s.element_order = (ord_mode >= 2) ? 2 : 1;
  s.fast_order2 = (ord_mode == 3);
  s.mesher = mesher_cb_->currentData().toString().toStdString();
  s.gmsh_threads = gmsh_threads_sb_->value();
  s.gmsh_algorithm_2d = gmsh_algorithm_2d_cb_->currentData().toInt();
  s.gmsh_algorithm_3d = gmsh_algorithm_3d_cb_->currentData().toInt();
  s.min_mesh_size = min_size_sb_->value();
  s.max_mesh_size = max_size_sb_->value();
  s.curvature_sizing = curvature_cb_->isChecked();
  s.size_gradation = gradation_sb_->value();
  s.optimize_mesh = optimize_cb_->isChecked();
  s.interface_mode = interface_cb_->currentData().toString().toStdString();
  return s;
}

api::FemAutoRefineSpec FemPipelinePanel::current_refine_spec() const {
  api::FemAutoRefineSpec a;
  a.mesh = current_mesh_spec();
  a.max_iters = max_iters_sb_->value();
  a.min_scaled_jacobian = min_sj_sb_->value();
  a.max_total_elements = static_cast<std::size_t>(max_elements_sb_->value());
  return a;
}

void FemPipelinePanel::set_total_elements(std::size_t total_tets, std::size_t pending_local) {
  if (cur_elems_lbl_) {
    cur_elems_lbl_->setText(QString("%L1 tets").arg(static_cast<qulonglong>(total_tets)));
  }
  if (btn_local_refine_) {
    btn_local_refine_->setText(
        pending_local > 0
            ? QString("Local Auto-Refine (%1 Pending)").arg(pending_local)
            : QString("Local Auto-Refine"));
  }
}

double FemPipelinePanel::heal_tolerance() const { return heal_tol_sb_->value(); }

void FemPipelinePanel::set_gmsh_threads(int threads) {
  gmsh_threads_sb_->blockSignals(true); gmsh_threads_sb_->setValue(std::clamp(threads, 1, 64)); gmsh_threads_sb_->blockSignals(false);
}

void FemPipelinePanel::set_gmsh_algorithm_2d(int algorithm) {
  const int index = gmsh_algorithm_2d_cb_->findData(algorithm);
  if (index >= 0) { gmsh_algorithm_2d_cb_->blockSignals(true); gmsh_algorithm_2d_cb_->setCurrentIndex(index); gmsh_algorithm_2d_cb_->blockSignals(false); }
}

void FemPipelinePanel::set_gmsh_algorithm_3d(int algorithm) {
  const int index = gmsh_algorithm_3d_cb_->findData(algorithm);
  if (index >= 0) { gmsh_algorithm_3d_cb_->blockSignals(true); gmsh_algorithm_3d_cb_->setCurrentIndex(index); gmsh_algorithm_3d_cb_->blockSignals(false); }
}
std::string FemPipelinePanel::overlap_policy() const { return overlap_cb_->currentText().toStdString(); }
std::string FemPipelinePanel::interface_mode() const { return interface_cb_->currentData().toString().toStdString(); }

void FemPipelinePanel::set_quality_summary(const api::FemQualitySummary& s,
                                           bool has_worst,
                                           Vec3 worst_centroid) {
  has_worst_ = has_worst;
  worst_pt_ = worst_centroid;
  btn_zoom_worst_->setEnabled(has_worst);
  quality_lbl_->setText(
      QString("Status: %1 | Order: TET%2\nBlocks: %3 | Tets: %4\n"
              "Scaled Jacobian min/avg: %5 / %6\nMax Aspect Ratio: %7 | Min Dihedral: %8 deg\n"
              "Inverted: %9 | Poor: %10 | Boundary Mismatches: %11")
          .arg(s.passed ? "PASSED" : "FAILED").arg(s.elem_order == 2 ? 10 : 4)
          .arg(s.total_blocks).arg(s.total_tets)
          .arg(s.min_scaled_jacobian, 0, 'f', 3).arg(s.avg_scaled_jacobian, 0, 'f', 3)
          .arg(s.max_aspect_ratio, 0, 'f', 2).arg(s.min_dihedral_deg, 0, 'f', 1)
          .arg(s.inverted_tets).arg(s.poor_tets).arg(s.boundary_mismatches));
}

void FemPipelinePanel::set_unit_status(const QString& override_unit,
                                       const QString& detected_unit,
                                       double scale,
                                       bool has_loaded) {
  if (source_unit_cb_) {
    const int idx = source_unit_cb_->findData(override_unit);
    if (idx >= 0 && source_unit_cb_->currentIndex() != idx) {
      source_unit_cb_->blockSignals(true);
      source_unit_cb_->setCurrentIndex(idx);
      source_unit_cb_->blockSignals(false);
    }
  }
  if (!file_unit_lbl_) return;
  if (!has_loaded) {
    file_unit_lbl_->setText("File unit: — (working: cm)");
  } else {
    file_unit_lbl_->setText(
        QString("File unit: %1 → cm (×%2)").arg(detected_unit).arg(scale, 0, 'g', 4));
  }
}

}  // namespace meshx::gui
