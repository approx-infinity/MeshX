// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/main_window.hpp"

#include <QApplication>
#include <QCloseEvent>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QMimeData>
#include <QSettings>
#include <QStatusBar>
#include <QUndoCommand>

#include "meshx/gui/agent_bridge.hpp"
#include "meshx/gui/command_exec.hpp"
#include "meshx/gui/ui_components.hpp"

namespace meshx::gui {

namespace {
bool is_supported_cad_extension(const QString& path) {
  static const QStringList kExts = {
      "step", "stp", "iges", "igs", "brep", "py",
      "h5m",  "exo", "e", "msh", "vtk",  "stl", "obj",  "off", "ply"};
  return kExts.contains(QFileInfo(path).suffix().toLower());
}
}  // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
  setWindowTitle("MeshX[*]");
  resize(1600, 900);
  setMinimumSize(1100, 700);
  setAcceptDrops(true);

  viewport_ = new ViewportWidget(this);
  setCentralWidget(viewport_);
  toast_ = new Toast(viewport_);

  setup_menus_and_toolbar();
  setup_docks();
  setup_status_bar();

  // Single source of truth for selection and visibility (GUI-2.1, GUI-3.4)
  connect(&app_state_, &AppState::selection_changed, this,
          [this](const SelectionState& sel) {
            if (!sel.surfaces.empty()) {
              const std::uint32_t sid = *sel.surfaces.begin();
              viewport_->set_selected_surface(sid);
              update_surface_properties(sid);
              if (fem_explorer_) fem_explorer_->sync_selection({}, sid);
            } else {
              viewport_->set_selected_volumes(sel.volumes);
              sync_selection_to_tree(sel.volumes);
              update_properties_panel(sel.volumes);
              if (fem_explorer_) fem_explorer_->sync_selection(sel.volumes, 0);
            }
            sync_fem_selection();
            update_status_badges();
          });
  connect(&app_state_, &AppState::visibility_changed, this,
          [this](const std::set<std::uint32_t>& hidden) {
            viewport_->set_hidden_volumes(hidden);
            sync_visibility_to_tree(hidden);
            apply_tree_filter();
            mark_dirty();
          });

  connect(viewport_, &ViewportWidget::selection_changed, &app_state_,
          &AppState::select_volumes);
  connect(viewport_, &ViewportWidget::surface_selected, &app_state_,
          &AppState::select_surface);
  connect(viewport_, &ViewportWidget::visibility_changed, &app_state_,
          &AppState::set_hidden);
  connect(viewport_, &ViewportWidget::cursor_world_moved, this,
          [this](bool valid, Vec3 p) {
            if (!coords_lbl_) return;
            coords_lbl_->setText(valid ? QString("  XYZ: (%1, %2, %3)  ")
                                             .arg(p.x, 0, 'f', 2)
                                             .arg(p.y, 0, 'f', 2)
                                             .arg(p.z, 0, 'f', 2)
                                       : QString("  XYZ: (—, —, —)  "));
          });
  connect(viewport_, &ViewportWidget::assign_material_requested, this, [this](const std::set<std::uint32_t>& ids) {
    if (ids.empty() || worker_) return;
    app_state_.select_volumes(ids);
    if (pipe_dock_) pipe_dock_->show();
    if (props_panel_) props_panel_->setFocus();
  });
  connect(viewport_, &ViewportWidget::pick_mode_changed, this, [this](int m) {
    if (pick_group_ && pick_group_->button(m)) {
      pick_group_->blockSignals(true); pick_group_->button(m)->setChecked(true); pick_group_->blockSignals(false);
    }
    update_status_badges();
  });

  QSettings settings("meshx", "meshx-gui");
  apply_theme(settings.value("theme", "light").toString() == "dark" ? ThemeMode::Dark : ThemeMode::Light);
  const WorkbenchMode saved_wb = (settings.value("workbench", "dagmc").toString() == "fem")
                                     ? WorkbenchMode::Fem : WorkbenchMode::Dagmc;
  app_state_.set_workbench(saved_wb);
  sync_workbench_ui(saved_wb);
  if (settings.contains("geometry")) restoreGeometry(settings.value("geometry").toByteArray());
  if (settings.contains("windowState_v10")) {
    restoreState(settings.value("windowState_v10").toByteArray());
    if (right_split_ && settings.contains("rightSplitter_v10")) right_split_->restoreState(settings.value("rightSplitter_v10").toByteArray());
  } else reset_workspace_layout();
  refresh_volume_tree();
  refresh_pipeline_cards();
  update_status_badges();
  agent_bridge_ = new AgentBridge(this, this);
}

