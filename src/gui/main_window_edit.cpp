// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/main_window.hpp"

#include <QColorDialog>
#include <QDir>
#include <QLinearGradient>
#include <QPainter>
#include <QProgressBar>
#include <QResizeEvent>
#include <QSet>
#include <QSettings>
#include <QStatusBar>
#include <QToolButton>
#include <algorithm>
#include <set>
#include <vector>

#include "meshx/gui/ui_components.hpp"

namespace meshx::gui {

namespace {

QIcon make_bg_swatch_icon(Rgb top, Rgb bot) {
  QPixmap pm(24, 24);
  pm.setDevicePixelRatio(2.0);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing, true);
  QLinearGradient grad(0, 1, 0, 11);
  grad.setColorAt(0.0, QColor::fromRgbF(top.r, top.g, top.b));
  grad.setColorAt(1.0, QColor::fromRgbF(bot.r, bot.g, bot.b));
  p.setBrush(grad);
  p.setPen(QPen(QColor(100, 116, 139, 180), 0.9));
  p.drawRoundedRect(QRectF(1.0, 1.0, 10.0, 10.0), 2.5, 2.5);
  return QIcon(pm);
}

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

void MainWindow::wire_edit_actions() {
  if (act_delete_) act_delete_->setEnabled(!app_state_.selection().volumes.empty());
  connect(viewport_, &ViewportWidget::delete_selected_requested,
          this, &MainWindow::on_delete_selected_volumes);
  connect(&app_state_, &AppState::selection_changed, this, [this](const SelectionState& s) {
    if (act_delete_) act_delete_->setEnabled(!s.volumes.empty() && worker_ == nullptr);
  });
  const QSettings cfg("meshx", "meshx-gui");
  const QString bg_id = cfg.value("viewportBackground", "auto").toString();
  const QString cust_str = cfg.value("viewportBgCustom").toString();
  const QColor bg_cust = cust_str.isEmpty() ? QColor(52, 64, 90) : QColor(cust_str);
  apply_viewport_bg(viewport_bg_preset_from_id(bg_id), bg_cust);
}

void MainWindow::apply_viewport_bg(ViewportBgPreset preset, const QColor& custom) {
  QSettings cfg("meshx", "meshx-gui");
  if (preset == ViewportBgPreset::Custom && custom.isValid()) {
    viewport_->set_custom_bg_color(custom);
    cfg.setValue("viewportBgCustom", custom.name());
  } else {
    viewport_->set_bg_preset(preset);
  }
  cfg.setValue("viewportBackground", QString::fromLatin1(viewport_bg_preset_id(preset)));
  if (bg_menu_group_) {
    for (QAction* a : bg_menu_group_->actions()) {
      const bool match = (a->data().toInt() == static_cast<int>(preset));
      a->blockSignals(true);
      a->setChecked(match);
      a->blockSignals(false);
    }
  }
}

void MainWindow::setup_bg_menu(QMenu* view_menu) {
  if (!view_menu) return;
  QMenu* bg_menu = view_menu->addMenu("Viewport Background");
  bg_menu_group_ = new QActionGroup(bg_menu);
  bg_menu_group_->setExclusive(true);
  auto* act_auto = bg_menu->addAction("Follow Theme (Auto)");
  act_auto->setCheckable(true);
  act_auto->setData(static_cast<int>(ViewportBgPreset::Auto));
  bg_menu_group_->addAction(act_auto);
  connect(act_auto, &QAction::triggered, this, [this] {
    apply_viewport_bg(ViewportBgPreset::Auto);
  });
  bg_menu->addSeparator();
  for (const auto& p : viewport_bg_presets()) {
    QAction* a = bg_menu->addAction(make_bg_swatch_icon(p.top, p.bottom), p.label);
    a->setCheckable(true);
    a->setData(static_cast<int>(p.preset));
    bg_menu_group_->addAction(a);
    connect(a, &QAction::triggered, this, [this, preset = p.preset] {
      apply_viewport_bg(preset);
    });
  }
  bg_menu->addSeparator();
  QAction* act_custom = bg_menu->addAction("Custom Color...");
  act_custom->setCheckable(true);
  act_custom->setData(static_cast<int>(ViewportBgPreset::Custom));
  bg_menu_group_->addAction(act_custom);
  connect(act_custom, &QAction::triggered, this, [this] {
    const QColor chosen = QColorDialog::getColor(
        viewport_->custom_bg_color(), this, "Select 3D Viewport Background Color");
    if (chosen.isValid()) apply_viewport_bg(ViewportBgPreset::Custom, chosen);
    else apply_viewport_bg(viewport_->bg_preset(), viewport_->custom_bg_color());
  });
  const ViewportBgPreset cur = viewport_->bg_preset();
  for (QAction* a : bg_menu_group_->actions()) {
    if (a->data().toInt() == static_cast<int>(cur)) a->setChecked(true);
  }
}

void MainWindow::set_bgcolor_cmd(const QStringList& toks,
                                 const QString& raw_cmd,
                                 bool from_console) {
  if (toks.size() < 2) {
    command_dock_->log_info(
        QString("Current viewport background: %1").arg(viewport_bg_preset_id(viewport_->bg_preset())));
    if (!from_console) command_dock_->echo_command(raw_cmd, true);
    return;
  }
  const QString arg = toks[1].trimmed();
  if (arg.startsWith('#')) {
    const QColor c(arg);
    if (c.isValid()) {
      apply_viewport_bg(ViewportBgPreset::Custom, c);
      if (!from_console) command_dock_->echo_command(raw_cmd, true);
      return;
    }
  } else {
    const QString k = arg.toLower();
    bool known = (k == "auto");
    for (const auto& p : viewport_bg_presets()) {
      if (k == QLatin1String(p.id)) known = true;
    }
    if (known) {
      apply_viewport_bg(viewport_bg_preset_from_id(k));
      if (!from_console) command_dock_->echo_command(raw_cmd, true);
      return;
    }
  }
  command_dock_->log_error("Usage: bgcolor <auto|cad|studio|white|slate|ocean|twilight|obsidian|carbon|sand|#hex>");
  if (!from_console) command_dock_->echo_command(raw_cmd, false);
}

void MainWindow::apply_post_delete_ui(const std::set<std::uint32_t>& sel,
                                      const std::set<std::uint32_t>& hidden,
                                      bool fit_camera) {
  watertight_state_ = -1;
  issue_entities_.clear();
  problem_errors_ = 0;
  problem_warnings_ = 0;
  app_state_.set_hidden(hidden);
  if (sel.empty()) app_state_.clear_selection();
  else app_state_.select_volumes(sel);
  mark_dirty(true);
  refresh_snapshot();
  refresh_volume_tree();
  refresh_fem_views();
  refresh_viewport(fit_camera);
  if (props_panel_) props_panel_->set_project_summary(snapshot_);
  if (materials_panel_) materials_panel_->refresh(snapshot_.volumes);
  if (act_delete_) {
    act_delete_->setEnabled(!app_state_.selection().volumes.empty() && worker_ == nullptr);
  }
}

void MainWindow::on_delete_selected_volumes() {
  const auto& sel = app_state_.selection().volumes;
  if (sel.empty()) {
    if (toast_) toast_->show_message("Select one or more volumes first", false);
    return;
  }
  std::vector<std::uint32_t> ids(sel.begin(), sel.end());
  QString cmd = "delete";
  for (std::uint32_t id : ids) cmd += " " + QString::number(id);
  execute_delete_volumes(ids, cmd, false);
}

void MainWindow::delete_volumes_cmd(const QStringList& toks,
                                      const QString& raw_cmd,
                                      bool from_console) {
  std::vector<std::uint32_t> ids;
  if (toks.size() >= 2) {
    for (int i = 1; i < toks.size(); ++i) {
      bool ok = false;
      const std::uint32_t id = toks[i].toUInt(&ok);
      if (!ok || id == 0) {
        command_dock_->log_error("Invalid volume ID: " + toks[i]);
        if (!from_console) command_dock_->echo_command(raw_cmd, false);
        return;
      }
      ids.push_back(id);
    }
  } else {
    const auto& sel = app_state_.selection().volumes;
    ids.assign(sel.begin(), sel.end());
  }
  if (ids.empty()) {
    command_dock_->log_error("No volumes selected to delete.");
    if (!from_console) command_dock_->echo_command(raw_cmd, false);
    return;
  }
  execute_delete_volumes(ids, raw_cmd, from_console);
}

void MainWindow::execute_delete_volumes(const std::vector<std::uint32_t>& ids,
                                          const QString& raw_cmd,
                                          bool from_console) {
  if (worker_ != nullptr) {
    command_dock_->log_error("Cannot delete volumes while a background task is running.");
    if (!from_console) command_dock_->echo_command(raw_cmd, false);
    return;
  }

  std::set<std::uint32_t> live_vols;
  for (const auto& v : snapshot_.volumes) live_vols.insert(v.id);
  std::vector<std::uint32_t> valid_ids;
  for (std::uint32_t id : ids) {
    if (live_vols.count(id) != 0) valid_ids.push_back(id);
  }
  if (valid_ids.empty()) {
    command_dock_->log_error("Specified volume ID(s) not found.");
    if (!from_console) command_dock_->echo_command(raw_cmd, false);
    return;
  }

  const auto before_cp = project_.capture_checkpoint();
  const auto before_sel = app_state_.selection().volumes;
  const auto before_hidden = app_state_.selection().hidden;

  const std::size_t removed = project_.delete_volumes(valid_ids);
  if (removed == 0) {
    command_dock_->log_error("No volumes were deleted.");
    if (!from_console) command_dock_->echo_command(raw_cmd, false);
    return;
  }

  const auto after_cp = project_.capture_checkpoint();
  std::set<std::uint32_t> after_hidden = before_hidden;
  for (std::uint32_t id : valid_ids) after_hidden.erase(id);

  apply_post_delete_ui({}, after_hidden, false);

  push_metadata_undo(
      QString("Delete %1 Volume(s)").arg(removed),
      [this, before_cp, before_sel, before_hidden] {
        if (project_.restore_checkpoint(before_cp)) {
          apply_post_delete_ui(before_sel, before_hidden, false);
          show_status_text("Undid volume deletion");
        }
      },
      [this, after_cp, after_hidden] {
        if (project_.restore_checkpoint(after_cp)) {
          apply_post_delete_ui({}, after_hidden, false);
          show_status_text("Deleted volume(s)");
        }
      });

  command_dock_->log_info(QString("Deleted %1 volume(s)").arg(removed));
  if (!from_console) command_dock_->echo_command(raw_cmd, true);
  if (toast_) {
    toast_->show_message(QString("Deleted %1 volume(s) (Ctrl+Z to undo)").arg(removed), false);
  }
  show_status_text(QString("Deleted %1 volume(s)").arg(removed));
}

void MainWindow::setup_status_bar() {
  auto* console_btn = new QToolButton(this);
  console_btn->setText("Console (F12)");
  console_btn->setToolTip("Show or hide the bottom Command Line & Diagnostics dock (F12)");
  connect(console_btn, &QToolButton::clicked, this, [this] {
    if (cmd_dock_) cmd_dock_->setVisible(!cmd_dock_->isVisible());
  });
  statusBar()->addWidget(console_btn);

  cwd_btn_ = new QToolButton(this);
  cwd_btn_->setMinimumWidth(0);
  cwd_btn_->setAutoRaise(true);
  cwd_btn_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  cwd_btn_->setIconSize(QSize(14, 14));
  connect(cwd_btn_, &QToolButton::clicked, this, &MainWindow::on_change_working_dir);
  statusBar()->addWidget(cwd_btn_);
  update_cwd_indicator();

  problems_lbl_ = new QLabel("  0 Errors | 0 Warnings  ", this);
  problems_lbl_->setProperty("role", "muted");
  statusBar()->addWidget(problems_lbl_);

  status_msg_lbl_ = new QLabel(
      "  Ready — drop a CAD/H5M/VTK/STL file, click Import (Ctrl+I), or type 'help' below", this);
  status_msg_lbl_->setProperty("role", "muted");
  status_msg_lbl_->setMinimumWidth(0);
  status_msg_lbl_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  statusBar()->addWidget(status_msg_lbl_, 1);

  coords_lbl_ = new QLabel("  XYZ: (—, —, —)  ", this);
  coords_lbl_->setProperty("role", "mono");
  auto* units_lbl = new QLabel("  Units: cm  ", this);
  units_lbl->setProperty("role", "muted");
  sel_lbl_ = new QLabel("  Sel: 0 vols  ", this);
  sel_lbl_->setProperty("role", "accent");
  tris_lbl_ = new QLabel("  0 tris  ", this);
  tris_lbl_->setProperty("role", "mono");
  watertight_badge_ = new Badge("Unverified", "muted", this);

  progress_bar_ = new QProgressBar(this);
  progress_bar_->setRange(0, 100);
  progress_bar_->setFixedWidth(160);
  progress_bar_->setVisible(false);

  cancel_btn_ = new QToolButton(this);
  cancel_btn_->setText("Cancel");
  cancel_btn_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
  cancel_btn_->setVisible(false);
  connect(cancel_btn_, &QToolButton::clicked, this, [this] {
    if (worker_) { worker_->request_cancel(); show_status_text("Cancelling operation..."); }
  });

  statusBar()->addPermanentWidget(coords_lbl_);
  statusBar()->addPermanentWidget(units_lbl);
  statusBar()->addPermanentWidget(sel_lbl_);
  statusBar()->addPermanentWidget(tris_lbl_);
  statusBar()->addPermanentWidget(watertight_badge_);
  statusBar()->addPermanentWidget(progress_bar_);
  statusBar()->addPermanentWidget(cancel_btn_);
}

void MainWindow::update_cwd_indicator() {
  if (!cwd_btn_) return;
  const QString cwd = QDir::currentPath();
  const QString home = QDir::homePath();
  QString disp = (!home.isEmpty() && cwd.startsWith(home)) ? ("~" + cwd.mid(home.size())) : cwd;
  if (disp.isEmpty()) disp = "/";
  disp = cwd_btn_->fontMetrics().elidedText(disp, Qt::ElideMiddle, 220);
  cwd_btn_->setText(disp);
  cwd_btn_->setToolTip(QString("Working Directory: %1\nClick to change").arg(cwd));
}

void MainWindow::on_change_working_dir() {
  const QString dir = choose_dir_dialog(this, "Select Working Directory");
  if (dir.isEmpty() || !QDir::setCurrent(dir)) return;
  update_cwd_indicator();
  if (command_dock_) command_dock_->log_info("Working directory: " + QDir::currentPath());
  show_status_text("Working directory: " + QDir::currentPath());
}

void MainWindow::resizeEvent(QResizeEvent* event) {
  QMainWindow::resizeEvent(event);
  if (!event || !tree_dock_ || !pipe_dock_) return;
  const int w = event->size().width();
  if (w < 1160 && tree_dock_->isVisible() && !tree_dock_->isFloating() &&
      pipe_dock_->isVisible() && !pipe_dock_->isFloating()) {
    const int pipe_w = std::clamp(w * 30 / 100, 285, 295);
    const int tree_w = std::clamp(w * 26 / 100, 200, 305);
    resizeDocks({tree_dock_, pipe_dock_}, {tree_w, pipe_w}, Qt::Horizontal);
  }
}

}  // namespace meshx::gui
