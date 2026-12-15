// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/main_window.hpp"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QStatusBar>
#include <QStyle>
#include <QTextStream>
#include <QToolButton>

#include <algorithm>

#include "meshx/gui/command_exec.hpp"
#include "meshx/gui/icons.hpp"
#include "meshx/gui/ui_components.hpp"

namespace meshx::gui {

void MainWindow::open_project_dir(const QString& dir_path) {
  if (dir_path.isEmpty() || worker_) return;
  const Status st = project_.load(dir_path.toStdString());
  if (st.is_err()) {
    command_dock_->log_error("Failed to open project: " +
                             QString::fromStdString(st.error().message));
    return;
  }
  current_project_dir_ = dir_path;
  QSettings sidecar(dir_path + "/gui_state.ini", QSettings::IniFormat);
  settings_.heal_tol = sidecar.value("heal_tol", settings_.heal_tol).toDouble();
  settings_.imprint_fuzzy = sidecar.value("imprint_fuzzy", settings_.imprint_fuzzy).toDouble();
  settings_.overlaps =
      sidecar.value("overlaps", QString::fromStdString(settings_.overlaps)).toString().toStdString();
  settings_.deflection = sidecar.value("deflection", settings_.deflection).toDouble();
  settings_.angular_deg = sidecar.value("angular_deg", settings_.angular_deg).toDouble();
  settings_.min_size = sidecar.value("min_size", settings_.min_size).toDouble();
  settings_.max_size = sidecar.value("max_size", settings_.max_size).toDouble();
  settings_.mesher =
      sidecar.value("mesher", QString::fromStdString(settings_.mesher)).toString().toStdString();
  settings_.gmsh_algo_2d = sidecar.value("gmsh_algo_2d", settings_.gmsh_algo_2d).toInt();
  settings_.gmsh_algo_3d = sidecar.value("gmsh_algo_3d", settings_.gmsh_algo_3d).toInt();
  settings_.gmsh_threads = sidecar.value("gmsh_threads", settings_.gmsh_threads).toInt();
  settings_.volume_tets = sidecar.value("volume_tets", settings_.volume_tets).toBool();
  settings_.ray_samples =
      static_cast<std::size_t>(sidecar.value("ray_samples", QVariant::fromValue(settings_.ray_samples)).toULongLong());
  settings_.graveyard = sidecar.value("graveyard", settings_.graveyard).toBool();
  settings_.gy_margin = sidecar.value("gy_margin", settings_.gy_margin).toDouble();
  settings_.gy_thickness = sidecar.value("gy_thickness", settings_.gy_thickness).toDouble();

  std::set<std::uint32_t> hidden;
  for (const QString& s : sidecar.value("hidden_volumes").toStringList()) {
    hidden.insert(s.toUInt());
  }

  sync_widgets_from_settings();
  refresh_snapshot();
  refresh_volume_tree();
  app_state_.set_hidden(hidden);
  mark_dirty(false);
  command_dock_->log_info("Opened project: " + dir_path);
  show_status_text("Opened project " + dir_path);
  if (snapshot_.has_geometry && !snapshot_.has_facets) {
    pending_commands_.prepend("facet");
    run_next_queued_command();
  } else {
    refresh_viewport(/*fit_camera=*/true);
  }
}

void MainWindow::save_project_dir(const QString& dir_path) {
  if (dir_path.isEmpty() || worker_) return;
  const Status st = project_.save(dir_path.toStdString());
  if (st.is_err()) {
    command_dock_->log_error("Failed to save project: " +
                             QString::fromStdString(st.error().message));
    return;
  }
  current_project_dir_ = dir_path;
  QSettings sidecar(dir_path + "/gui_state.ini", QSettings::IniFormat);
  sidecar.setValue("heal_tol", settings_.heal_tol);
  sidecar.setValue("imprint_fuzzy", settings_.imprint_fuzzy);
  sidecar.setValue("overlaps", QString::fromStdString(settings_.overlaps));
  sidecar.setValue("deflection", settings_.deflection);
  sidecar.setValue("angular_deg", settings_.angular_deg);
  sidecar.setValue("min_size", settings_.min_size);
  sidecar.setValue("max_size", settings_.max_size);
  sidecar.setValue("mesher", QString::fromStdString(settings_.mesher));
  sidecar.setValue("gmsh_algo_2d", settings_.gmsh_algo_2d);
  sidecar.setValue("gmsh_algo_3d", settings_.gmsh_algo_3d);
  sidecar.setValue("gmsh_threads", settings_.gmsh_threads);
  sidecar.setValue("volume_tets", settings_.volume_tets);
  sidecar.setValue("ray_samples", QVariant::fromValue<qulonglong>(settings_.ray_samples));
  sidecar.setValue("graveyard", settings_.graveyard);
  sidecar.setValue("gy_margin", settings_.gy_margin);
  sidecar.setValue("gy_thickness", settings_.gy_thickness);

  QStringList hidden_list;
  for (std::uint32_t vid : app_state_.selection().hidden) {
    hidden_list.append(QString::number(vid));
  }
  sidecar.setValue("hidden_volumes", hidden_list);
  sidecar.sync();
  mark_dirty(false);
  command_dock_->log_info("Saved project: " + dir_path);
  show_status_text("Saved project " + dir_path);
}

void MainWindow::on_open_project() {
  const QString dir = choose_dir_dialog(this, "Open MeshX Project Folder");
  if (!dir.isEmpty()) open_project_dir(dir);
}

void MainWindow::on_save_project() {
  if (current_project_dir_.isEmpty()) on_save_project_as();
  else save_project_dir(current_project_dir_);
}

void MainWindow::on_save_project_as() {
  const QString dir = choose_dir_dialog(this, "Save MeshX Project Folder");
  if (!dir.isEmpty()) save_project_dir(dir);
}

void MainWindow::on_export_h5m() {
  QDialog dlg(this);
  dlg.setWindowTitle("Export DAGMC .h5m — Preflight & Mesh Settings");
  auto* form = new QFormLayout(&dlg);
  form->setContentsMargins(10, 10, 10, 10);
  form->setVerticalSpacing(5);
  form->setHorizontalSpacing(10);

  std::size_t un_cnt = 0;
  for (const auto& v : snapshot_.volumes) if (v.material.empty()) ++un_cnt;
  const bool verify_ok = (pipeline_state_[StepId::Verify].status == StepStatus::Done);
  const bool facet_ok = (pipeline_state_[StepId::Facet].status == StepStatus::Done);

  form->addRow("Preflight — Verify:",
               new Badge(verify_ok ? "Watertight Verified" : "Stale / Unverified",
                         verify_ok ? "pass" : "warn", &dlg));
  form->addRow("Preflight — Materials:",
               new Badge(un_cnt == 0 ? "All Volumes Assigned"
                                     : QString("%1 Unassigned Volume(s)").arg(un_cnt),
                         un_cnt == 0 ? "pass" : "warn", &dlg));
  form->addRow("Preflight — Graveyard:",
               new Badge(settings_.graveyard ? "Enabled" : "Disabled (Optional)",
                         settings_.graveyard ? "pass" : "info", &dlg));
  form->addRow("Preflight — Facets:",
               new Badge(facet_ok ? "Final Facets Ready" : "Preview / Stale Facets",
                         facet_ok ? "pass" : "warn", &dlg));
  form->addRow("Preflight — Mesher:",
               new Badge(settings_.mesher == "gmsh" ? "Gmsh (Conformal 2D)" : "OCCT TKMesh",
                         "info", &dlg));
  form->addRow("Preflight — 3D Tets:",
               new Badge(snapshot_.tet_count > 0
                             ? QString("%1 tetrahedra (Conformal)").arg(snapshot_.tet_count)
                             : (settings_.volume_tets ? "Will generate 3D tets" : "Surface only"),
                         snapshot_.tet_count > 0 ? "pass" : "info", &dlg));

  auto* min_sb = new QDoubleSpinBox(&dlg);
  min_sb->setDecimals(5); min_sb->setRange(0.0, 1e5); min_sb->setValue(settings_.min_size);
  auto* max_sb = new QDoubleSpinBox(&dlg);
  max_sb->setDecimals(5); max_sb->setRange(0.0, 1e5); max_sb->setValue(settings_.max_size);
  auto* defl_sb = new QDoubleSpinBox(&dlg);
  defl_sb->setDecimals(6); defl_sb->setRange(0.0, 10.0); defl_sb->setValue(settings_.deflection);
  auto* ang_sb = new QDoubleSpinBox(&dlg);
  ang_sb->setRange(1.0, 60.0); ang_sb->setValue(settings_.angular_deg);

  auto* refacet_cb = new QCheckBox("Re-facet with these mesh sizes before export", &dlg);
  refacet_cb->setChecked(project_.has_geometry());
  refacet_cb->setEnabled(project_.has_geometry());
  auto* vtk_cb = new QCheckBox("Also export companion .vtk mesh", &dlg);
  auto* msh_cb = new QCheckBox("Also export conformal 3D .msh (Gmsh/MOOSE)", &dlg);
  msh_cb->setChecked(settings_.volume_tets);
  auto* tet_h5m_cb = new QCheckBox("Also export volumetric Tet4 .h5m (*_tet.h5m)", &dlg);
  tet_h5m_cb->setChecked(settings_.volume_tets);
  form->addRow("Min mesh size (0=auto):", min_sb); form->addRow("Max mesh size (0=auto):", max_sb);
  form->addRow("Deflection (0=auto):", defl_sb); form->addRow("Angular (deg):", ang_sb);
  form->addRow(refacet_cb); form->addRow(vtk_cb); form->addRow(msh_cb); form->addRow(tet_h5m_cb);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
  if (auto* ok_btn = buttons->button(QDialogButtonBox::Ok)) {
    ok_btn->setProperty("primary", true); ok_btn->style()->unpolish(ok_btn); ok_btn->style()->polish(ok_btn);
  }
  connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
  form->addRow(buttons);
  center_compact_dialog(dlg, this, 400, 390);
  if (dlg.exec() != QDialog::Accepted) return;
  settings_.min_size = min_sb->value(); settings_.max_size = max_sb->value();
  settings_.deflection = defl_sb->value(); settings_.angular_deg = ang_sb->value();
  sync_widgets_from_settings();
  const QString path = save_file_dialog(this, "Export DAGMC .h5m", "model.h5m", "DAGMC H5M (*.h5m)");
  if (path.isEmpty()) return;
  QString exp_cmd = "export " + quote_command_arg(path);
  const QString stem = path.endsWith(".h5m", Qt::CaseInsensitive) ? path.left(path.size() - 4) : path;
  if (vtk_cb->isChecked()) exp_cmd += " --vtk " + quote_command_arg(stem + ".vtk");
  if (msh_cb->isChecked()) exp_cmd += " --msh " + quote_command_arg(stem + ".msh");
  if (tet_h5m_cb->isChecked()) exp_cmd += " --tet-h5m " + quote_command_arg(stem + "_tet.h5m");

  if (refacet_cb->isChecked() && project_.has_geometry()) {
    QStringList cmds;
    if (settings_.graveyard) {
      cmds.append(QString("graveyard %1 %2").arg(settings_.gy_margin).arg(settings_.gy_thickness));
    }
    cmds.append(QString("facet %1 %2 %3 %4 %5 %6")
                    .arg(settings_.deflection, 0, 'g', 6).arg(settings_.angular_deg, 0, 'g', 4)
                    .arg(settings_.min_size, 0, 'g', 6).arg(settings_.max_size, 0, 'g', 6)
                    .arg(QString::fromStdString(settings_.mesher))
                    .arg(settings_.volume_tets ? "tet" : "surf"));
    cmds.append(exp_cmd);
    enqueue_commands(cmds);
  } else {
    execute_command(exp_cmd, false);
  }
}

void MainWindow::on_save_recipe() {
  const QString path =
      save_file_dialog(this, "Save Pipeline Recipe", "recipe.yaml", "YAML Recipe (*.yaml *.yml)");
  if (path.isEmpty()) return;
  api::Recipe r;
  r.units = "cm";
  r.input_file = last_import_path_.isEmpty() ? "model.step" : last_import_path_.toStdString();
  r.do_heal = true;
  r.heal_tol = settings_.heal_tol;
  r.do_imprint = true;
  r.imprint_fuzzy = settings_.imprint_fuzzy;
  r.overlaps = settings_.overlaps;
  for (const auto& v : snapshot_.volumes) {
    if (!v.material.empty()) r.material_globs.emplace_back(v.name.empty() ? "*" : v.name, v.material);
  }
  r.add_graveyard = settings_.graveyard;
  r.graveyard_margin = settings_.gy_margin;
  r.graveyard_thickness = settings_.gy_thickness;
  r.deflection = settings_.deflection;
  r.angular_deg = settings_.angular_deg;
  r.mesher = settings_.mesher;
  r.gmsh_algorithm_2d = settings_.gmsh_algo_2d;
  r.gmsh_algorithm_3d = settings_.gmsh_algo_3d;
  r.gmsh_threads = settings_.gmsh_threads;
  r.volume_tets = settings_.volume_tets;
  r.ray_samples = settings_.ray_samples;
  r.output_h5m = "model.h5m";
  const Status st = api::save_recipe_file(r, path.toStdString());
  if (st.is_err()) {
    command_dock_->log_error("Cannot write recipe file: " + QString::fromStdString(st.error().message));
    return;
  }
  command_dock_->log_info("Saved recipe: " + path);
}

void MainWindow::on_open_recipe() {
  const QString path = open_file_dialog(
      this, "Open / Run Pipeline Recipe", "YAML Recipe (*.yaml *.yml);;All Files (*)");
  if (path.isEmpty()) return;
  auto res = api::load_recipe_file(path.toStdString());
  if (res.is_err()) {
    command_dock_->log_error("Cannot load recipe: " + QString::fromStdString(res.error().message));
    return;
  }
  const api::Recipe& r = res.value();
  settings_.heal_tol = r.heal_tol;
  settings_.imprint_fuzzy = r.imprint_fuzzy;
  settings_.overlaps = r.overlaps;
  settings_.graveyard = r.add_graveyard;
  settings_.gy_margin = r.graveyard_margin;
  settings_.gy_thickness = r.graveyard_thickness;
  settings_.deflection = r.deflection;
  settings_.angular_deg = r.angular_deg;
  settings_.mesher = r.mesher;
  settings_.gmsh_algo_2d = r.gmsh_algorithm_2d;
  settings_.gmsh_algo_3d = r.gmsh_algorithm_3d;
  settings_.gmsh_threads = r.gmsh_threads;
  settings_.volume_tets = r.volume_tets;
  settings_.ray_samples = r.ray_samples;
  sync_widgets_from_settings();
  command_dock_->log_info("Loaded recipe settings from: " + path);
  if (!r.input_file.empty() && QFile::exists(QString::fromStdString(r.input_file))) {
    open_cad_file(QString::fromStdString(r.input_file));
  }
}

void MainWindow::on_export_python() {
  const QString path =
      save_file_dialog(this, "Export Python Script", "convert_dagmc.py", "Python Script (*.py)");
  if (path.isEmpty()) return;
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
    command_dock_->log_error("Cannot write Python script: " + path);
    return;
  }
  QTextStream out(&f);
  out << "#!/usr/bin/env python3\nimport meshx\n\n";
  out << "proj = meshx.Project(units=\"cm\")\n";
  out << "proj.import_cad(\""
      << (last_import_path_.isEmpty() ? "model.step" : last_import_path_) << "\")\n";
  out << "proj.heal(tolerance=" << settings_.heal_tol << ")\n";
  out << "proj.imprint(fuzzy=" << settings_.imprint_fuzzy
      << ", overlaps=\"" << QString::fromStdString(settings_.overlaps) << "\")\n";
  for (const auto& v : snapshot_.volumes) {
    if (!v.material.empty()) {
      out << "proj.assign_material([" << v.id << "], \""
          << QString::fromStdString(v.material) << "\")\n";
    }
  }
  if (settings_.graveyard) {
    out << "proj.enable_graveyard(margin_fraction=" << settings_.gy_margin
        << ", thickness=" << settings_.gy_thickness << ")\n";
  }
  out << "proj.facet(deflection=" << settings_.deflection
      << ", angular_deg=" << settings_.angular_deg
      << ", mesher=\"" << QString::fromStdString(settings_.mesher)
      << "\", volume_tets=" << (settings_.volume_tets ? "True" : "False")
      << ", gmsh_algorithm_2d=" << settings_.gmsh_algo_2d
      << ", gmsh_algorithm_3d=" << settings_.gmsh_algo_3d << ")\n";
  out << "report = proj.verify(ray_samples=" << settings_.ray_samples << ")\n";
  out << "print(report.text_report)\n";
  out << "proj.export_dagmc(\"model.h5m\")\n";
  command_dock_->log_info("Exported Python script: " + path);
}

