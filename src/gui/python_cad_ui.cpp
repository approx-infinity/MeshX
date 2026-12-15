// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/main_window.hpp"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStyle>
#include <QTabWidget>
#include <QTemporaryFile>
#include <QVBoxLayout>

#include "meshx/api/python_cad.hpp"
#include "meshx/gui/command_exec.hpp"
#include "meshx/gui/ui_components.hpp"

namespace meshx::gui {

void MainWindow::open_python_cad_file(const QString& path,
                                      const QString& target_var,
                                      const QString& source_unit,
                                      bool track_recent) {
  QSettings app_cfg("meshx", "meshx-gui");
  const QString py_hint = app_cfg.value("pythonCadExecutable").toString().trimmed();
  const QString unit = !source_unit.isEmpty()
                           ? source_unit
                           : (!settings_.source_unit.empty()
                                  ? QString::fromStdString(settings_.source_unit)
                                  : app_cfg.value("pythonCadSourceUnit", "cm").toString());

  if (track_recent) {
    last_import_path_ = path;
    add_recent_file(path);
  }
  QString cmd = "import " + quote_command_arg(path);
  if (!target_var.isEmpty()) cmd += " " + quote_command_arg(target_var);
  if (!source_unit.isEmpty()) cmd += " " + quote_command_arg(source_unit);

  on_step_started(pipeline_state_, StepId::Import);
  refresh_pipeline_cards();
  auto timer = std::make_shared<QElapsedTimer>();
  timer->start();
  auto log_holder = std::make_shared<std::string>();

  run_async_task(
      "Running Python CAD script (" + QFileInfo(path).fileName() + ")...",
      [this, p = path.toStdString(), py = py_hint.toStdString(),
       tv = target_var.toStdString(), un = unit.toStdString(),
       log_holder](ProgressSink sink, CancelToken cancel) -> Status {
        return project_.import_python_script(p, py, tv, un, std::move(sink),
                                             std::move(cancel), log_holder.get());
      },
      [this, path, cmd, timer, log_holder](bool ok, const QString& err) {
        const double secs = static_cast<double>(timer->elapsed()) / 1000.0;
        if (!log_holder->empty()) {
          const QString trimmed_log = QString::fromStdString(*log_holder).trimmed();
          if (!trimmed_log.isEmpty()) {
            command_dock_->log_info("[python] " + trimmed_log);
          }
        }
        if (!ok) {
          on_step_finished(pipeline_state_, StepId::Import, false, secs, err.toStdString());
          command_dock_->log_error("Python CAD import failed: " + err);
          if (!command_dock_->is_terminal_active()) command_dock_->show_console_tab();
          command_dock_->echo_command(cmd, false);
          return;
        }
        watertight_state_ = -1;
        issue_entities_.clear();
        mark_dirty();
        refresh_snapshot();
        on_step_finished(pipeline_state_, StepId::Import, true, secs,
                         std::to_string(snapshot_.volumes.size()) + " volume(s), " +
                             std::to_string(snapshot_.surfaces.size()) + " surface(s)");
        refresh_volume_tree();
        command_dock_->echo_command(cmd, true);
        command_dock_->log_info(QString("Imported Python CAD %1 (%2 volumes)")
                                    .arg(path)
                                    .arg(snapshot_.volumes.size()));
        show_status_text(QString("Loaded %1 volume(s) from Python script").arg(snapshot_.volumes.size()));
        next_facet_is_preview_ = true;
        pending_commands_.prepend("facet");
      },
      /*cancellable=*/true,
      /*determinate=*/true);
}

void MainWindow::run_python_cad_code(const QString& code, const QString& source_unit) {
  if (worker_) {
    command_dock_->log_error("Another operation is already running.");
    return;
  }
  auto* tmp = new QTemporaryFile(QDir::tempPath() + "/meshx_inline_XXXXXX.py", this);
  if (!tmp->open()) {
    command_dock_->log_error("Failed to create temporary Python script file.");
    delete tmp;
    return;
  }
  tmp->write(code.toUtf8());
  tmp->flush();
  const QString tmp_path = tmp->fileName();
  // Keep file alive for the duration of MainWindow or until replaced.
  open_python_cad_file(tmp_path, QString(), source_unit, /*track_recent=*/false);
}

void MainWindow::setup_import_unit_controls(QVBoxLayout* body) {
  auto* uform = make_compact_form_layout();
  import_unit_cb_ = new QComboBox(step_cards_[0]);
  configure_compact_combo(import_unit_cb_);
  import_unit_cb_->addItem("Auto (from file)", "");
  import_unit_cb_->addItem("cm (1:1 — Paramak / ParaStell / DAGMC)", "cm");
  import_unit_cb_->addItem("mm (×0.1 → cm)", "mm");
  import_unit_cb_->addItem("m (×100 → cm)", "m");
  import_unit_cb_->addItem("in (×2.54 → cm)", "in");
  import_unit_cb_->addItem("ft (×30.48 → cm)", "ft");
  connect(import_unit_cb_, &QComboBox::currentIndexChanged, this, [this] {
    set_import_source_unit(import_unit_cb_->currentData().toString());
  });
  uform->addRow("Source Unit:", import_unit_cb_);
  import_unit_lbl_ = new QLabel("File unit: — (working: cm)", step_cards_[0]);
  import_unit_lbl_->setProperty("role", "muted");
  import_unit_lbl_->setWordWrap(true);
  body->addLayout(uform);
  body->addWidget(import_unit_lbl_);
}

void MainWindow::set_import_source_unit(const QString& unit) {
  const std::string next = unit.trimmed().toStdString();
  if (settings_.source_unit == next) return;
  settings_.source_unit = next;
  sync_import_unit_ui();
  if (!last_import_path_.isEmpty() && !worker_) {
    command_dock_->log_info(
        QString("Reloading %1 with source unit: %2")
            .arg(QFileInfo(last_import_path_).fileName(), unit.isEmpty() ? "Auto" : unit));
    open_cad_file(last_import_path_, unit);
  }
}

void MainWindow::sync_import_unit_ui() {
  const QString ov = QString::fromStdString(settings_.source_unit);
  const QString det = QString::fromStdString(snapshot_.source_unit_name);
  const bool loaded = snapshot_.has_geometry || snapshot_.has_facets;
  if (import_unit_cb_) {
    const int idx = import_unit_cb_->findData(ov);
    if (idx >= 0 && import_unit_cb_->currentIndex() != idx) {
      import_unit_cb_->blockSignals(true);
      import_unit_cb_->setCurrentIndex(idx);
      import_unit_cb_->blockSignals(false);
    }
  }
  if (import_unit_lbl_) {
    import_unit_lbl_->setText(
        loaded ? QString("File unit: %1 → cm (×%2)").arg(det).arg(snapshot_.unit_scale, 0, 'g', 4)
               : QString("File unit: — (working: cm)"));
  }
  if (fem_pipeline_) {
    fem_pipeline_->set_unit_status(ov, det, snapshot_.unit_scale, loaded);
  }
}

void MainWindow::on_preferences() {
  QDialog dlg(this);
  dlg.setWindowTitle("MeshX — Preferences");
  auto* lay = new QVBoxLayout(&dlg);
  lay->setContentsMargins(8, 8, 8, 8);
  lay->setSpacing(6);
  auto* tabs = new QTabWidget(&dlg);

  auto* gen = new QWidget(tabs);
  auto* gf = new QFormLayout(gen);
  gf->setContentsMargins(8, 8, 8, 8);
  gf->setVerticalSpacing(6);
  auto* theme_cb = new QComboBox(gen);
  theme_cb->addItems({"Light (Default Engineering)", "Dark"});
  theme_cb->setCurrentIndex(theme_ == ThemeMode::Dark ? 1 : 0);
  gf->addRow("Theme:", theme_cb);
  gf->addRow("Working Units:", new QLabel("cm (DAGMC standard)", gen));
  tabs->addTab(gen, "General");

  auto* vp = new QWidget(tabs);
  auto* vf = new QFormLayout(vp);
  vf->setContentsMargins(8, 8, 8, 8);
  vf->setVerticalSpacing(6);
  auto* grid_cb = new QCheckBox("Show ground reference grid by default", vp);
  grid_cb->setChecked(act_grid_ ? act_grid_->isChecked() : false);
  auto* ortho_cb = new QCheckBox("Use orthographic projection", vp);
  ortho_cb->setChecked(act_ortho_ ? act_ortho_->isChecked() : false);
  auto* bg_row = new QHBoxLayout();
  auto* bg_cb = new QComboBox(vp);
  bg_cb->addItem("Follow Theme (Auto)", static_cast<int>(ViewportBgPreset::Auto));
  for (const auto& p : viewport_bg_presets()) {
    bg_cb->addItem(p.label, static_cast<int>(p.preset));
  }
  bg_cb->addItem("Custom Color...", static_cast<int>(ViewportBgPreset::Custom));
  const int bidx = bg_cb->findData(static_cast<int>(viewport_->bg_preset()));
  if (bidx >= 0) bg_cb->setCurrentIndex(bidx);
  QColor picked_bg = viewport_->custom_bg_color();
  auto* bg_pick_btn = new QPushButton("Pick...", vp);
  bg_pick_btn->setEnabled(viewport_->bg_preset() == ViewportBgPreset::Custom);
  connect(bg_cb, qOverload<int>(&QComboBox::currentIndexChanged), &dlg, [&](int idx) {
    bg_pick_btn->setEnabled(bg_cb->itemData(idx).toInt() == static_cast<int>(ViewportBgPreset::Custom));
  });
  connect(bg_pick_btn, &QPushButton::clicked, &dlg, [&] {
    const QColor c = QColorDialog::getColor(picked_bg, &dlg, "Viewport Background Color");
    if (c.isValid()) picked_bg = c;
  });
  bg_row->addWidget(bg_cb, 1);
  bg_row->addWidget(bg_pick_btn);
  vf->addRow("Background:", bg_row);
  vf->addRow(grid_cb);
  vf->addRow(ortho_cb);
  tabs->addTab(vp, "Viewport");

  auto* pipe = new QWidget(tabs);
  auto* pf = new QFormLayout(pipe);
  pf->setContentsMargins(8, 8, 8, 8);
  pf->setVerticalSpacing(6);
  auto* defl_sb = new QDoubleSpinBox(pipe);
  defl_sb->setDecimals(6);
  defl_sb->setRange(0.0, 1000.0);
  defl_sb->setValue(settings_.deflection);
  auto* rays_sb = new QSpinBox(pipe);
  rays_sb->setRange(0, 100000);
  rays_sb->setValue(static_cast<int>(settings_.ray_samples));
  pf->addRow("Default Deflection:", defl_sb);
  pf->addRow("Default Verify Rays:", rays_sb);
  tabs->addTab(pipe, "Pipeline Defaults");

  QSettings app_cfg("meshx", "meshx-gui");
  auto* py_tab = new QWidget(tabs);
  auto* py_form = new QFormLayout(py_tab);
  py_form->setContentsMargins(8, 8, 8, 8);
  py_form->setVerticalSpacing(6);

  auto* py_row = new QHBoxLayout();
  auto* py_edit = new QLineEdit(py_tab);
  py_edit->setPlaceholderText("Auto-detect Conda / venv Python (or set path)");
  py_edit->setText(app_cfg.value("pythonCadExecutable").toString());
  auto* btn_browse = new QPushButton("Browse...", py_tab);
  auto* btn_detect = new QPushButton("Auto-Detect", py_tab);
  py_row->addWidget(py_edit, 1);
  py_row->addWidget(btn_browse);
  py_row->addWidget(btn_detect);

  auto* py_status = new Badge("Not checked", "muted", py_tab);
  auto* py_info = new QLabel(py_tab);
  py_info->setWordWrap(true);
  py_info->setProperty("role", "muted");

  auto refresh_probe = [py_edit, py_status, py_info]() {
    const QString hint = py_edit->text().trimmed();
    const std::string resolved = hint.isEmpty()
                                     ? api::find_best_cad_python()
                                     : hint.toStdString();
    if (resolved.empty()) {
      py_status->set_status("No CadQuery / Paramak / ParaStell Python found", "warn");
      py_info->setText(
          "Install cadquery, paramak, or parastell in a Conda/venv environment, or browse to its python binary.");
      return;
    }
    const api::PythonCadEnv env = api::inspect_cad_python_env(resolved);
    if (!env.usable()) {
      py_status->set_status("Missing cadquery / paramak / parastell", "error");
      py_info->setText(QString::fromStdString(resolved) +
                       " cannot import cadquery, paramak, parastell, or build123d.");
      return;
    }
    QStringList pkgs;
    if (env.has_cadquery) pkgs << "cadquery";
    if (env.has_paramak) pkgs << "paramak";
    if (env.has_parastell) pkgs << "parastell";
    if (env.has_build123d) pkgs << "build123d";
    py_status->set_status("Ready (" + pkgs.join(", ") + ")", "pass");
    py_info->setText(QString("Python %1 — %2")
                         .arg(QString::fromStdString(env.version),
                              QString::fromStdString(env.python_path)));
  };

  connect(btn_browse, &QPushButton::clicked, &dlg, [&dlg, py_edit, &refresh_probe] {
    const QString p = QFileDialog::getOpenFileName(&dlg, "Select Python Interpreter");
    if (!p.isEmpty()) {
      py_edit->setText(p);
      refresh_probe();
    }
  });
  connect(btn_detect, &QPushButton::clicked, &dlg, [py_edit, &refresh_probe] {
    const std::string best = api::find_best_cad_python();
    if (!best.empty()) py_edit->setText(QString::fromStdString(best));
    refresh_probe();
  });

  auto* unit_cb = new QComboBox(py_tab);
  unit_cb->addItem("cm (Paramak / ParaStell / OpenMC default)", "cm");
  unit_cb->addItem("mm (Standard mechanical CAD)", "mm");
  unit_cb->addItem("m (SI meters)", "m");
  const QString cur_unit = app_cfg.value("pythonCadSourceUnit", "cm").toString();
  const int uidx = unit_cb->findData(cur_unit);
  if (uidx >= 0) unit_cb->setCurrentIndex(uidx);

  py_form->addRow("Python Interpreter:", py_row);
  py_form->addRow("Environment Status:", py_status);
  py_form->addRow("", py_info);
  py_form->addRow("Default Script Unit:", unit_cb);
  refresh_probe();
  tabs->addTab(py_tab, "Python CAD");

  lay->addWidget(tabs, 1);
  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
  if (auto* ok_btn = buttons->button(QDialogButtonBox::Ok)) {
    ok_btn->setProperty("primary", true);
    ok_btn->style()->unpolish(ok_btn);
    ok_btn->style()->polish(ok_btn);
  }
  connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
  lay->addWidget(buttons);
  center_compact_dialog(dlg, this, 480, 310);

  if (dlg.exec() == QDialog::Accepted) {
    apply_theme(theme_cb->currentIndex() == 1 ? ThemeMode::Dark : ThemeMode::Light);
    apply_viewport_bg(static_cast<ViewportBgPreset>(bg_cb->currentData().toInt()), picked_bg);
    viewport_->set_show_grid(grid_cb->isChecked());
    viewport_->set_orthographic(ortho_cb->isChecked());
    settings_.deflection = defl_sb->value();
    settings_.ray_samples = static_cast<std::size_t>(rays_sb->value());
    app_cfg.setValue("pythonCadExecutable", py_edit->text().trimmed());
    app_cfg.setValue("pythonCadSourceUnit", unit_cb->currentData().toString());
    sync_widgets_from_settings();
  }
}

}  // namespace meshx::gui