MainWindow::~MainWindow() {
  if (worker_) { worker_->request_cancel(); worker_->wait(); }
}

void MainWindow::closeEvent(QCloseEvent* event) {
  if (isWindowModified() && !qApp->platformName().contains("offscreen")) {
    auto dlg = create_unsaved_changes_dialog(this);
    const int ans = dlg->exec();
    if (ans == QMessageBox::Cancel) {
      event->ignore();
      return;
    }
    if (ans == QMessageBox::Save) on_save_project();
  }
  QSettings settings("meshx", "meshx-gui");
  settings.setValue("theme", theme_ == ThemeMode::Dark ? "dark" : "light");
  settings.setValue("workbench", app_state_.workbench() == WorkbenchMode::Fem ? "fem" : "dagmc");
  settings.setValue("geometry", saveGeometry());
  settings.setValue("windowState_v10", saveState());
  if (right_split_) settings.setValue("rightSplitter_v10", right_split_->saveState());
  QMainWindow::closeEvent(event);
}

void MainWindow::refresh_snapshot() {
  snapshot_.volumes = project_.volumes();
  snapshot_.surfaces = project_.surfaces();
  snapshot_.vol_mesh_sizes = project_.volume_mesh_sizes();
  snapshot_.surf_mesh_sizes = project_.surface_mesh_sizes();
  snapshot_.curve_mesh_sizes = project_.curve_mesh_sizes();
  snapshot_.sidesets = project_.sidesets();
  snapshot_.nodesets = project_.nodesets();
  snapshot_.has_geometry = project_.has_geometry();
  snapshot_.has_facets = project_.has_facets();
  snapshot_.triangle_count =
      snapshot_.has_facets ? project_.mesh_buffer().triangles.size() : 0;
  snapshot_.tet_count = snapshot_.has_facets ? project_.tetrahedra_count() : 0;
  snapshot_.source_unit_name = std::string(unit_name(project_.source_unit()));
  snapshot_.unit_scale = project_.unit_scale();
  ++snapshot_.revision;
  if (props_panel_) props_panel_->set_project_summary(snapshot_);
  sync_fem_snapshot();
  sync_import_unit_ui();
  rebuild_override_chips();
  refresh_pipeline_cards();
  update_status_badges();
}

void MainWindow::refresh_viewport(bool fit_camera) {
  if (snapshot_.has_facets) viewport_->set_scene(project_.mesh_buffer(), snapshot_.volumes, snapshot_.surfaces, fit_camera);
  else viewport_->set_scene(api::MeshBuffer{}, {}, {}, false);
}

void MainWindow::refresh_viewport_colors() {
  if (snapshot_.has_facets) {
    viewport_->update_attributes(snapshot_.volumes, snapshot_.surfaces);
  }
}

void MainWindow::set_busy(bool busy, const QString& label, bool cancellable, bool determinate) {
  act_import_->setEnabled(!busy);
  act_open_proj_->setEnabled(!busy);
  act_save_proj_->setEnabled(!busy);
  act_save_proj_as_->setEnabled(!busy);
  act_run_->setEnabled(!busy);
  act_verify_->setEnabled(!busy);
  act_export_->setEnabled(!busy);
  act_cancel_->setEnabled(busy && cancellable);
  progress_bar_->setVisible(busy);
  cancel_btn_->setVisible(busy && cancellable);
  progress_bar_->setRange(0, (!busy || determinate) ? 100 : 0);
  if (busy && determinate) progress_bar_->setValue(0);
  show_status_text(busy ? label : "Ready");
}

void MainWindow::run_async_task(const QString& label,
                                PipelineWorker::TaskFn task,
                                std::function<void(bool, const QString&)> on_done,
                                bool cancellable,
                                bool determinate) {
  if (worker_) {
    command_dock_->log_error("Another operation is already running.");
    return;
  }
  set_busy(true, label, cancellable, determinate);
  worker_ = new PipelineWorker(std::move(task), this);
  connect(worker_, &PipelineWorker::progress_changed, this,
          [this](int pct, const QString& msg) {
            if (progress_bar_->maximum() > 0) progress_bar_->setValue(pct);
            if (!msg.isEmpty()) show_status_text(msg);
          });
  connect(worker_, &PipelineWorker::finished_status, this,
          [this, on_done = std::move(on_done)](bool ok, const QString& err) {
            worker_->deleteLater();
            worker_ = nullptr;
            set_busy(false);
            refresh_snapshot();
            on_done(ok, err);
            refresh_pipeline_cards();
            if (ok) run_next_queued_command();
            else pending_commands_.clear();
            emit async_task_finished(ok, err);
          });
  worker_->start();
}

