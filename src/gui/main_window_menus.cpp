// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/main_window.hpp"

#include <QLayout>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QStatusBar>
#include <QToolBar>
#include <QWidget>
#include <utility>

#include "meshx/gui/command_exec.hpp"
#include "meshx/gui/icons.hpp"
#include "meshx/gui/viewport_hud.hpp"

namespace meshx::gui {

void MainWindow::setup_menus_and_toolbar() {
  auto make_act = [this](const QString& text, const QString& key, const QString& tip) {
    auto* a = new QAction(text, this);
    if (!key.isEmpty()) a->setShortcut(QKeySequence(key));
    a->setToolTip(key.isEmpty() ? tip : QString("%1 (%2)").arg(tip, key));
    return a;
  };

  act_import_ = make_act("Import", "Ctrl+I", "Import STEP, IGES, BREP, Python (.py), H5M, VTK, or STL");
  connect(act_import_, &QAction::triggered, this, &MainWindow::on_import);
  act_open_proj_ = make_act("Open", "Ctrl+O", "Open a saved .meshx project folder");
  connect(act_open_proj_, &QAction::triggered, this, &MainWindow::on_open_project);
  act_save_proj_ = make_act("Save", "Ctrl+S", "Save current project state and settings");
  connect(act_save_proj_, &QAction::triggered, this, &MainWindow::on_save_project);
  act_save_proj_as_ = make_act("Save Project As...", "Ctrl+Shift+S", "Save project to a new folder");
  connect(act_save_proj_as_, &QAction::triggered, this, &MainWindow::on_save_project_as);

  act_undo_ = undo_stack_.createUndoAction(this, tr("Undo"));
  act_undo_->setShortcut(QKeySequence::Undo); act_undo_->setToolTip("Undo (Ctrl+Z)");
  act_redo_ = undo_stack_.createRedoAction(this, tr("Redo"));
  act_redo_->setShortcut(QKeySequence::Redo); act_redo_->setToolTip("Redo (Ctrl+Shift+Z)");

  act_run_ = make_act("Run All", "F5", "Run Heal -> Imprint -> Facet -> Verify");
  connect(act_run_, &QAction::triggered, this, &MainWindow::on_run_all);
  act_verify_ = make_act("Verify", "F7", "Run watertight, overlap, and ray verification");
  connect(act_verify_, &QAction::triggered, this, &MainWindow::on_verify);
  act_export_ = make_act("Export .h5m", "Ctrl+E", "Export watertight DAGMC .h5m model");
  connect(act_export_, &QAction::triggered, this, &MainWindow::on_export_h5m);
  act_cancel_ = make_act("Cancel Operation", "", "Cancel the running pipeline step");
  act_cancel_->setEnabled(false);
  connect(act_cancel_, &QAction::triggered, this, [this] { if (worker_) worker_->request_cancel(); });

  act_fit_ = make_act("Fit View", "F", "Fit 3D camera to model bounding box");
  connect(act_fit_, &QAction::triggered, this, [this] {
    viewport_->fit_view();
    command_dock_->echo_command("fit");
  });
  act_edges_ = make_act("Edges", "", "Shaded with feature edges");
  act_edges_->setCheckable(true); act_edges_->setChecked(true);
  connect(act_edges_, &QAction::triggered, this, [this] { viewport_->set_render_mode(RenderMode::ShadedEdges); });
  act_shaded_ = make_act("Shaded", "", "Smooth shaded display");
  act_shaded_->setCheckable(true);
  connect(act_shaded_, &QAction::triggered, this, [this] { viewport_->set_render_mode(RenderMode::Shaded); });
  act_wire_ = make_act("Wireframe", "W", "Toggle wireframe display mode");
  act_wire_->setCheckable(true);
  connect(act_wire_, &QAction::toggled, this, [this](bool on) { viewport_->set_wireframe(on); command_dock_->echo_command(on ? "wireframe on" : "wireframe off"); });
  act_xray_ = make_act("X-Ray", "X", "Toggle translucent X-Ray display mode");
  act_xray_->setCheckable(true);
  connect(act_xray_, &QAction::toggled, this, [this](bool on) { viewport_->set_xray(on); command_dock_->echo_command(on ? "xray on" : "xray off"); });
  act_vol_edges_ = make_act("Volume Edges", "T", "Toggle 3D tetrahedral volume mesh edges");
  act_vol_edges_->setCheckable(true);
  connect(act_vol_edges_, &QAction::toggled, this, [this](bool on) { viewport_->set_show_volume_edges(on); command_dock_->echo_command(on ? "voledges on" : "voledges off"); });
  act_poor_markers_ = make_act("Poor Tet Indicators", "", "Show or hide poor-quality tetrahedron indicators in the 3D view");
  act_poor_markers_->setCheckable(true); act_poor_markers_->setChecked(true);
  connect(act_poor_markers_, &QAction::toggled, this, [this](bool on) { viewport_->set_show_poor_tet_markers(on); });
  act_grid_ = make_act("Grid", "", "Toggle ground reference grid (G)");
  act_grid_->setCheckable(true);
  connect(act_grid_, &QAction::toggled, this, [this](bool on) { viewport_->set_show_grid(on); command_dock_->echo_command(on ? "grid on" : "grid off"); });
  act_ortho_ = make_act("Ortho", "", "Toggle orthographic projection (5)");
  act_ortho_->setCheckable(true);
  connect(act_ortho_, &QAction::toggled, this, [this](bool on) {
    viewport_->set_orthographic(on);
    command_dock_->echo_command(on ? "ortho on" : "ortho off");
  });
  act_theme_ = make_act("Dark Mode", "", "Switch between Light and Dark themes");
  connect(act_theme_, &QAction::triggered, this, &MainWindow::on_toggle_theme);

  // Icon-only main toolbar with modern colorful vector icons + rich hover tooltips
  QToolBar* tb = addToolBar("Main");
  main_toolbar_ = tb;
  tb->setObjectName("MainToolBar");
  tb->setMovable(false); tb->setFloatable(false); tb->setContentsMargins(0, 0, 0, 0);
  tb->setMinimumWidth(0); tb->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  if (tb->layout()) tb->layout()->setContentsMargins(2, 2, 2, 2);
  tb->setToolButtonStyle(Qt::ToolButtonIconOnly);
  tb->setIconSize(QSize(22, 22));

  tb->addAction(act_import_);
  tb->addAction(act_open_proj_);
  tb->addAction(act_save_proj_);
  tb->addSeparator();
  tb->addAction(act_undo_);
  tb->addAction(act_redo_);
  tb->addSeparator();
  tb->addAction(act_run_);
  tb->addAction(act_verify_);
  tb->addAction(act_export_);
  tb->addSeparator();
  tb->addAction(act_fit_);
  tb->addAction(act_edges_);
  tb->addAction(act_shaded_);
  tb->addAction(act_wire_);
  tb->addAction(act_xray_);
  tb->addAction(act_vol_edges_);
  tb->addAction(act_poor_markers_);
  tb->addSeparator();

  auto make_tb_menu_btn = [&](const QString& name, const QString& tip) {
    auto* b = new QToolButton(tb);
    b->setAccessibleName(name);
    b->setToolTip(tip);
    b->setIconSize(QSize(22, 22));
    b->setToolButtonStyle(Qt::ToolButtonIconOnly);
    b->setPopupMode(QToolButton::InstantPopup);
    tb->addWidget(b);
    return b;
  };
  btn_color_by_ = make_tb_menu_btn("Color By", "Color: Volume");
  auto* color_menu = new QMenu(btn_color_by_);
  color_by_group_ = new QActionGroup(color_menu);
  color_by_group_->setExclusive(true);
  const struct { const char* label; ColorByMode mode; } kColorModes[] = {
      {"Volume ID", ColorByMode::Volume},
      {"Material", ColorByMode::Material},
      {"Verification Status", ColorByMode::Status},
      {"Boundary Condition", ColorByMode::BoundaryCondition},
      {"CAD Color", ColorByMode::CadColor},
      {"Mesh Quality", ColorByMode::QualityHeatmap},
  };
  for (const auto& cm : kColorModes) {
    QAction* a = color_menu->addAction(cm.label);
    a->setCheckable(true);
    a->setData(static_cast<int>(cm.mode));
    if (cm.mode == ColorByMode::Volume) a->setChecked(true);
    color_by_group_->addAction(a);
    connect(a, &QAction::triggered, this, [this, mode = cm.mode] {
      viewport_->set_color_by(mode);
    });
  }
  btn_color_by_->setMenu(color_menu);

  btn_clip_ = make_tb_menu_btn("Clip", "Clip: Off");
  btn_clip_->setCheckable(true);
  auto* clip_menu = new QMenu(btn_clip_);
  clip_group_ = new QActionGroup(clip_menu);
  clip_group_->setExclusive(true);
  const struct { const char* label; ClipAxis axis; } kClipAxes[] = {
      {"Off", ClipAxis::None},
      {"XY Plane", ClipAxis::Z},
      {"YZ Plane", ClipAxis::X},
      {"ZX Plane", ClipAxis::Y},
      {"View Plane", ClipAxis::View},
  };
  for (const auto& ca : kClipAxes) {
    QAction* a = clip_menu->addAction(ca.label);
    a->setCheckable(true);
    a->setData(static_cast<int>(ca.axis));
    if (ca.axis == ClipAxis::None) a->setChecked(true);
    clip_group_->addAction(a);
    connect(a, &QAction::triggered, this, [this, axis = ca.axis] {
      viewport_->set_clip_plane(axis, viewport_->clip_position());
    });
  }
  clip_menu->addSeparator();
  clip_menu->addAction("Flip Clip Direction", this, [this] {
    viewport_->flip_clip_plane();
  });
  btn_clip_->setMenu(clip_menu);

  tb->addAction(act_grid_);
  tb->addAction(act_ortho_);
  tb->addSeparator();

  auto sync_checked = [](QAction* a, bool on) { a->blockSignals(true); a->setChecked(on); a->blockSignals(false); };
  connect(viewport_, &ViewportWidget::render_mode_changed, this, [this, sync_checked](RenderMode m) {
    sync_checked(act_edges_, m == RenderMode::ShadedEdges); sync_checked(act_shaded_, m == RenderMode::Shaded);
    sync_checked(act_wire_, m == RenderMode::Wireframe); sync_checked(act_xray_, m == RenderMode::XRay);
  });
  connect(viewport_, &ViewportWidget::color_by_changed, this, [this](ColorByMode m) {
    for (QAction* a : color_by_group_->actions()) {
      const bool match = (a->data().toInt() == static_cast<int>(m));
      a->blockSignals(true); a->setChecked(match); a->blockSignals(false);
      if (match) btn_color_by_->setToolTip("Color: " + a->text());
    }
  });
  connect(viewport_, &ViewportWidget::clip_axis_changed, this, [this](ClipAxis ax) {
    btn_clip_->blockSignals(true);
    btn_clip_->setChecked(ax != ClipAxis::None);
    btn_clip_->blockSignals(false);
    for (QAction* a : clip_group_->actions()) {
      const bool match = (a->data().toInt() == static_cast<int>(ax));
      a->blockSignals(true); a->setChecked(match); a->blockSignals(false);
      if (match) btn_clip_->setToolTip("Section Clip: " + a->text());
    }
  });
  connect(viewport_, &ViewportWidget::volume_edges_toggled, this, [this, sync_checked](bool on) { sync_checked(act_vol_edges_, on); });
  connect(viewport_, &ViewportWidget::poor_tet_markers_toggled, this, [this, sync_checked](bool on) { sync_checked(act_poor_markers_, on); });
  connect(viewport_, &ViewportWidget::grid_toggled, this, [this, sync_checked](bool on) { sync_checked(act_grid_, on); });
  connect(viewport_, &ViewportWidget::ortho_toggled, this, [this, sync_checked](bool on) { sync_checked(act_ortho_, on); });

  pick_group_ = new QButtonGroup(this);
  pick_group_->setExclusive(true);
  auto make_pick_btn = [&](const QString& text, const QString& tip, int id) {
    auto* b = new QToolButton(tb);
    b->setAccessibleName(text);
    b->setToolTip(tip);
    b->setCheckable(true);
    b->setIconSize(QSize(22, 22));
    b->setToolButtonStyle(Qt::ToolButtonIconOnly);
    pick_group_->addButton(b, id);
    tb->addWidget(b);
    return b;
  };
  btn_pick_mouse_ = new QToolButton(tb);
  btn_pick_mouse_->setAccessibleName("MouseMode");
  btn_pick_mouse_->setToolTip("Normal Mouse Mode — Rotate / Pan / Exit Selection (Esc)");
  btn_pick_mouse_->setIconSize(QSize(22, 22));
  btn_pick_mouse_->setToolButtonStyle(Qt::ToolButtonIconOnly);
  tb->addWidget(btn_pick_mouse_);
  connect(btn_pick_mouse_, &QToolButton::clicked, this, [this] {
    viewport_->set_pick_mode(PickMode::Volume);
    emit viewport_->pick_mode_changed(0);
  });
  btn_pick_vol_ = make_pick_btn("Volume", "Pick volumes in 3D (V)", 0);
  btn_pick_surf_ = make_pick_btn("Surface", "Pick surfaces in 3D (S)", 1);
  btn_pick_edge_ = make_pick_btn("Edge", "Pick edges / curves in 3D (C)", 7);
  btn_pick_meas_ = make_pick_btn("Measure", "Measure Distance (M)", 2);
  btn_pick_meas_->setPopupMode(QToolButton::MenuButtonPopup);
  auto* meas_menu = new QMenu(btn_pick_meas_);
  measure_plane_group_ = new QActionGroup(meas_menu);
  measure_plane_group_->setExclusive(true);
  const struct { const char* label; const char* tip; MeasurePlane plane; } kMeasModes[] = {
      {"Measure Distance", "Measure Distance (M)", MeasurePlane::Dist3D},
      {"XY Plane (2D)", "Measure 2D distance in XY plane (M)", MeasurePlane::XY},
      {"YZ Plane (2D)", "Measure 2D distance in YZ plane (M)", MeasurePlane::YZ},
      {"XZ Plane (2D)", "Measure 2D distance in XZ plane (M)", MeasurePlane::XZ},
  };
  for (const auto& mm : kMeasModes) {
    QAction* a = meas_menu->addAction(mm.label);
    a->setCheckable(true);
    a->setData(static_cast<int>(mm.plane));
    if (mm.plane == MeasurePlane::Dist3D) a->setChecked(true);
    measure_plane_group_->addAction(a);
    connect(a, &QAction::triggered, this, [this, plane = mm.plane, tip = QString(mm.tip)] {
      btn_pick_meas_->setChecked(true);
      btn_pick_meas_->setToolTip(tip);
      viewport_->set_pick_mode(PickMode::Measure);
      viewport_->set_measure_plane(plane);
      update_status_badges();
    });
  }
  meas_menu->addSeparator();
  meas_menu->addAction("Clear Measurement", this, [this] { viewport_->clear_measurement(); });
  btn_pick_meas_->setMenu(meas_menu);
  connect(viewport_, &ViewportWidget::measure_plane_changed, this, [this](MeasurePlane mp) {
    for (QAction* a : measure_plane_group_->actions()) {
      const bool match = (a->data().toInt() == static_cast<int>(mp));
      a->blockSignals(true); a->setChecked(match); a->blockSignals(false);
    }
  });
  btn_pick_vol_->setChecked(true);
  connect(pick_group_, &QButtonGroup::idClicked, this, [this](int m) {
    viewport_->set_pick_mode(static_cast<PickMode>(m));
    update_status_badges();
  });

  auto* spacer = new QWidget(tb);
  spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  tb->addWidget(spacer);
  tb->addAction(act_theme_);

  // Menus
  QMenu* file_menu = menuBar()->addMenu("&File");
  file_menu->addAction(act_import_);
  file_menu->addAction(act_open_proj_);
  file_menu->addAction("Open / Run Recipe (.yaml)...", this, &MainWindow::on_open_recipe);
  recent_menu_ = file_menu->addMenu("Open &Recent");
  rebuild_recent_menu();
  file_menu->addSeparator();
  file_menu->addAction(act_save_proj_);
  file_menu->addAction(act_save_proj_as_);
  file_menu->addSeparator();
  QMenu* exp_menu = file_menu->addMenu("&Export");
  exp_menu->addAction(act_export_);
  exp_menu->addAction("Export Volume Mesh (.msh / .h5m / .vtk)...", this, &MainWindow::on_export_volume_mesh);
  exp_menu->addAction("Export Exodus II (.exo)...", this, &MainWindow::on_export_exodus);
  exp_menu->addAction("Export ParaView VTU (.vtu)...", this, &MainWindow::on_export_vtu);
  exp_menu->addAction("Export Gmsh (.msh)...", this, &MainWindow::on_export_msh);
  exp_menu->addSeparator();
  exp_menu->addAction("Save Recipe (.yaml)...", this, &MainWindow::on_save_recipe);
  exp_menu->addAction("Export Python Script (.py)...", this, &MainWindow::on_export_python);
  file_menu->addSeparator();
  file_menu->addAction("Quit", QKeySequence::Quit, this, &QWidget::close);

  QMenu* edit_menu = menuBar()->addMenu("&Edit");
  edit_menu->addAction(act_undo_);
  edit_menu->addAction(act_redo_);
  edit_menu->addSeparator();
  edit_menu->addAction("Select All Volumes", QKeySequence("Ctrl+A"), this, [this] {
    std::set<std::uint32_t> all;
    for (const auto& v : snapshot_.volumes) all.insert(v.id);
    app_state_.select_volumes(all);
  });
  edit_menu->addAction("Clear Selection", QKeySequence(Qt::Key_Escape), this, [this] {
    app_state_.clear_selection();
    viewport_->clear_measurement();
  });
  act_delete_ = edit_menu->addAction("Delete Selected", QKeySequence::Delete,
                                     this, &MainWindow::on_delete_selected_volumes);
  wire_edit_actions();
  edit_menu->addSeparator();
  edit_menu->addAction("Preferences...", QKeySequence("Ctrl+,"), this, &MainWindow::on_preferences);

  QMenu* view_menu = menuBar()->addMenu("&View");
  view_menu->addAction(act_fit_);
  view_menu->addAction(act_edges_);
  view_menu->addAction(act_shaded_);
  view_menu->addAction(act_wire_);
  view_menu->addAction(act_xray_);
  view_menu->addAction(act_vol_edges_);
  view_menu->addAction(act_poor_markers_);
  view_menu->addSeparator();
  view_menu->addAction(act_grid_);
  view_menu->addAction(act_ortho_);
  view_menu->addSeparator();
  for (const auto& [lbl, c] : {std::pair{"Isometric", "view iso"}, {"Front (-Y)", "view front"},
                               {"Right (+X)", "view right"}, {"Top (+Z)", "view top"}}) {
    view_menu->addAction(lbl, this, [this, c] { execute_command(c, false); });
  }
  setup_bg_menu(view_menu);
  view_menu->addSeparator();
  for (const auto& [lbl, c] : {std::pair{"Color by Volume", "colorby volume"}, {"Color by Material", "colorby material"},
                               {"Color by Status", "colorby status"}, {"Color by BC", "colorby bc"}}) {
    view_menu->addAction(lbl, this, [this, c] { execute_command(c, false); });
  }
  view_menu->addSeparator();
  view_menu->addAction("Toggle Explorer", QKeySequence("Ctrl+B"), this, [this] {
    if (tree_dock_) tree_dock_->setVisible(!tree_dock_->isVisible());
  });
  view_menu->addAction("Focus Explorer Search", QKeySequence("Ctrl+F"), this, [this] {
    if (tree_dock_) tree_dock_->show();
    if (tree_filter_) tree_filter_->setFocus();
  });
  view_menu->addAction("Toggle Console", QKeySequence(Qt::Key_F12), this, [this] {
    if (cmd_dock_) cmd_dock_->setVisible(!cmd_dock_->isVisible());
  });
  view_menu->addSeparator();
  view_menu->addAction(act_theme_);

  QMenu* pipe_menu = menuBar()->addMenu("&Pipeline");
  pipe_menu->addAction("1. Heal Geometry", this, &MainWindow::on_heal);
  pipe_menu->addAction("2. Imprint && Merge", this, &MainWindow::on_imprint);
  pipe_menu->addAction("3. Facet Geometry", this, &MainWindow::on_facet);
  pipe_menu->addAction(act_verify_);
  pipe_menu->addSeparator();
  pipe_menu->addAction(act_run_);
  pipe_menu->addAction(act_cancel_);

  QMenu* tools_menu = menuBar()->addMenu("&Tools");
  tools_menu->addAction("Auto-Assign Materials from CAD Names", this, [this] {
    if (worker_) return;
    project_.assign_from_cad_names();
    mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
  });
  tools_menu->addAction("Enable Graveyard Shell", this, [this] {
    execute_command(QString("graveyard %1 %2").arg(settings_.gy_margin).arg(settings_.gy_thickness), false);
  });
  tools_menu->addAction("Clear Local Mesh Overrides", this, [this] { execute_command("meshsize clear", false); });
  tools_menu->addAction("Clear Measurement Ruler", this, [this] { viewport_->clear_measurement(); });
  tools_menu->addSeparator();
  tools_menu->addAction("Open Workspace in VS Code", this, &MainWindow::open_in_vscode);

  QMenu* win_menu = menuBar()->addMenu("&Window");
  win_menu->addAction("Reset Layout", this, &MainWindow::reset_workspace_layout);
  setup_workbench_toolbar(tb, view_menu);

  QMenu* help_menu = menuBar()->addMenu("&Help");
  help_menu->addAction("Command Reference", QKeySequence(Qt::Key_F1), this, [this] {
    if (cmd_dock_) cmd_dock_->show();
    execute_command("help", false);
  });
  help_menu->addAction("Keyboard Shortcuts", this, [this] {
    QMessageBox::information(
        this, "Keyboard Shortcuts",
        "Ctrl+I / Ctrl+O / Ctrl+S : Import / Open Project / Save Project\n"
        "Ctrl+E : Export .h5m | Ctrl+Z / Ctrl+Shift+Z : Undo / Redo\n"
        "F5 / F7 / F12 : Run All / Verify / Toggle Console\n"
        "F / 1 / 3 / 7 / 5 : Fit / Front / Right / Top / Ortho\n"
        "W / X / T / G : Wireframe / X-Ray / Volume Edges / Grid\n"
        "H / Shift+H / I / Del : Hide / Show All / Isolate / Delete Selected");
  });
  help_menu->addAction("About MeshX", this, [this] {
    QMessageBox::about(this, "About MeshX",
                       "MeshX 0.1.0<br>CAD to Watertight DAGMC (.h5m) Converter.");
  });
}

void MainWindow::refresh_icons() {
  const QColor col = icon_color_for_theme(theme_);
  setWindowIcon(make_icon(IconId::AppLogo, col, 32));
  const std::pair<QAction*, IconId> act_icons[] = {
      {act_import_, IconId::Import}, {act_open_proj_, IconId::Open}, {act_save_proj_, IconId::Save}, {act_save_proj_as_, IconId::Save}, {act_undo_, IconId::Undo}, {act_redo_, IconId::Redo}, {act_run_, IconId::RunAll}, {act_verify_, IconId::Verify},
      {act_export_, IconId::Export}, {act_fit_, IconId::FitView}, {act_edges_, IconId::ShadedEdges}, {act_shaded_, IconId::Shaded}, {act_wire_, IconId::Wireframe}, {act_xray_, IconId::XRay}, {act_vol_edges_, IconId::VolumeEdges}, {act_poor_markers_, IconId::PoorMarkers}, {act_grid_, IconId::Grid},
      {act_ortho_, IconId::Ortho}, {act_theme_, IconId::ThemeToggle}, {act_cancel_, IconId::Cancel}, {act_fem_mesh_, IconId::FemMesh}, {act_fem_verify_, IconId::Verify}, {act_fem_export_, IconId::Export}, {act_delete_, IconId::Trash},
  };
  for (const auto& [a, id] : act_icons) if (a) a->setIcon(make_icon(id, col, 26));
  if (btn_color_by_) btn_color_by_->setIcon(make_icon(IconId::ColorBy, col, 26));
  if (btn_clip_) btn_clip_->setIcon(make_icon(IconId::ClipPlane, col, 26));
  if (btn_pick_mouse_) btn_pick_mouse_->setIcon(make_icon(IconId::MouseCursor, col, 26));
  if (btn_pick_vol_) btn_pick_vol_->setIcon(make_icon(IconId::PickVolume, col, 26));
  if (btn_pick_surf_) btn_pick_surf_->setIcon(make_icon(IconId::PickSurface, col, 26));
  if (btn_pick_edge_) btn_pick_edge_->setIcon(make_icon(IconId::PickEdge, col, 26));
  if (btn_pick_meas_) btn_pick_meas_->setIcon(make_icon(IconId::Measure, col, 26));
  if (cancel_btn_) cancel_btn_->setIcon(make_icon(IconId::Cancel, col, 16));
  if (cwd_btn_) cwd_btn_->setIcon(make_icon(IconId::Open, col, 14));
  if (workbench_combo_) {
    workbench_combo_->setItemIcon(0, make_icon(IconId::Facet, col, 14));
    workbench_combo_->setItemIcon(1, make_icon(IconId::FemMesh, col, 14));
  }
  if (fem_pipeline_) fem_pipeline_->refresh_icons(col);
  if (main_toolbar_ && main_toolbar_->layout()) main_toolbar_->layout()->setContentsMargins(2, 2, 2, 2);
}

void MainWindow::add_recent_file(const QString& path) {
  if (path.isEmpty()) return;
  QSettings settings("meshx", "meshx-gui");
  QStringList list = settings.value("recentFiles").toStringList();
  list.removeAll(path); list.prepend(path);
  if (list.size() > 8) list.resize(8);
  settings.setValue("recentFiles", list);
  rebuild_recent_menu();
}

void MainWindow::rebuild_recent_menu() {
  if (!recent_menu_) return;
  recent_menu_->clear();
  const QStringList list = QSettings("meshx", "meshx-gui").value("recentFiles").toStringList();
  if (list.isEmpty()) { recent_menu_->addAction("(No recent files)")->setEnabled(false); return; }
  for (const QString& p : list) recent_menu_->addAction(p, this, [this, p] { open_cad_file(p); });
}

void MainWindow::reset_workspace_layout() {
  if (tree_dock_) tree_dock_->show();
  if (pipe_dock_) pipe_dock_->show();
  if (cmd_dock_) cmd_dock_->show();
  resizeDocks({tree_dock_, pipe_dock_}, {305, 295}, Qt::Horizontal);
  resizeDocks({cmd_dock_}, {305}, Qt::Vertical);
  if (right_split_) {
    const int rh = right_split_->height() > 340 ? right_split_->height() : 800;
    right_split_->setSizes({std::max(160, rh - 309), 305});
  }
}

}  // namespace meshx::gui