void MainWindow::sync_widgets_from_settings() {
  if (heal_tol_) heal_tol_->setValue(settings_.heal_tol);
  if (imprint_fuzzy_) imprint_fuzzy_->setValue(settings_.imprint_fuzzy);
  if (overlap_policy_) overlap_policy_->setCurrentText(QString::fromStdString(settings_.overlaps));
  if (graveyard_cb_) graveyard_cb_->setChecked(settings_.graveyard);
  if (graveyard_margin_sb_) graveyard_margin_sb_->setValue(settings_.gy_margin);
  if (graveyard_thick_sb_) graveyard_thick_sb_->setValue(settings_.gy_thickness);
  if (deflection_) deflection_->setValue(settings_.deflection);
  if (angular_deg_) angular_deg_->setValue(settings_.angular_deg);
  if (min_mesh_size_) min_mesh_size_->setValue(settings_.min_size);
  if (max_mesh_size_) max_mesh_size_->setValue(settings_.max_size);
  if (mesher_combo_) {
    const int idx = mesher_combo_->findData(QString::fromStdString(settings_.mesher));
    if (idx >= 0) { mesher_combo_->blockSignals(true); mesher_combo_->setCurrentIndex(idx); mesher_combo_->blockSignals(false); }
  }
  auto sync_algo = [](QComboBox* cb, int val, bool on) {
    if (!cb) return;
    cb->setEnabled(on);
    const int idx = cb->findData(val);
    if (idx >= 0) { cb->blockSignals(true); cb->setCurrentIndex(idx); cb->blockSignals(false); }
  };
  const bool is_gmsh = (settings_.mesher == "gmsh");
  sync_algo(gmsh_algo2d_combo_, settings_.gmsh_algo_2d, is_gmsh);
  sync_algo(gmsh_algo3d_combo_, settings_.gmsh_algo_3d, is_gmsh && settings_.volume_tets);
  if (gmsh_threads_sb_) {
    gmsh_threads_sb_->blockSignals(true);
    gmsh_threads_sb_->setValue(std::clamp(settings_.gmsh_threads, 1, 64));
    gmsh_threads_sb_->blockSignals(false);
  }
  if (fem_pipeline_) {
    fem_pipeline_->set_gmsh_threads(settings_.gmsh_threads);
    fem_pipeline_->set_gmsh_algorithm_2d(settings_.gmsh_algo_2d);
    fem_pipeline_->set_gmsh_algorithm_3d(settings_.gmsh_algo_3d);
  }
  if (fac_form_) {
    fac_form_->setRowVisible(gmsh_algo2d_combo_, is_gmsh);
    fac_form_->setRowVisible(gmsh_algo3d_combo_, is_gmsh);
    fac_form_->setRowVisible(gmsh_threads_sb_, is_gmsh);
  }
  if (volume_tets_cb_) {
    volume_tets_cb_->blockSignals(true); volume_tets_cb_->setChecked(settings_.volume_tets); volume_tets_cb_->blockSignals(false);
  }
  if (ray_samples_) ray_samples_->setValue(static_cast<int>(settings_.ray_samples));
}

