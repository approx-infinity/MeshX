// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/main_window.hpp"

#include <QButtonGroup>
#include <QDockWidget>
#include <QFormLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QVBoxLayout>

#include "meshx/gui/command_exec.hpp"

namespace meshx::gui {

void MainWindow::setup_docks() {
  // Left Dock: Clean EXPLORER (Volumes | Materials & BCs)
  tree_dock_ = new QDockWidget("EXPLORER", this);
  tree_dock_->setObjectName("ModelTreeDock");
  tree_dock_->setMinimumWidth(200);
  tree_dock_->setTitleBarWidget(new DockTitleBar("EXPLORER", tree_dock_));
  explorer_tabs_ = new QTabWidget(tree_dock_);
  auto* tree_panel = new QWidget(explorer_tabs_);
  auto* tree_lay = new QVBoxLayout(tree_panel);
  tree_lay->setContentsMargins(6, 6, 6, 6);
  tree_lay->setSpacing(6);

  tree_filter_ = new QLineEdit(tree_panel);
  tree_filter_->setPlaceholderText("Search volumes, IDs, or materials (Ctrl+F)...");
  tree_filter_->setClearButtonEnabled(true);
  for (auto* cb : tree_filter_->findChildren<QToolButton*>()) {
    cb->setAccessibleName("Clear search"); cb->setToolTip("Clear search");
  }

  auto* pill_row = new QHBoxLayout();
  pill_row->setContentsMargins(0, 0, 0, 0);
  pill_row->setSpacing(4);
  auto* filter_grp = new QButtonGroup(tree_panel);
  filter_grp->setExclusive(true);
  const char* pill_names[4] = {"All", "Unassigned", "Issues", "Hidden"};
  for (int i = 0; i < 4; ++i) {
    auto* b = new QToolButton(tree_panel);
    b->setText(pill_names[i]);
    b->setCheckable(true);
    b->setChecked(i == 0);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    filter_grp->addButton(b, i);
    pill_row->addWidget(b);
  }

  tree_model_ = new ProjectTreeModel(this);
  tree_proxy_ = new ProjectTreeFilterProxy(this);
  tree_proxy_->setSourceModel(tree_model_);

  connect(tree_filter_, &QLineEdit::textChanged, tree_proxy_, &ProjectTreeFilterProxy::set_search_text);
  connect(filter_grp, &QButtonGroup::idClicked, tree_proxy_, &ProjectTreeFilterProxy::set_pill_mode);

  volume_tree_ = new QTreeView(tree_panel);
  volume_tree_->setObjectName("VolumeTreeView");
  volume_tree_->setModel(tree_proxy_);
  volume_tree_->setUniformRowHeights(true);
  volume_tree_->setAlternatingRowColors(true);
  volume_tree_->setIndentation(14);
  volume_tree_->setAllColumnsShowFocus(true);
  volume_tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  volume_tree_->setSelectionBehavior(QAbstractItemView::SelectRows);
  volume_tree_->setItemDelegateForColumn(2, new MaterialComboDelegate(tree_model_, volume_tree_));
  volume_tree_->setContextMenuPolicy(Qt::CustomContextMenu);
  auto* hdr = volume_tree_->header();
  hdr->setStretchLastSection(false);
  hdr->setMinimumSectionSize(38);
  hdr->setSectionResizeMode(0, QHeaderView::Stretch);
  hdr->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  hdr->setSectionResizeMode(2, QHeaderView::ResizeToContents);

  connect(volume_tree_->selectionModel(), &QItemSelectionModel::selectionChanged,
          this, [this](const QItemSelection&, const QItemSelection&) {
            const auto rows = volume_tree_->selectionModel()->selectedRows(0);
            if (rows.size() == 1 &&
                rows.first().data(KindRole).toInt() == static_cast<int>(TreeItemKind::Surface)) {
              app_state_.select_surface(rows.first().data(EntityIdRole).toUInt());
              return;
            }
            std::set<std::uint32_t> sel;
            for (const QModelIndex& idx : rows) {
              if (idx.data(KindRole).toInt() == static_cast<int>(TreeItemKind::Volume)) {
                sel.insert(idx.data(EntityIdRole).toUInt());
              }
            }
            app_state_.select_volumes(sel);
          });
  connect(tree_model_, &ProjectTreeModel::volume_visibility_toggled, this,
          [this](std::uint32_t vid, bool vis) {
            auto hidden = app_state_.selection().hidden;
            if (vis) hidden.erase(vid); else hidden.insert(vid);
            app_state_.set_hidden(hidden);
          });
  connect(tree_model_, &ProjectTreeModel::volume_material_edited, this,
          [this](std::uint32_t vid, const QString& mat) {
            execute_command(QString("material id %1 %2").arg(vid).arg(quote_command_arg(mat)), false);
          });
  connect(tree_model_, &ProjectTreeModel::surface_bc_edited, this,
          [this](std::uint32_t sid, const QString& bc) {
            if (worker_) return;
            project_.set_surface_bc({sid}, bc.toStdString());
            on_settings_changed(pipeline_state_, StepId::Materials);
            mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
          });
  connect(volume_tree_, &QTreeView::customContextMenuRequested, this, [this](const QPoint& pos) {
    QMenu menu(this);
    menu.addAction("Fit View (F)", this, [this] { execute_command("fit", false); });
    menu.addAction("Isolate Selected (I)", this, [this] { execute_command("isolate", false); });
    menu.addAction("Hide Selected (H)", this, [this] { execute_command("hide", false); });
    menu.addAction("Show All (Shift+H)", this, [this] { execute_command("show all", false); });
    menu.addSeparator();
    menu.addAction("Delete Selected (Del)", this, &MainWindow::on_delete_selected_volumes);
    menu.exec(volume_tree_->viewport()->mapToGlobal(pos));
  });

  tree_lay->addWidget(tree_filter_);
  tree_lay->addLayout(pill_row);
  tree_lay->addWidget(volume_tree_);
  explorer_tabs_->addTab(tree_panel, "Volumes");

  materials_panel_ = new MaterialsPanel(explorer_tabs_);
  connect(materials_panel_, &MaterialsPanel::material_selected_volumes_requested, this,
          [this](const QString& mat) {
            if (worker_) return;
            const auto& sel = app_state_.selection().volumes;
            if (sel.empty()) { command_dock_->log_error("Select one or more volumes first."); return; }
            std::vector<std::uint32_t> ids(sel.begin(), sel.end());
            project_.assign_material(ids, mat.toStdString(), true);
            on_settings_changed(pipeline_state_, StepId::Materials);
            mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
            update_properties_panel(sel);
            command_dock_->echo_command("material selected " + quote_command_arg(mat));
          });
  connect(materials_panel_, &MaterialsPanel::material_glob_requested, this,
          [this](const QString& glob, const QString& mat) {
            execute_command("material " + quote_command_arg(glob) + " " + quote_command_arg(mat), false);
          });
  connect(materials_panel_, &MaterialsPanel::auto_assign_cad_names_requested, this, [this] {
    if (worker_) return;
    const std::size_t n = project_.assign_from_cad_names();
    on_settings_changed(pipeline_state_, StepId::Materials);
    mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
    command_dock_->log_info(QString("Auto-assigned materials from CAD names to %1 volume(s).").arg(n));
  });
  connect(materials_panel_, &MaterialsPanel::auto_assign_rules_applied, this,
          [this](const std::map<std::uint32_t, std::string>& assignments) {
            if (worker_) return;
            for (const auto& [vid, mat] : assignments) project_.assign_material({vid}, mat, true);
            on_settings_changed(pipeline_state_, StepId::Materials);
            mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
            command_dock_->log_info(QString("Applied Auto-Assign Rules to %1 volume(s).").arg(assignments.size()));
          });
  connect(materials_panel_, &MaterialsPanel::material_color_changed, this,
          [this](const QString&, const QColor&) {
            tree_model_->set_material_colors(materials_panel_->material_colors());
          });
  connect(materials_panel_, &MaterialsPanel::select_volumes_requested, &app_state_, &AppState::select_volumes);
  connect(materials_panel_, &MaterialsPanel::assign_plane_bc_requested, this,
          [this](int axis, double offset, const QString& kind, double tol) {
            if (worker_) return;
            const Vec3 pt = (axis == 0) ? Vec3{offset, 0, 0} : ((axis == 1) ? Vec3{0, offset, 0} : Vec3{0, 0, offset});
            const Vec3 nm = (axis == 0) ? Vec3{1, 0, 0} : ((axis == 1) ? Vec3{0, 1, 0} : Vec3{0, 0, 1});
            const std::size_t n = project_.assign_bc_by_plane(pt, nm, kind.toStdString(), tol);
            on_settings_changed(pipeline_state_, StepId::Materials);
            mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
            command_dock_->log_info(QString("Assigned '%1' BC to %2 surface(s).").arg(kind).arg(n));
            command_dock_->echo_command(QString("bc plane %1 %2 %3 %4 %5 %6 %7").arg(pt.x).arg(pt.y).arg(pt.z).arg(nm.x).arg(nm.y).arg(nm.z).arg(kind));
          });
  connect(materials_panel_, &MaterialsPanel::pick_planar_face_requested, this,
          [this](int, const QString& kind, double) {
            const auto& surfs = app_state_.selection().surfaces;
            if (surfs.empty()) { command_dock_->log_error("Select a surface in the 3D viewport or Explorer first."); return; }
            const std::uint32_t sid = *surfs.begin();
            project_.set_surface_bc({sid}, kind.toStdString());
            on_settings_changed(pipeline_state_, StepId::Materials);
            mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
            update_surface_properties(sid);
          });
  explorer_tabs_->addTab(materials_panel_, "Materials && BCs");
  addDockWidget(Qt::LeftDockWidgetArea, tree_dock_);

  // Right Dock: PIPELINE & INSPECTOR (7 Left-Aligned Collapsible Step Cards + Stacked Inspector)
  pipe_dock_ = new QDockWidget("PIPELINE & INSPECTOR", this);
  pipe_dock_->setObjectName("PipelineDock");
  pipe_dock_->setMinimumWidth(285);
  pipe_dock_->setTitleBarWidget(new DockTitleBar("PIPELINE & INSPECTOR", pipe_dock_));
  auto* scroll = new QScrollArea(pipe_dock_);
  scroll->setWidgetResizable(true);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  auto* panel = new QWidget(scroll);
  auto* lay = new QVBoxLayout(panel);
  lay->setSizeConstraint(QLayout::SetMinimumSize);
  lay->setContentsMargins(5, 6, 5, 6);
  lay->setSpacing(6);

  // 1. Import
  step_cards_[0] = new CollapsibleCard("1.", "Import Geometry", false, panel);
  auto* btn_imp_cad = new QPushButton("Import CAD / .py...", step_cards_[0]);
  auto* btn_open_prj = new QPushButton("Open Project...", step_cards_[0]);
  connect(btn_imp_cad, &QPushButton::clicked, this, &MainWindow::on_import);
  connect(btn_open_prj, &QPushButton::clicked, this, &MainWindow::on_open_project);
  step_cards_[0]->body_layout()->addWidget(btn_imp_cad);
  step_cards_[0]->body_layout()->addWidget(btn_open_prj);
  setup_import_unit_controls(step_cards_[0]->body_layout());
  lay->addWidget(step_cards_[0]);

  // 2. Heal
  step_cards_[1] = new CollapsibleCard("2.", "Heal Geometry", false, panel);
  auto* heal_form = make_compact_form_layout();
  heal_tol_ = new QDoubleSpinBox(step_cards_[1]);
  configure_field_spin(heal_tol_);
  heal_tol_->setDecimals(8); heal_tol_->setRange(1e-9, 1.0); heal_tol_->setValue(settings_.heal_tol);
  connect(heal_tol_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
    settings_.heal_tol = v; on_settings_changed(pipeline_state_, StepId::Heal); refresh_pipeline_cards(); mark_dirty();
  });
  heal_form->addRow("Tolerance:", heal_tol_);
  auto* heal_btns = new QHBoxLayout();
  auto* btn_heal = new QPushButton("Run Heal", step_cards_[1]);
  auto* btn_heal_from = new QPushButton("Run From Here", step_cards_[1]);
  connect(btn_heal, &QPushButton::clicked, this, &MainWindow::on_heal);
  connect(btn_heal_from, &QPushButton::clicked, this, [this] { run_from_step(StepId::Heal); });
  heal_btns->addWidget(btn_heal); heal_btns->addWidget(btn_heal_from);
  step_cards_[1]->body_layout()->addLayout(heal_form);
  step_cards_[1]->body_layout()->addLayout(heal_btns);
  lay->addWidget(step_cards_[1]);

