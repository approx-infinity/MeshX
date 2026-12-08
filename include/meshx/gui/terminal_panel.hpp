// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QFont>
#include <QLabel>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QScrollBar>
#include <QSocketNotifier>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QWidget>

#include "meshx/gui/vt_screen.hpp"

namespace meshx::gui {

class TerminalCanvasWidget : public QWidget {
  Q_OBJECT
 public:
  explicit TerminalCanvasWidget(QWidget* parent = nullptr);
  ~TerminalCanvasWidget() override;

  bool start_process(const QString& program, const QStringList& args,
                     const QProcessEnvironment& env, const QString& working_dir = QString());
  void stop_process(bool emit_signal = true);
  void send_input(const QByteArray& bytes);
  void clear_terminal();
  void set_scroll_offset(int offset);
  int scroll_offset() const { return scroll_offset_; }
  bool is_running() const { return child_pid_ > 0 || master_fd_ >= 0; }
  QString transcript_text() const { return screen_.plain_text(); }
  QString selected_text() const;
  void copy_selection();
  void paste_clipboard();

 signals:
  void running_changed(bool running);
  void title_changed(const QString& title);
  void output_received();
  void scroll_state_changed(int scrollback, int offset, int page_rows);

  protected:
  bool event(QEvent* ev) override;
  void inputMethodEvent(QInputMethodEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;
  void contextMenuEvent(QContextMenuEvent* event) override;

 private:
  void on_pty_ready();
  void update_grid_size();
  std::pair<int, int> cell_at_pos(const QPoint& pt) const;
  QColor resolve_color(const VtCell& cell, bool foreground, bool dark_theme) const;

  VtScreen screen_;
  QFont font_;
  int cell_w_ = 8;
  int cell_h_ = 16;
  int ascent_ = 12;
  int scroll_offset_ = 0;  // lines scrolled back from live bottom
  int wheel_accum_ = 0;

  bool selecting_ = false;
  int sel_r0_ = -1, sel_c0_ = -1;
  int sel_r1_ = -1, sel_c1_ = -1;

  int master_fd_ = -1;
  qint64 child_pid_ = -1;
  QSocketNotifier* notifier_ = nullptr;
  QTimer* reap_timer_ = nullptr;
};

/// Docked interactive PTY terminal in the bottom dock for Codex, Gemini CLI, Claude Code & shell.
class TerminalPanel : public QWidget {
  Q_OBJECT
 public:
  explicit TerminalPanel(QWidget* parent = nullptr);
  ~TerminalPanel() override;

  void set_bridge_socket(const QString& socket_path);
  QString bridge_socket() const { return bridge_socket_; }

  void ensure_started();
  void launch_agent(const QString& agent_id);
  void start_command(const QString& program, const QStringList& args = {});
  void send_text(const QString& text);
  void clear_terminal();
  void open_mcp_setup_dialog();
  bool is_running() const;
  QString transcript_text() const;
  QString selected_or_all_text() const;
  QString mcp_json_snippet() const;
  QString codex_toml_snippet() const;
  QString runtime_bin_dir() const;

 private:
  QProcessEnvironment build_env() const;
  QString resolve_mcp_server_script() const;
  QString resolve_meshx_lib() const;
  QString ensure_ephemeral_mcp_json() const;
  QString ensure_runtime_bin_dir() const;
  bool sync_cli_mcp_configs(QString* err_out = nullptr) const;
  void update_status();

  TerminalCanvasWidget* canvas_ = nullptr;
  QScrollBar* vscroll_ = nullptr;
  QLabel* mcp_badge_ = nullptr;
  QLabel* status_lbl_ = nullptr;
  QToolButton* btn_shell_ = nullptr;
  QToolButton* btn_codex_ = nullptr;
  QToolButton* btn_gemini_ = nullptr;
  QToolButton* btn_claude_ = nullptr;
  QToolButton* btn_mcp_ = nullptr;
  QToolButton* btn_stop_ = nullptr;
  QString bridge_socket_;
  QString active_agent_ = QStringLiteral("shell");
  mutable QString temp_mcp_json_path_;
  mutable QString runtime_bin_dir_;
  mutable bool cli_configs_synced_ = false;
};

}  // namespace meshx::gui