void MainWindow::refresh_volume_tree() {
  if (!tree_model_ || !volume_tree_) return;
  QSet<std::uint32_t> expanded_vols;
  for (int i = 0; i < tree_proxy_->rowCount(); ++i) {
    const QModelIndex p_idx = tree_proxy_->index(i, 0);
    if (volume_tree_->isExpanded(p_idx)) {
      expanded_vols.insert(p_idx.data(EntityIdRole).toUInt());
    }
  }
  const std::map<std::string, QColor> custom_cols =
      materials_panel_ ? materials_panel_->material_colors() : std::map<std::string, QColor>{};
  tree_model_->set_snapshot(snapshot_, app_state_.selection().hidden, issue_entities_, custom_cols);
  for (std::uint32_t vid : expanded_vols) {
    const QModelIndex src = tree_model_->index_for_volume(vid);
    if (src.isValid()) volume_tree_->expand(tree_proxy_->mapFromSource(src));
  }
  sync_selection_to_tree(app_state_.selection().volumes);
  if (materials_panel_) materials_panel_->refresh(snapshot_.volumes);
  if (props_panel_) props_panel_->set_known_materials(tree_model_->known_materials());
  refresh_fem_views();
}

void MainWindow::sync_selection_to_tree(const std::set<std::uint32_t>& selected) {
  if (!volume_tree_ || !volume_tree_->selectionModel()) return;
  auto* sm = volume_tree_->selectionModel();
  sm->blockSignals(true); sm->clearSelection();
  for (std::uint32_t vid : selected) {
    const QModelIndex p = tree_proxy_->mapFromSource(tree_model_->index_for_volume(vid));
    if (p.isValid()) sm->select(p, QItemSelectionModel::Select | QItemSelectionModel::Rows);
  }
  sm->blockSignals(false);
}