  // 3. Imprint & Merge
  step_cards_[2] = new CollapsibleCard("3.", "Imprint && Merge", false, panel);
  auto* imp_form = make_compact_form_layout();
  imprint_fuzzy_ = new QDoubleSpinBox(step_cards_[2]);
  configure_field_spin(imprint_fuzzy_);
  imprint_fuzzy_->setDecimals(8); imprint_fuzzy_->setRange(0.0, 1.0); imprint_fuzzy_->setValue(settings_.imprint_fuzzy);
  connect(imprint_fuzzy_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
    settings_.imprint_fuzzy = v; on_settings_changed(pipeline_state_, StepId::Imprint); refresh_pipeline_cards(); mark_dirty();
  });
  overlap_policy_ = new QComboBox(step_cards_[2]);
  configure_compact_combo(overlap_policy_);
  overlap_policy_->addItems({"error", "priority", "split", "ignore"});
  connect(overlap_policy_, &QComboBox::currentTextChanged, this, [this](const QString& t) {
    settings_.overlaps = t.toStdString(); on_settings_changed(pipeline_state_, StepId::Imprint); refresh_pipeline_cards(); mark_dirty();
  });
  imp_form->addRow("Fuzzy (0=auto):", imprint_fuzzy_);
  imp_form->addRow("Overlaps:", overlap_policy_);
  auto* imp2_btns = new QHBoxLayout();
  auto* btn_imp = new QPushButton("Run Imprint", step_cards_[2]);
  auto* btn_imp_from = new QPushButton("Run From Here", step_cards_[2]);
  connect(btn_imp, &QPushButton::clicked, this, &MainWindow::on_imprint);
  connect(btn_imp_from, &QPushButton::clicked, this, [this] { run_from_step(StepId::Imprint); });
  imp2_btns->addWidget(btn_imp); imp2_btns->addWidget(btn_imp_from);
  step_cards_[2]->body_layout()->addLayout(imp_form);
  step_cards_[2]->body_layout()->addLayout(imp2_btns);
  lay->addWidget(step_cards_[2]);

  // 4. Materials & Graveyard
  step_cards_[3] = new CollapsibleCard("4.", "Materials && Graveyard", false, panel);
  auto* mat_form = make_compact_form_layout();
  graveyard_cb_ = new QCheckBox("Enable Graveyard shell (3D preview)", step_cards_[3]);
  graveyard_margin_sb_ = new QDoubleSpinBox(step_cards_[3]); configure_field_spin(graveyard_margin_sb_);
  graveyard_margin_sb_->setDecimals(3); graveyard_margin_sb_->setRange(0.01, 5.0); graveyard_margin_sb_->setValue(settings_.gy_margin);
  graveyard_thick_sb_ = new QDoubleSpinBox(step_cards_[3]); configure_field_spin(graveyard_thick_sb_);
  graveyard_thick_sb_->setDecimals(3); graveyard_thick_sb_->setRange(0.01, 1e4); graveyard_thick_sb_->setValue(settings_.gy_thickness);
  auto update_gy_preview = [this] {
    settings_.graveyard = graveyard_cb_->isChecked();
    settings_.gy_margin = graveyard_margin_sb_->value();
    settings_.gy_thickness = graveyard_thick_sb_->value();
    if (settings_.graveyard) project_.enable_graveyard(settings_.gy_margin, 0.0, settings_.gy_thickness);
    else project_.disable_graveyard();
    viewport_->set_graveyard_preview(settings_.graveyard, settings_.gy_margin, settings_.gy_thickness);
    on_settings_changed(pipeline_state_, StepId::Materials);
    refresh_pipeline_cards(); mark_dirty();
  };
  connect(graveyard_cb_, &QCheckBox::toggled, this, update_gy_preview);
  connect(graveyard_margin_sb_, &QDoubleSpinBox::valueChanged, this, update_gy_preview);
  connect(graveyard_thick_sb_, &QDoubleSpinBox::valueChanged, this, update_gy_preview);
  mat_form->addRow("Margin frac:", graveyard_margin_sb_);
  mat_form->addRow("Thickness (cm):", graveyard_thick_sb_);
  auto* btn_open_mats = new QPushButton("Open Materials && BCs Tab...", step_cards_[3]);
  connect(btn_open_mats, &QPushButton::clicked, this, [this] {
    if (tree_dock_) tree_dock_->show();
    if (explorer_tabs_) explorer_tabs_->setCurrentIndex(1);
  });
  step_cards_[3]->body_layout()->addWidget(btn_open_mats);
  step_cards_[3]->body_layout()->addWidget(graveyard_cb_);
  step_cards_[3]->body_layout()->addLayout(mat_form);
  lay->addWidget(step_cards_[3]);

  // 5. Faceting & Mesh Size
  step_cards_[4] = new CollapsibleCard("5.", "Faceting && Mesh Size", false, panel);
  facet_preset_seg_ = new SegmentedControl({"Medium", "Coarse", "Fine", "Custom"}, step_cards_[4]);
  step_cards_[4]->body_layout()->addWidget(facet_preset_seg_);
  fac_form_ = make_compact_form_layout();
  auto mark_fac_dirty = [this] { on_settings_changed(pipeline_state_, StepId::Facet); refresh_pipeline_cards(); mark_dirty(); };
  mesher_combo_ = new QComboBox(step_cards_[4]); configure_compact_combo(mesher_combo_);
  mesher_combo_->addItem("OCCT TKMesh (Fast)", "occt");
  const bool gmsh_ok = api::is_gmsh_backend_available();
  mesher_combo_->addItem(gmsh_ok ? "Gmsh (Conformal 2D)" : "Gmsh (install gmsh)", "gmsh");
  mesher_combo_->setToolTip(
      "Choose surface mesher backend: OpenCASCADE TKMesh (built-in) or Gmsh Frontal-Delaunay.");
  connect(mesher_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this, mark_fac_dirty](int) {
    settings_.mesher = mesher_combo_->currentData().toString().toStdString();
    if (settings_.mesher != "gmsh" && settings_.volume_tets) settings_.volume_tets = false;
    sync_widgets_from_settings();
    mark_fac_dirty();
  });
  fac_form_->addRow("Mesher:", mesher_combo_);
  gmsh_algo2d_combo_ = new QComboBox(step_cards_[4]); configure_compact_combo(gmsh_algo2d_combo_);
  for (const auto& [lbl, id] : std::initializer_list<std::pair<const char*, int>>{
           {"Delaunay (5)", 5}, {"Frontal-Delaunay (6)", 6}, {"MeshAdapt (1)", 1}, {"Automatic (2)", 2}, {"BAMG (7)", 7}}) {
    gmsh_algo2d_combo_->addItem(lbl, id);
  }
  gmsh_algo2d_combo_->setToolTip("Gmsh 2D surface algorithm (Mesh.Algorithm)");
  gmsh_algo2d_combo_->setEnabled(settings_.mesher == "gmsh");
  connect(gmsh_algo2d_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this, mark_fac_dirty](int) {
    settings_.gmsh_algo_2d = gmsh_algo2d_combo_->currentData().toInt();
    if (fem_pipeline_) fem_pipeline_->set_gmsh_algorithm_2d(settings_.gmsh_algo_2d);
    mark_fac_dirty();
  });
  fac_form_->addRow("Gmsh 2D Algo:", gmsh_algo2d_combo_);
  gmsh_algo3d_combo_ = new QComboBox(step_cards_[4]); configure_compact_combo(gmsh_algo3d_combo_);
  for (const auto& [lbl, id] : std::initializer_list<std::pair<const char*, int>>{
           {"HXT (10)", 10}, {"Delaunay (1)", 1}, {"Frontal (4)", 4}, {"MMG3D (7)", 7}, {"R-tree (9)", 9}}) {
    gmsh_algo3d_combo_->addItem(lbl, id);
  }
  gmsh_algo3d_combo_->setToolTip("Gmsh 3D tetrahedral algorithm (Mesh.Algorithm3D)");
  gmsh_algo3d_combo_->setEnabled(settings_.mesher == "gmsh" && settings_.volume_tets);
  connect(gmsh_algo3d_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this, mark_fac_dirty](int) {
    settings_.gmsh_algo_3d = gmsh_algo3d_combo_->currentData().toInt();
    if (fem_pipeline_) fem_pipeline_->set_gmsh_algorithm_3d(settings_.gmsh_algo_3d);
    mark_fac_dirty();
  });
  fac_form_->addRow("Gmsh 3D Algo:", gmsh_algo3d_combo_);
  gmsh_threads_sb_ = new QSpinBox(step_cards_[4]); configure_field_spin(gmsh_threads_sb_);
  gmsh_threads_sb_->setRange(1, 64);
  gmsh_threads_sb_->setValue(settings_.gmsh_threads);
  gmsh_threads_sb_->setToolTip("Number of Gmsh meshing threads (1–64). More threads can use more memory.");
  connect(gmsh_threads_sb_, qOverload<int>(&QSpinBox::valueChanged), this, [this, mark_fac_dirty](int v) {
    settings_.gmsh_threads = v;
    mark_fac_dirty();
  });
  fac_form_->addRow("Gmsh threads:", gmsh_threads_sb_);
  volume_tets_cb_ = new QCheckBox("Generate 3D Volume Mesh (Tet)", step_cards_[4]);
  volume_tets_cb_->setToolTip(
      "Run Gmsh Mesh 3 to produce conformal 3D tetrahedra sharing exact surface nodes with DAGMC .h5m.");
  connect(volume_tets_cb_, &QCheckBox::toggled, this, [this, mark_fac_dirty](bool on) {
    settings_.volume_tets = on;
    if (on && settings_.mesher != "gmsh") settings_.mesher = "gmsh";
    sync_widgets_from_settings(); mark_fac_dirty();
  });
  step_cards_[4]->body_layout()->addWidget(volume_tets_cb_);
  deflection_ = new QDoubleSpinBox(step_cards_[4]); configure_field_spin(deflection_);
  deflection_->setDecimals(6); deflection_->setRange(0.0, 1000.0); deflection_->setValue(settings_.deflection);
  connect(deflection_, &QDoubleSpinBox::valueChanged, this, [this, mark_fac_dirty](double v) { settings_.deflection = v; mark_fac_dirty(); });
  angular_deg_ = new QDoubleSpinBox(step_cards_[4]); configure_field_spin(angular_deg_);
  angular_deg_->setRange(1.0, 60.0); angular_deg_->setValue(settings_.angular_deg);
  connect(angular_deg_, &QDoubleSpinBox::valueChanged, this, [this, mark_fac_dirty](double v) { settings_.angular_deg = v; mark_fac_dirty(); });
  min_mesh_size_ = new QDoubleSpinBox(step_cards_[4]); configure_field_spin(min_mesh_size_);
  min_mesh_size_->setDecimals(5); min_mesh_size_->setRange(0.0, 1e5); min_mesh_size_->setValue(settings_.min_size);
  connect(min_mesh_size_, &QDoubleSpinBox::valueChanged, this, [this, mark_fac_dirty](double v) { settings_.min_size = v; mark_fac_dirty(); });
  max_mesh_size_ = new QDoubleSpinBox(step_cards_[4]); configure_field_spin(max_mesh_size_);
  max_mesh_size_->setDecimals(5); max_mesh_size_->setRange(0.0, 1e5); max_mesh_size_->setValue(settings_.max_size);
  connect(max_mesh_size_, &QDoubleSpinBox::valueChanged, this, [this, mark_fac_dirty](double v) { settings_.max_size = v; mark_fac_dirty(); });
  connect(facet_preset_seg_, &SegmentedControl::current_index_changed, this, [this](int idx) {
    if (idx <= 2) { const auto p = facet_preset_values(idx); deflection_->setValue(p.deflection); angular_deg_->setValue(p.angular_deg); }
  });
  fac_form_->addRow("Deflection:", deflection_);
  fac_form_->addRow("Angular (deg):", angular_deg_);
  fac_form_->addRow("Min size:", min_mesh_size_);
  fac_form_->addRow("Max size:", max_mesh_size_);
  fac_form_->setRowVisible(gmsh_algo2d_combo_, settings_.mesher == "gmsh");
  fac_form_->setRowVisible(gmsh_algo3d_combo_, settings_.mesher == "gmsh");
  fac_form_->setRowVisible(gmsh_threads_sb_, settings_.mesher == "gmsh");
  step_cards_[4]->body_layout()->addLayout(fac_form_);

  local_override_lbl_ = new QLabel("0 active override(s) — edit in Inspector", step_cards_[4]);
  local_override_lbl_->setProperty("role", "muted");
  local_override_lbl_->setWordWrap(true);
  override_chips_box_ = new QWidget(step_cards_[4]);
  override_chips_lay_ = new QVBoxLayout(override_chips_box_);
  override_chips_lay_->setContentsMargins(0, 0, 0, 0); override_chips_lay_->setSpacing(2);
  auto* fac_btns = new QHBoxLayout();
  auto* btn_fac = new QPushButton("Run Facet", step_cards_[4]);
  auto* btn_fac_from = new QPushButton("Run From Here", step_cards_[4]);
  connect(btn_fac, &QPushButton::clicked, this, &MainWindow::on_facet);
  connect(btn_fac_from, &QPushButton::clicked, this, [this] { run_from_step(StepId::Facet); });
  fac_btns->addWidget(btn_fac); fac_btns->addWidget(btn_fac_from);
  step_cards_[4]->body_layout()->addWidget(local_override_lbl_);
  step_cards_[4]->body_layout()->addWidget(override_chips_box_);
  step_cards_[4]->body_layout()->addLayout(fac_btns);
  lay->addWidget(step_cards_[4]);

  // 6. Verify
  step_cards_[5] = new CollapsibleCard("6.", "Verify Watertightness", false, panel);
  auto* ver_form = make_compact_form_layout();
  ray_samples_ = new QSpinBox(step_cards_[5]); configure_field_spin(ray_samples_);
  ray_samples_->setRange(0, 100000); ray_samples_->setValue(static_cast<int>(settings_.ray_samples));
  connect(ray_samples_, &QSpinBox::valueChanged, this, [this](int v) {
    settings_.ray_samples = static_cast<std::size_t>(v);
    on_settings_changed(pipeline_state_, StepId::Verify); refresh_pipeline_cards(); mark_dirty();
  });
  ver_form->addRow("Ray samples:", ray_samples_);
  openmc_particles_ = new QSpinBox(step_cards_[5]); configure_field_spin(openmc_particles_);
  openmc_particles_->setRange(100, 1000000); openmc_particles_->setSingleStep(5000); openmc_particles_->setValue(10000);
  ver_form->addRow("OpenMC particles:", openmc_particles_);
  auto* btn_ver = new QPushButton("Run Verify (F7)", step_cards_[5]);
  connect(btn_ver, &QPushButton::clicked, this, &MainWindow::on_verify);
  auto* btn_openmc = new QPushButton("Run OpenMC Check (Dummy Mat)", step_cards_[5]);
  btn_openmc->setToolTip(api::is_openmc_validator_available()
      ? "Run OpenMC DAGMC OBB + stochastic volume + lost-particle validation (auto-assigns dummy materials to unassigned volumes)."
      : "OpenMC Python env not auto-detected. Install OpenMC in Conda or set MESHX_OPENMC_PYTHON.");
  connect(btn_openmc, &QPushButton::clicked, this, &MainWindow::on_verify_openmc);
  step_cards_[5]->body_layout()->addLayout(ver_form);
  step_cards_[5]->body_layout()->addWidget(btn_ver);
  step_cards_[5]->body_layout()->addWidget(btn_openmc);
  lay->addWidget(step_cards_[5]);

  // 7. Export
  step_cards_[6] = new CollapsibleCard("7.", "Export DAGMC && Scripts", false, panel);
  auto* btn_exp = new QPushButton("Export DAGMC", step_cards_[6]);
  btn_exp->setToolTip("Export DAGMC surface .h5m model and optional companions (Ctrl+E)");
  btn_exp->setProperty("primary", true);
  connect(btn_exp, &QPushButton::clicked, this, &MainWindow::on_export_h5m);
  auto* exp_row = new QHBoxLayout();
  auto* btn_rec = new QPushButton("Save Recipe", step_cards_[6]);
  auto* btn_py = new QPushButton("Export Python", step_cards_[6]);
  connect(btn_rec, &QPushButton::clicked, this, &MainWindow::on_save_recipe);
  connect(btn_py, &QPushButton::clicked, this, &MainWindow::on_export_python);
  exp_row->addWidget(btn_rec); exp_row->addWidget(btn_py);
  auto* btn_exp_vol = new QPushButton("Export Volume Mesh", step_cards_[6]);
  btn_exp_vol->setToolTip("Export conformal 3D volume mesh (.msh, volumetric .h5m, or .vtk)");
  connect(btn_exp_vol, &QPushButton::clicked, this, &MainWindow::on_export_volume_mesh);
  step_cards_[6]->body_layout()->addWidget(btn_exp);
  step_cards_[6]->body_layout()->addWidget(btn_exp_vol);
  step_cards_[6]->body_layout()->addLayout(exp_row);
  lay->addWidget(step_cards_[6]);
  lay->addStretch();
  scroll->setWidget(panel);

  props_panel_ = new PropertiesPanel(pipe_dock_);
  connect(props_panel_, &PropertiesPanel::volume_rename_requested, this, [this](std::uint32_t vid, const QString& new_name) {
    if (!worker_ && project_.rename_volume(vid, new_name.toStdString())) {
      mark_dirty(); refresh_snapshot(); refresh_volume_tree(); update_properties_panel(app_state_.selection().volumes);
    }
  });
  connect(props_panel_, &PropertiesPanel::material_assign_requested, this, [this](const std::vector<std::uint32_t>& ids, const QString& mat) {
    if (worker_) return;
    project_.assign_material(ids, mat.toStdString(), true);
    on_settings_changed(pipeline_state_, StepId::Materials);
    mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
    update_properties_panel(std::set<std::uint32_t>(ids.begin(), ids.end()));
    command_dock_->echo_command("material selected " + quote_command_arg(mat));
  });
  connect(props_panel_, &PropertiesPanel::surface_bc_assign_requested, this, [this](std::uint32_t sid, const QString& bc) {
    if (worker_) return;
    project_.set_surface_bc({sid}, bc.toStdString());
    on_settings_changed(pipeline_state_, StepId::Materials);
    mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors(); update_surface_properties(sid);
  });
  connect(props_panel_, &PropertiesPanel::jump_to_volume_requested, this, [this](std::uint32_t vid) { app_state_.select_volumes({vid}); });
  connect(props_panel_, &PropertiesPanel::local_mesh_size_requested, this, [this](const std::vector<std::uint32_t>& ids, double mn, double mx) {
    if (worker_) return;
    for (std::uint32_t vid : ids) { project_.set_volume_mesh_size(vid, mn, mx); command_dock_->echo_command(QString("meshsize vol %1 %2 %3").arg(vid).arg(mn).arg(mx)); }
    on_settings_changed(pipeline_state_, StepId::Facet); mark_dirty(); refresh_snapshot(); refresh_fem_views();
  });
  connect(props_panel_, &PropertiesPanel::surface_mesh_size_requested, this, [this](std::uint32_t sid, double mn, double mx) { execute_command(QString("meshsize surf %1 %2 %3").arg(sid).arg(mn).arg(mx), false); });
  connect(props_panel_, &PropertiesPanel::curve_mesh_size_requested, this, [this](std::uint32_t cid, double mn, double mx) { execute_command(QString("meshsize curve %1 %2 %3").arg(cid).arg(mn).arg(mx), false); });
  setup_fem_docks(scroll);
  addDockWidget(Qt::RightDockWidgetArea, pipe_dock_);

  // Bottom Dock: COMMAND LINE & DIAGNOSTICS (compact, no bulky top chrome)
  cmd_dock_ = new QDockWidget("COMMAND LINE & DIAGNOSTICS", this);
  cmd_dock_->setObjectName("CommandLineDock");
  cmd_dock_->setMinimumWidth(180); cmd_dock_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  auto* empty_cmd_hdr = new QWidget(cmd_dock_); empty_cmd_hdr->setFixedHeight(0);
  cmd_dock_->setTitleBarWidget(empty_cmd_hdr);
  command_dock_ = new CommandDockWidget(cmd_dock_);
  connect(command_dock_, &CommandDockWidget::close_requested, cmd_dock_, &QDockWidget::close);
  connect(command_dock_, &CommandDockWidget::command_requested, this, [this](const QString& cmd) { execute_command(cmd, true); });
  connect(command_dock_, &CommandDockWidget::script_requested, this, &MainWindow::enqueue_commands);
  connect(command_dock_, &CommandDockWidget::python_script_requested, this, [this](const QString& code) { run_python_cad_code(code); });
  connect(command_dock_, &CommandDockWidget::error_logged, this, [this] {
    if (cmd_dock_) cmd_dock_->show();
    if (toast_) toast_->show_message("Operation error — check Console / Problems", true);
  });
  connect(command_dock_, &CommandDockWidget::diagnostic_activated, this, [this](std::uint32_t, Vec3 location) { viewport_->focus_point(location); });
  cmd_dock_->setWidget(command_dock_); addDockWidget(Qt::BottomDockWidgetArea, cmd_dock_);
  setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea); setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);
  resizeDocks({tree_dock_, pipe_dock_}, {305, 295}, Qt::Horizontal); resizeDocks({cmd_dock_}, {305}, Qt::Vertical);
}

}  // namespace meshx::gui
