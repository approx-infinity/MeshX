// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QComboBox>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QStringList>
#include <QTabWidget>
#include <QWidget>

#include "meshx/api/project.hpp"
#include "meshx/gui/diagnostics_panel.hpp"
#include "meshx/gui/terminal_panel.hpp"

namespace meshx::gui {

// Interactive "meshx>" REPL text widget with Tab autocomplete, Up/Down
// command history, and Ctrl+L clear (GUI-5.2).
class CommandReplEdit : public QPlainTextEdit {
  Q_OBJECT
 public:
  explicit CommandReplEdit(QWidget* parent = nullptr);

  void set_completions(const QStringList& words) { completions_ = words; }
  void append_output(const QString& text);
  void clear_console();

 signals:
  void command_submitted(const QString& command);

 protected:
  void keyPressEvent(QKeyEvent* event) override;

 private:
  void insert_prompt();
  QString current_input() const;
  void replace_current_input(const QString& text);

  int prompt_pos_ = 0;
  QStringList history_;
  int history_idx_ = 0;
  QStringList completions_;
};

// Bottom Console & Diagnostics dock with Console | Problems | Script | Report tabs (GUI-5.1, GUI-5.2).
class CommandDockWidget : public QWidget {
  Q_OBJECT
 public:
  explicit CommandDockWidget(QWidget* parent = nullptr);

  void log_info(const QString& text);
  void log_warning(const QString& text);
  void log_error(const QString& text);
  void echo_command(const QString& cmd, bool ok = true);
  void set_verify_summary(const api::VerifySummary& summary,
                          const std::vector<api::VolumeSummary>& volumes = {});
  void show_console_tab() { if (tabs_ && repl_) tabs_->setCurrentWidget(repl_); }
  void set_bridge_socket(const QString& socket_path) {
    if (terminal_panel_) terminal_panel_->set_bridge_socket(socket_path);
  }
  TerminalPanel* terminal_panel() const { return terminal_panel_; }
  bool is_terminal_active() const {
    return tabs_ && terminal_panel_ && tabs_->currentWidget() == terminal_panel_;
  }
  void show_terminal_tab() {
    if (tabs_ && terminal_panel_) tabs_->setCurrentWidget(terminal_panel_);
  }
  QString console_text() const { return repl_ ? repl_->toPlainText() : QString(); }
  QString script_text() const;
  QString script_mode() const;
  void set_script_text(const QString& text, const QString& mode = QString());
  void show_script_tab();
  void trigger_run_script();
  void clear_console() { repl_->clear_console(); }
  QSize sizeHint() const override { return QSize(640, 260); }

 signals:
  void command_requested(const QString& command);
  void script_requested(const QStringList& commands);
  void python_script_requested(const QString& code);
  void diagnostic_activated(std::uint32_t entity_id, Vec3 location);
  void error_logged();
  void close_requested();

 private:
  QTabWidget* tabs_ = nullptr;
  CommandReplEdit* repl_ = nullptr;
  QComboBox* history_combo_ = nullptr;
  QPlainTextEdit* error_view_ = nullptr;
  QListWidget* history_list_ = nullptr;
  QComboBox* script_mode_combo_ = nullptr;
  QPlainTextEdit* script_editor_ = nullptr;
  QWidget* script_page_ = nullptr;
  DiagnosticsPanel* diagnostics_ = nullptr;
  ReportPanel* report_ = nullptr;
  TerminalPanel* terminal_panel_ = nullptr;
  int diag_tab_idx_ = -1;
};

}  // namespace meshx::gui