void MainWindow::sync_visibility_to_tree(const std::set<std::uint32_t>& hidden) {
  if (tree_model_) tree_model_->set_hidden_volumes(hidden);
}

void MainWindow::update_properties_panel(const std::set<std::uint32_t>& selected) {
  if (!props_panel_) return;
  std::vector<api::VolumeSummary> vols;
  for (const auto& v : snapshot_.volumes) if (selected.count(v.id) != 0) vols.push_back(v);
  std::size_t adj = 0;
  for (const auto& s : snapshot_.surfaces) if (selected.count(s.fwd_vol) != 0 || selected.count(s.rev_vol) != 0) ++adj;
  props_panel_->set_selection(vols, adj, snapshot_.vol_mesh_sizes);
}

void MainWindow::update_surface_properties(std::uint32_t surface_id) {
  if (!props_panel_) return;
  if (surface_id == 0) { props_panel_->set_selection({}, 0); return; }
  for (const auto& s : snapshot_.surfaces) {
    if (s.id == surface_id) { props_panel_->set_surface_selection(s, snapshot_.surf_mesh_sizes); return; }
  }
}

void MainWindow::update_edge_properties(std::uint32_t edge_id) {
  if (!props_panel_) return;
  if (edge_id == 0) { props_panel_->set_selection({}, 0); return; }
  const api::CurveSummary* hit_c = nullptr;
  for (const auto& c : snapshot_.curves) {
    if (c.id == edge_id) { hit_c = &c; break; }
  }
  props_panel_->set_edge_selection(edge_id, hit_c, snapshot_.curve_mesh_sizes);
}