void MainWindow::enqueue_commands(const QStringList& commands) {
  pending_commands_.append(commands);
  if (!worker_) run_next_queued_command();
}

void MainWindow::run_next_queued_command() {
  while (!worker_ && !pending_commands_.isEmpty()) {
    execute_command(pending_commands_.takeFirst(), false);
  }
}

void MainWindow::open_cad_file(const QString& path, const QString& source_unit) {
  if (!is_supported_cad_extension(path)) {
    command_dock_->log_error("Unsupported file extension: " + path);
    return;
  }
  const QString eff_unit = !source_unit.isEmpty()
                               ? source_unit
                               : QString::fromStdString(settings_.source_unit);
  if (QFileInfo(path).suffix().toLower() == "py") {
    open_python_cad_file(path, QString(), eff_unit);
    return;
  }
  last_import_path_ = path;
  add_recent_file(path);
  QString cmd = "import " + quote_command_arg(path);
  if (!eff_unit.isEmpty()) cmd += " " + quote_command_arg(eff_unit);
  on_step_started(pipeline_state_, StepId::Import);
  refresh_pipeline_cards();
  auto timer = std::make_shared<QElapsedTimer>();
  timer->start();
  run_async_task(
      "Importing " + path + "...",
      [this, p = path.toStdString(), u = eff_unit.toStdString()](ProgressSink, CancelToken) -> Status {
        return project_.import_cad(p, u);
      },
      [this, path, cmd, timer](bool ok, const QString& err) {
        const double secs = static_cast<double>(timer->elapsed()) / 1000.0;
        if (!ok) {
          on_step_finished(pipeline_state_, StepId::Import, false, secs, err.toStdString());
          command_dock_->log_error("Import failed: " + err);
          command_dock_->echo_command(cmd, false);
          return;
        }
        project_.assign_from_cad_names();
        watertight_state_ = -1;
        issue_entities_.clear();
        mark_dirty();
        refresh_snapshot();
        on_step_finished(pipeline_state_, StepId::Import, true, secs,
                         std::to_string(snapshot_.volumes.size()) + " volume(s), " +
                             std::to_string(snapshot_.surfaces.size()) + " surface(s)");
        refresh_volume_tree();
        command_dock_->echo_command(cmd, true);
        command_dock_->log_info(QString("Imported %1 (%2 volumes)")
                                    .arg(path).arg(snapshot_.volumes.size()));
        show_status_text(QString("Loaded %1 volume(s)").arg(snapshot_.volumes.size()));
        if (snapshot_.has_geometry) {
          next_facet_is_preview_ = true;
          pending_commands_.prepend("facet");
        } else {
          on_step_finished(pipeline_state_, StepId::Facet, true, 0.0,
                           std::to_string(snapshot_.triangle_count) + " tris (mesh)", false, false);
          refresh_viewport(/*fit_camera=*/true);
        }
      });
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
  for (const QUrl& u : event->mimeData()->urls()) {
    if (is_supported_cad_extension(u.toLocalFile())) {
      event->acceptProposedAction();
      return;
    }
  }
}

void MainWindow::dropEvent(QDropEvent* event) {
  QStringList cmds;
  for (const QUrl& u : event->mimeData()->urls()) {
    const QString f = u.toLocalFile();
    if (is_supported_cad_extension(f)) cmds.append("import " + quote_command_arg(f));
  }
  if (!cmds.isEmpty()) enqueue_commands(cmds);
}

void MainWindow::on_import() {
  const QStringList paths = open_files_dialog(
      this, "Import CAD, Python Script, Mesh, or DAGMC File(s)",
      "All Supported (*.step *.stp *.iges *.igs *.brep *.py *.h5m *.exo *.e *.msh *.vtk *.stl *.obj *.off *.ply);;"
      "CAD B-Rep (*.step *.stp *.iges *.igs *.brep);;"
      "Python CAD — CadQuery / Paramak (*.py);;"
      "Mesh, DAGMC & Exodus (*.h5m *.exo *.e *.msh *.vtk *.stl *.obj *.off *.ply);;All Files (*)");
  QStringList cmds;
  for (const QString& p : paths) cmds.append("import " + quote_command_arg(p));
  if (!cmds.isEmpty()) enqueue_commands(cmds);
}