void MainWindow::apply_tree_filter() { if (tree_proxy_) tree_proxy_->invalidate(); }

void MainWindow::refresh_pipeline_cards() {
  if (!snapshot_.volumes.empty()) {
    std::size_t assigned = 0;
    for (const auto& v : snapshot_.volumes) if (!v.material.empty()) ++assigned;
    auto& ms = pipeline_state_[StepId::Materials];
    ms.summary = std::to_string(assigned) + " / " + std::to_string(snapshot_.volumes.size()) + " volumes assigned";
    if (ms.status != StepStatus::Stale) {
      ms.status = (assigned == snapshot_.volumes.size()) ? StepStatus::Done : StepStatus::Warning;
    }
  }
  for (std::size_t i = 0; i < step_cards_.size(); ++i) {
    if (step_cards_[i]) step_cards_[i]->set_step_state(pipeline_state_.steps[i]);
  }
}

void MainWindow::on_export_exodus() {
  if (!project_.has_facets()) { command_dock_->log_error("Generate or import a FEM mesh first."); return; }
  const QString path = QFileDialog::getSaveFileName(
      this, "Export Exodus II (.exo)", "model.exo", "Exodus II (*.exo *.e);;All Files (*)");
  if (path.isEmpty()) return;
  const Status st = project_.export_fem(path.toStdString());
  if (st.is_err()) {
    command_dock_->log_error("Exodus export failed: " + QString::fromStdString(st.error().message));
    return;
  }
  command_dock_->log_info("Exported Exodus II: " + path);
}