void MainWindow::on_export_volume_mesh() {
  const QString path = save_file_dialog(
      this, "Export Conformal 3D Volume Mesh", "model.msh",
      "Gmsh Mesh (*.msh);;Volumetric H5M (*.h5m);;VTK Unstructured Grid (*.vtk)");
  if (path.isEmpty()) return;
  execute_command("exportmesh " + quote_command_arg(path), false);
}

void MainWindow::rebuild_override_chips() {
  if (!override_chips_lay_ || !local_override_lbl_) return;
  while (QLayoutItem* item = override_chips_lay_->takeAt(0)) {
    if (QWidget* w = item->widget()) w->deleteLater();
    delete item;
  }
  const std::size_t n = snapshot_.vol_mesh_sizes.size() + snapshot_.surf_mesh_sizes.size();
  local_override_lbl_->setText(QString("%1 active override(s) — edit in Properties").arg(n));
  auto add_chip = [this](const QString& label, const QString& clear_cmd) {
    auto* row = new QWidget(override_chips_box_);
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(2, 1, 2, 1); h->setSpacing(4);
    auto* lbl = new QLabel(label, row); lbl->setProperty("role", "mono");
    auto* del_btn = new QToolButton(row); del_btn->setText("×");
    del_btn->setToolTip(tr("Remove this local mesh size override"));
    del_btn->setAccessibleName(tr("Remove this local mesh size override"));
    connect(del_btn, &QToolButton::clicked, this, [this, clear_cmd] { execute_command(clear_cmd, false); });
    h->addWidget(lbl, 1); h->addWidget(del_btn);
    override_chips_lay_->addWidget(row);
  };
  for (const auto& [vid, ov] : snapshot_.vol_mesh_sizes) {
    add_chip(QString("Vol #%1: min=%2 max=%3").arg(vid).arg(ov.min_size).arg(ov.max_size), QString("meshsize vol %1 0 0").arg(vid));
  }
  for (const auto& [sid, ov] : snapshot_.surf_mesh_sizes) {
    add_chip(QString("Surf #%1: min=%2 max=%3").arg(sid).arg(ov.min_size).arg(ov.max_size), QString("meshsize surf %1 0 0").arg(sid));
  }
}

void MainWindow::run_from_step(StepId start_step) {
  QStringList cmds;
  if (static_cast<int>(start_step) <= static_cast<int>(StepId::Heal) && snapshot_.has_geometry) cmds.append("heal");
  if (static_cast<int>(start_step) <= static_cast<int>(StepId::Imprint) && snapshot_.has_geometry) cmds.append("imprint");
  if (static_cast<int>(start_step) <= static_cast<int>(StepId::Facet) && snapshot_.has_geometry) cmds.append("facet");
  if (static_cast<int>(start_step) <= static_cast<int>(StepId::Verify)) cmds.append("verify");
  if (!cmds.isEmpty()) enqueue_commands(cmds);
}

void MainWindow::run_openmc_verify_cmd(std::size_t particles,
                                       std::size_t vol_samples,
                                       const QString& python_hint,
                                       const QString& raw_cmd,
                                       bool from_console) {
  auto timer = std::make_shared<QElapsedTimer>();
  timer->start();
  auto holder = std::make_shared<api::OpenmcVerifySummary>();
  const std::string py_s = python_hint.toStdString();
  run_async_task(
      "Running OpenMC neutronics validation...",
      [this, particles, vol_samples, py_s, holder](ProgressSink sink, CancelToken cancel) -> Status {
        auto res = project_.verify_openmc(particles, vol_samples, py_s, sink, cancel);
        if (res.is_err()) return Status::err(res.error().code, res.error().message);
        *holder = std::move(res.value());
        return Status::ok();
      },
      [this, raw_cmd, from_console, holder, timer](bool ok, const QString& err) {
        const double secs = static_cast<double>(timer->elapsed()) / 1000.0;
        if (!ok) {
          command_dock_->log_error(QString("OpenMC validation failed (%1 s): %2").arg(secs, 0, 'f', 2).arg(err));
          if (!from_console) command_dock_->echo_command(raw_cmd, false);
          return;
        }
        command_dock_->log_info(QString::fromStdString(holder->text_report));
        if (!holder->issues.empty()) {
          api::VerifySummary vs;
          vs.passed = holder->passed;
          vs.watertight = holder->lost_particles == 0;
          vs.total_volumes = snapshot_.volumes.size();
          vs.total_surfaces = snapshot_.surfaces.size();
          vs.total_triangles = snapshot_.triangle_count;
          vs.total_ray_leaks = holder->lost_particles;
          vs.text_report = holder->text_report;
          vs.issues = holder->issues;
          command_dock_->set_verify_summary(vs, snapshot_.volumes);
        }
        refresh_viewport(false);
        if (cmd_dock_) cmd_dock_->show();
        if (toast_) {
          toast_->show_message(holder->passed
                                   ? QString("OpenMC validation passed (%1 particles, 0 lost)")
                                         .arg(holder->particles_simulated)
                                   : QString("OpenMC validation failed (%1 lost particles)")
                                         .arg(holder->lost_particles),
                               !holder->passed);
        }
        if (!from_console) command_dock_->echo_command(raw_cmd, true);
      },
      true, false);
}