void MainWindow::on_export_vtu() {
  if (!project_.has_facets()) { command_dock_->log_error("Generate or import a FEM mesh first."); return; }
  const QString path = QFileDialog::getSaveFileName(
      this, "Export ParaView VTU (.vtu)", "model.vtu", "VTK UnstructuredGrid (*.vtu);;All Files (*)");
  if (path.isEmpty()) return;
  const Status st = project_.export_fem("", "", path.toStdString());
  if (st.is_err()) {
    command_dock_->log_error("VTU export failed: " + QString::fromStdString(st.error().message));
    return;
  }
  command_dock_->log_info("Exported VTU: " + path);
}

void MainWindow::on_export_msh() {
  if (!project_.has_facets()) { command_dock_->log_error("Generate or import a FEM mesh first."); return; }
  const QString path = QFileDialog::getSaveFileName(
      this, "Export Gmsh (.msh)", "model.msh", "Gmsh MSH v4 (*.msh);;All Files (*)");
  if (path.isEmpty()) return;
  const Status st = project_.export_fem("", path.toStdString());
  if (st.is_err()) {
    command_dock_->log_error("MSH export failed: " + QString::fromStdString(st.error().message));
    return;
  }
  command_dock_->log_info("Exported Gmsh MSH: " + path);
}

}  // namespace meshx::gui