void MainWindow::show_status_text(const QString& msg) {
  if (status_msg_lbl_) status_msg_lbl_->setText("  " + msg);
}

void MainWindow::update_status_badges() {
  if (problems_lbl_) {
    problems_lbl_->setText(QString("  %1 Error(s) | %2 Warning(s)  ").arg(problem_errors_).arg(problem_warnings_));
  }
  if (sel_lbl_) {
    const auto& s = app_state_.selection();
    if (!s.surfaces.empty()) sel_lbl_->setText(QString("  Sel: Surface #%1  ").arg(*s.surfaces.begin()));
    else sel_lbl_->setText(QString("  Sel: %1 vol(s)  ").arg(s.volumes.size()));
  }
  if (tris_lbl_) tris_lbl_->setText(QString("  %1 tris  ").arg(snapshot_.triangle_count));
  if (watertight_badge_) {
    if (watertight_state_ == 1) watertight_badge_->set_status("Watertight: Yes", "pass");
    else if (watertight_state_ == 0) watertight_badge_->set_status("Watertight: No", "error");
    else watertight_badge_->set_status("Unverified", "muted");
  }
  update_cwd_indicator();
}

void MainWindow::mark_dirty(bool dirty) { setWindowModified(dirty); }

namespace {
class LambdaUndoCommand : public QUndoCommand {
 public:
  LambdaUndoCommand(const QString& text, std::function<void()> undo_fn, std::function<void()> redo_fn)
      : QUndoCommand(text), undo_fn_(std::move(undo_fn)), redo_fn_(std::move(redo_fn)) {}
  void undo() override { if (undo_fn_) undo_fn_(); }
  void redo() override {
    if (first_) { first_ = false; return; }
    if (redo_fn_) redo_fn_();
  }
 private:
  std::function<void()> undo_fn_;
  std::function<void()> redo_fn_;
  bool first_ = true;
};
}  // namespace

void MainWindow::push_metadata_undo(const QString& text,
                                    std::function<void()> undo_fn,
                                    std::function<void()> redo_fn) {
  undo_stack_.push(new LambdaUndoCommand(text, std::move(undo_fn), std::move(redo_fn)));
}

void MainWindow::apply_theme(ThemeMode mode) {
  theme_ = mode;
  apply_application_theme(mode);
  viewport_->set_dark_theme(mode == ThemeMode::Dark);
  act_theme_->setText(mode == ThemeMode::Dark ? "Light Mode" : "Dark Mode");
  refresh_icons();
  if (materials_panel_) materials_panel_->refresh(snapshot_.volumes);
}

void MainWindow::on_heal() { execute_command("heal " + QString::number(settings_.heal_tol, 'g', 8), false); }
void MainWindow::on_imprint() {
  execute_command("imprint " + QString::number(settings_.imprint_fuzzy, 'g', 8) + " " +
                      QString::fromStdString(settings_.overlaps), false);
}
void MainWindow::on_facet() {
  if (settings_.graveyard) {
    execute_command(QString("graveyard %1 %2").arg(settings_.gy_margin).arg(settings_.gy_thickness), false);
  }
  execute_command(QString("facet %1 %2 %3 %4").arg(settings_.deflection, 0, 'g', 6)
                      .arg(settings_.angular_deg, 0, 'g', 4)
                      .arg(settings_.min_size, 0, 'g', 6)
                      .arg(settings_.max_size, 0, 'g', 6), false);
}
void MainWindow::on_verify() { execute_command("verify " + QString::number(settings_.ray_samples), false); }
void MainWindow::on_verify_openmc() {
  const int parts = openmc_particles_ ? openmc_particles_->value() : 10000;
  execute_command("verify_openmc " + QString::number(parts), false);
}
void MainWindow::on_run_all() {
  if (!snapshot_.has_geometry && !snapshot_.has_facets) on_import();
  else execute_command("run_all", false);
}
void MainWindow::on_toggle_theme() {
  execute_command(theme_ == ThemeMode::Light ? "theme dark" : "theme light", false);
}

}  // namespace meshx::gui
