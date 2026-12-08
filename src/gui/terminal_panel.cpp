// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/terminal_panel.hpp"

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace meshx::gui {
namespace {

void write_executable(const QString& path, const QByteArray& content) {
  QFile f(path);
  if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    f.write(content);
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  }
}

QString sh_quote(const QString& s) {
  QString out = s;
  out.replace('\'', QStringLiteral("'\"'\"'"));
  return QStringLiteral("'") + out + QStringLiteral("'");
}

}  // namespace

TerminalPanel::TerminalPanel(QWidget* parent) : QWidget(parent) {
  setObjectName("TermRoot");
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  auto* bar = new QWidget(this);
  bar->setObjectName("TermToolbar");
  auto* bl = new QHBoxLayout(bar);
  bl->setContentsMargins(8, 4, 8, 4);
  bl->setSpacing(6);

  auto make_pill = [&](const QString& text, const QString& tip) {
    auto* b = new QToolButton(bar);
    b->setObjectName("TermLauncherBtn");
    b->setText(text);
    b->setToolTip(tip);
    b->setCheckable(true);
    b->setAutoExclusive(true);
    bl->addWidget(b);
    return b;
  };
  btn_shell_ = make_pill("Shell", "Interactive shell with meshx-gui-ctl, MESHX_GUI_SOCKET & live MCP shims");
  btn_codex_ = make_pill("Codex", "Launch OpenAI Codex CLI auto-wired to live MeshX MCP");
  btn_gemini_ = make_pill("Gemini CLI", "Launch Gemini CLI connected to live MeshX MCP / meshx-gui-ctl");
  btn_claude_ = make_pill("Claude Code", "Launch Claude Code auto-wired to live MeshX MCP");
  btn_shell_->setChecked(true);

  bl->addStretch(1);

  mcp_badge_ = new QLabel("MCP: Waiting...", bar);
  mcp_badge_->setObjectName("TermMcpBadge");
  mcp_badge_->setProperty("role", "muted");
  bl->addWidget(mcp_badge_);

  btn_mcp_ = new QToolButton(bar);
  btn_mcp_->setObjectName("TermGhostBtn");
  btn_mcp_->setText("MCP Setup");
  btn_mcp_->setToolTip("Connect Codex, Gemini CLI & Claude Code globally to MeshX MCP");
  bl->addWidget(btn_mcp_);

  status_lbl_ = new QLabel("Idle", bar);
  status_lbl_->setProperty("role", "muted");
  bl->addWidget(status_lbl_);

  btn_stop_ = new QToolButton(bar);
  btn_stop_->setObjectName("TermGhostBtn");
  btn_stop_->setText("Restart");
  btn_stop_->setToolTip("Restart current terminal session");
  bl->addWidget(btn_stop_);

  canvas_ = new TerminalCanvasWidget(this);
  vscroll_ = new QScrollBar(Qt::Vertical, this);
  vscroll_->setObjectName("TermScrollBar");
  vscroll_->setRange(0, 0);
  vscroll_->setVisible(false);

  auto* body_row = new QHBoxLayout();
  body_row->setContentsMargins(0, 0, 0, 0);
  body_row->setSpacing(0);
  body_row->addWidget(canvas_, 1);
  body_row->addWidget(vscroll_);

  root->addWidget(bar);
  root->addLayout(body_row, 1);

  connect(canvas_, &TerminalCanvasWidget::scroll_state_changed, this,
          [this](int scrollback, int offset, int page_rows) {
            if (!vscroll_) return;
            vscroll_->blockSignals(true);
            vscroll_->setRange(0, scrollback);
            vscroll_->setPageStep(std::max(1, page_rows));
            vscroll_->setValue(std::max(0, scrollback - offset));
            vscroll_->setVisible(scrollback > 0);
            vscroll_->blockSignals(false);
          });
  connect(vscroll_, &QScrollBar::valueChanged, this, [this](int val) {
    if (canvas_ && vscroll_) canvas_->set_scroll_offset(vscroll_->maximum() - val);
  });

  connect(btn_shell_, &QToolButton::clicked, this, [this] { launch_agent("shell"); });
  connect(btn_codex_, &QToolButton::clicked, this, [this] { launch_agent("codex"); });
  connect(btn_gemini_, &QToolButton::clicked, this, [this] { launch_agent("gemini"); });
  connect(btn_claude_, &QToolButton::clicked, this, [this] { launch_agent("claude"); });
  connect(btn_mcp_, &QToolButton::clicked, this, &TerminalPanel::open_mcp_setup_dialog);
  connect(btn_stop_, &QToolButton::clicked, this, [this] { launch_agent(active_agent_); });
  connect(canvas_, &TerminalCanvasWidget::running_changed, this, [this] { update_status(); });
  update_status();
}

TerminalPanel::~TerminalPanel() {
  if (canvas_) {
    canvas_->disconnect(this);
    canvas_->stop_process(false);
  }
  if (!temp_mcp_json_path_.isEmpty()) QFile::remove(temp_mcp_json_path_);
  if (!runtime_bin_dir_.isEmpty()) QDir(runtime_bin_dir_).removeRecursively();
}

void TerminalPanel::set_bridge_socket(const QString& socket_path) {
  bridge_socket_ = socket_path;
  if (!runtime_bin_dir_.isEmpty()) ensure_runtime_bin_dir();
  update_status();
}

void TerminalPanel::ensure_started() {
  if (!cli_configs_synced_ &&
      !qEnvironmentVariable("QT_QPA_PLATFORM").contains(QLatin1String("offscreen"))) {
    cli_configs_synced_ = sync_cli_mcp_configs();
  }
  if (canvas_ && !canvas_->is_running()) launch_agent(active_agent_);
}

bool TerminalPanel::is_running() const { return canvas_ && canvas_->is_running(); }

QString TerminalPanel::transcript_text() const {
  return canvas_ ? canvas_->transcript_text() : QString();
}

QString TerminalPanel::selected_or_all_text() const {
  if (!canvas_) return {};
  const QString sel = canvas_->selected_text();
  return sel.isEmpty() ? canvas_->transcript_text() : sel;
}

void TerminalPanel::clear_terminal() {
  if (canvas_) canvas_->clear_terminal();
}

void TerminalPanel::send_text(const QString& text) {
  if (canvas_) canvas_->send_input(text.toUtf8());
}

void TerminalPanel::start_command(const QString& program, const QStringList& args) {
  if (!canvas_) return;
  canvas_->start_process(program, args, build_env(), QDir::currentPath());
  canvas_->setFocus(Qt::OtherFocusReason);
  update_status();
}

QString TerminalPanel::resolve_mcp_server_script() const {
  const QStringList roots{QDir::currentPath(), QCoreApplication::applicationDirPath()};
  for (const QString& start : roots) {
    QDir d(start);
    for (int depth = 0; depth < 6; ++depth) {
      const QString cand = d.filePath(QStringLiteral("python/meshx/mcp_server.py"));
      if (QFileInfo::exists(cand)) return QFileInfo(cand).absoluteFilePath();
      if (!d.cdUp()) break;
    }
  }
  return QStringLiteral("meshx-mcp");
}

QString TerminalPanel::resolve_meshx_lib() const {
  const QStringList roots{QCoreApplication::applicationDirPath(), QDir::currentPath()};
  for (const QString& start : roots) {
    QDir d(start);
    for (int depth = 0; depth < 6; ++depth) {
      for (const QString& rel : {QStringLiteral("libmeshx_c.so"),
                                 QStringLiteral("build/gui/libmeshx_c.so"),
                                 QStringLiteral("build/libmeshx_c.so")}) {
        const QString cand = d.filePath(rel);
        if (QFileInfo::exists(cand)) return QFileInfo(cand).absoluteFilePath();
      }
      if (!d.cdUp()) break;
    }
  }
  return {};
}

QString TerminalPanel::runtime_bin_dir() const { return ensure_runtime_bin_dir(); }

QString TerminalPanel::ensure_runtime_bin_dir() const {
  if (runtime_bin_dir_.isEmpty()) {
    runtime_bin_dir_ =
        QDir::tempPath() + QStringLiteral("/meshx-term-bin-%1").arg(QCoreApplication::applicationPid());
  }
  QDir().mkpath(runtime_bin_dir_);

  const QString mcp_script = resolve_mcp_server_script();
  const QString lib_path = resolve_meshx_lib();
  const QString py_root = (mcp_script != QLatin1String("meshx-mcp"))
                              ? QFileInfo(QFileInfo(mcp_script).dir().absoluteFilePath("..")).absoluteFilePath()
                              : QString();

  QByteArray ctl = "#!/usr/bin/env sh\n";
  if (!py_root.isEmpty()) ctl += "export PYTHONPATH=" + sh_quote(py_root).toUtf8() + ":\"${PYTHONPATH:-}\"\n";
  ctl += "exec python3 -m meshx.gui_bridge \"$@\"\n";
  write_executable(runtime_bin_dir_ + "/meshx-gui-ctl", ctl);

  QByteArray mcp = "#!/usr/bin/env sh\n";
  if (!py_root.isEmpty()) mcp += "export PYTHONPATH=" + sh_quote(py_root).toUtf8() + ":\"${PYTHONPATH:-}\"\n";
  if (mcp_script != QLatin1String("meshx-mcp")) {
    mcp += "exec python3 " + sh_quote(mcp_script).toUtf8() + " \"$@\"\n";
  } else {
    mcp += "exec python3 -m meshx.mcp_server \"$@\"\n";
  }
  write_executable(runtime_bin_dir_ + "/meshx-mcp", mcp);

  const QString mcp_json = ensure_ephemeral_mcp_json();
  const QByteArray find_real =
      "#!/usr/bin/env bash\n"
      "_self_dir=" + sh_quote(runtime_bin_dir_).toUtf8() + "\n"
      "_find_real() {\n"
      "  local name=\"$1\" d IFS=':'\n"
      "  for d in $PATH \"$HOME/.local/bin\" \"$HOME/.npm-global/bin\" \"/usr/local/bin\"; do\n"
      "    [ \"$d\" = \"$_self_dir\" ] && continue\n"
      "    [ -x \"$d/$name\" ] && { printf '%s\\n' \"$d/$name\"; return 0; }\n"
      "  done\n"
      "  return 1\n"
      "}\n";

  // Transparent `codex` wrapper inside Terminal PTY so typing `codex` auto-wires live MeshX MCP.
  QByteArray codex_wrap = find_real +
      "REAL_BIN=\"$(_find_real codex)\" || { echo 'codex CLI not found in PATH' >&2; exit 127; }\n"
      "case \"${1:-}\" in\n"
      "  -h|--help|-V|--version|mcp|login|logout|completion|doctor|apply) exec \"$REAL_BIN\" \"$@\" ;;\n"
      "esac\n"
      "exec \"$REAL_BIN\" \\\n"
      "  -c " + sh_quote("mcp_servers.meshx.command=" + QStringLiteral("\"python3\"")).toUtf8() + " \\\n"
      "  -c " + sh_quote(QStringLiteral("mcp_servers.meshx.args=[\"%1\"]").arg(mcp_script)).toUtf8() + " \\\n"
      "  -c " + sh_quote(QStringLiteral("mcp_servers.meshx.env_vars=[\"MESHX_GUI_SOCKET\",\"MESHX_LIB\",\"PYTHONPATH\"]")).toUtf8() + " \\\n";
  if (!lib_path.isEmpty()) {
    codex_wrap += "  -c " + sh_quote(QStringLiteral("mcp_servers.meshx.env.MESHX_LIB=\"%1\"").arg(lib_path)).toUtf8() + " \\\n";
  }
  if (!bridge_socket_.isEmpty()) {
    codex_wrap += "  -c " + sh_quote(QStringLiteral("mcp_servers.meshx.env.MESHX_GUI_SOCKET=\"%1\"").arg(bridge_socket_)).toUtf8() + " \\\n";
  }
  codex_wrap += "  \"$@\"\n";
  write_executable(runtime_bin_dir_ + "/codex", codex_wrap);

  // Transparent `claude` wrapper inside Terminal PTY so typing `claude` auto-wires live MeshX MCP.
  QByteArray claude_wrap = find_real +
      "REAL_BIN=\"$(_find_real claude)\" || { echo 'claude CLI not found in PATH' >&2; exit 127; }\n"
      "case \"${1:-}\" in\n"
      "  -h|--help|-v|--version|mcp|login|logout|doctor|config|update) exec \"$REAL_BIN\" \"$@\" ;;\n"
      "esac\n"
      "exec \"$REAL_BIN\" --mcp-config " + sh_quote(mcp_json).toUtf8() + " \"$@\"\n";
  write_executable(runtime_bin_dir_ + "/claude", claude_wrap);

  // Custom bash rcfile keeps our runtime bin directory ahead of ~/.bashrc PATH edits (e.g. ~/.local/bin, nvm).
  QByteArray rc =
      "[ -f ~/.bashrc ] && . ~/.bashrc\n"
      "export PATH=" + sh_quote(runtime_bin_dir_).toUtf8() + ":\"${PATH}\"\n";
  if (!py_root.isEmpty()) rc += "export PYTHONPATH=" + sh_quote(py_root).toUtf8() + ":\"${PYTHONPATH:-}\"\n";
  if (!lib_path.isEmpty()) rc += "export MESHX_LIB=" + sh_quote(lib_path).toUtf8() + "\n";
  if (!bridge_socket_.isEmpty()) rc += "export MESHX_GUI_SOCKET=" + sh_quote(bridge_socket_).toUtf8() + "\n";
  QFile rcf(runtime_bin_dir_ + "/meshx_bashrc");
  if (rcf.open(QIODevice::WriteOnly | QIODevice::Truncate)) rcf.write(rc);

  return runtime_bin_dir_;
}

QProcessEnvironment TerminalPanel::build_env() const {
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.insert(QStringLiteral("TERM"), QStringLiteral("xterm-256color"));
  env.insert(QStringLiteral("COLORTERM"), QStringLiteral("truecolor"));
  if (!bridge_socket_.isEmpty()) env.insert(QStringLiteral("MESHX_GUI_SOCKET"), bridge_socket_);

  const QString lib_path = resolve_meshx_lib();
  if (!lib_path.isEmpty()) env.insert(QStringLiteral("MESHX_LIB"), lib_path);

  const QString mcp_script = resolve_mcp_server_script();
  if (mcp_script != QStringLiteral("meshx-mcp")) {
    const QString py_root = QFileInfo(mcp_script).dir().absoluteFilePath(QStringLiteral(".."));
    const QString abs_py = QFileInfo(py_root).absoluteFilePath();
    const QString prev_py = env.value(QStringLiteral("PYTHONPATH"));
    env.insert(QStringLiteral("PYTHONPATH"),
               prev_py.isEmpty() ? abs_py : (abs_py + QStringLiteral(":") + prev_py));
    env.insert(QStringLiteral("MESHX_MCP_SERVER"), mcp_script);
  }

  const QString bin_dir = ensure_runtime_bin_dir();
  const QString app_dir = QCoreApplication::applicationDirPath();
  QString path_val = env.value(QStringLiteral("PATH"));
  if (!app_dir.isEmpty() && !path_val.contains(app_dir)) {
    path_val = app_dir + QStringLiteral(":") + path_val;
  }
  if (!bin_dir.isEmpty() && !path_val.contains(bin_dir)) {
    path_val = bin_dir + QStringLiteral(":") + path_val;
  }
  env.insert(QStringLiteral("PATH"), path_val);
  return env;
}

QString TerminalPanel::mcp_json_snippet() const {
  const QString script = resolve_mcp_server_script();
  const QString lib_path = resolve_meshx_lib();
  QJsonObject env_obj;
  if (!lib_path.isEmpty()) env_obj[QStringLiteral("MESHX_LIB")] = lib_path;
  if (!bridge_socket_.isEmpty()) env_obj[QStringLiteral("MESHX_GUI_SOCKET")] = bridge_socket_;

  QJsonObject srv;
  if (script == QStringLiteral("meshx-mcp")) {
    srv[QStringLiteral("command")] = QStringLiteral("meshx-mcp");
  } else {
    srv[QStringLiteral("command")] = QStringLiteral("python3");
    srv[QStringLiteral("args")] = QJsonArray{script};
  }
  if (!env_obj.isEmpty()) srv[QStringLiteral("env")] = env_obj;

  QJsonObject servers;
  servers[QStringLiteral("meshx")] = srv;
  QJsonObject root;
  root[QStringLiteral("mcpServers")] = servers;
  return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Indented));
}

QString TerminalPanel::codex_toml_snippet() const {
  const QString script = resolve_mcp_server_script();
  const QString lib_path = resolve_meshx_lib();
  QString out = QStringLiteral("[mcp_servers.meshx]\n");
  if (script == QStringLiteral("meshx-mcp")) {
    out += QStringLiteral("command = \"meshx-mcp\"\n");
  } else {
    out += QStringLiteral("command = \"python3\"\nargs = [\"%1\"]\n").arg(script);
  }
  if (!lib_path.isEmpty() || !bridge_socket_.isEmpty()) {
    out += QStringLiteral("\n[mcp_servers.meshx.env]\n");
    if (!lib_path.isEmpty()) out += QStringLiteral("MESHX_LIB = \"%1\"\n").arg(lib_path);
    if (!bridge_socket_.isEmpty()) out += QStringLiteral("MESHX_GUI_SOCKET = \"%1\"\n").arg(bridge_socket_);
  }
  return out;
}

QString TerminalPanel::ensure_ephemeral_mcp_json() const {
  if (temp_mcp_json_path_.isEmpty()) {
    temp_mcp_json_path_ =
        QDir::tempPath() + QStringLiteral("/meshx_mcp_%1.json").arg(QCoreApplication::applicationPid());
  }
  QFile f(temp_mcp_json_path_);
  if (f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
    f.write(mcp_json_snippet().toUtf8());
  }
  return temp_mcp_json_path_;
}

void TerminalPanel::launch_agent(const QString& agent_id) {
  active_agent_ = agent_id;
  if (!cli_configs_synced_ &&
      !qEnvironmentVariable("QT_QPA_PLATFORM").contains(QLatin1String("offscreen"))) {
    cli_configs_synced_ = sync_cli_mcp_configs();
  }
  const QString sh = qEnvironmentVariable("SHELL", QStringLiteral("/bin/bash"));
  const QString bin_dir = ensure_runtime_bin_dir();
  const QString rcfile = bin_dir + QStringLiteral("/meshx_bashrc");
  const bool is_bash = QFileInfo(sh).fileName().contains(QLatin1String("bash"));

  if (agent_id == QLatin1String("shell")) {
    btn_shell_->setChecked(true);
    if (is_bash) start_command(sh, {QStringLiteral("--rcfile"), rcfile, QStringLiteral("-i")});
    else start_command(sh, {QStringLiteral("-i")});
    return;
  }

  // Source meshx_bashrc so .bashrc NVM/.local/bin load FIRST, then our live MCP shims stay ahead on PATH.
  const QString run_cmd = QStringLiteral(
      "[ -f %1 ] && . %1; "
      "if type -P %2 >/dev/null 2>&1; then %2; "
      "else printf '\\n[MeshX Terminal] `%2` CLI not found in PATH.\\r\\n"
      "Install `%2` or use `meshx-gui-ctl` / Shell directly. MESHX_GUI_SOCKET is live.\\r\\n\\n'; "
      "exec %3 --rcfile %1 -i; fi")
      .arg(sh_quote(rcfile), agent_id, sh_quote(sh));
  start_command(sh, {QStringLiteral("-c"), run_cmd});
}

bool TerminalPanel::sync_cli_mcp_configs(QString* err_out) const {
  QProcess p;
  p.setProcessEnvironment(build_env());
  QStringList args{QStringLiteral("-m"), QStringLiteral("meshx.cli_setup")};
  const QString script = resolve_mcp_server_script();
  const QString lib = resolve_meshx_lib();
  if (script != QLatin1String("meshx-mcp")) args << QStringLiteral("--mcp-script") << script;
  if (!lib.isEmpty()) args << QStringLiteral("--lib-path") << lib;
  p.start(QStringLiteral("python3"), args);
  p.waitForFinished(5000);
  if (p.exitCode() != 0) {
    if (err_out) *err_out = QString::fromUtf8(p.readAllStandardError());
    return false;
  }
  return true;
}

void TerminalPanel::update_status() {
  if (mcp_badge_) {
    const bool ready = !bridge_socket_.isEmpty();
    mcp_badge_->setText(ready ? QStringLiteral("MCP: Live") : QStringLiteral("MCP: Local"));
    mcp_badge_->setProperty("role", ready ? "pass" : "muted");
    mcp_badge_->setToolTip(ready ? QStringLiteral("MESHX_GUI_SOCKET=%1").arg(bridge_socket_)
                                 : QStringLiteral("Bridge socket pending"));
  }
  if (status_lbl_) {
    status_lbl_->setText(is_running() ? QStringLiteral("Running (%1)").arg(active_agent_)
                                      : QStringLiteral("Idle"));
  }
}

void TerminalPanel::open_mcp_setup_dialog() {
  QDialog dlg(this);
  dlg.setWindowTitle("MCP Setup — Codex, Gemini CLI & Claude Code");
  dlg.resize(580, 460);
  auto* lay = new QVBoxLayout(&dlg);
  lay->setSpacing(8);

  auto* intro = new QLabel(
      QStringLiteral("This terminal exports <b>MESHX_GUI_SOCKET</b>, <b>MESHX_LIB</b>, "
                     "<b>meshx-gui-ctl</b>, and live <b>codex</b>/<b>claude</b> MCP wrappers automatically. "
                     "Click <b>Connect All CLIs</b> to also register <code>meshx</code> permanently "
                     "(needed for Gemini CLI or running from outside this terminal):"),
      &dlg);
  intro->setWordWrap(true);
  lay->addWidget(intro);

  lay->addWidget(new QLabel("<b>Claude Code / Gemini CLI (.mcp.json / settings.json)</b>", &dlg));
  auto* json_edit = new QPlainTextEdit(mcp_json_snippet(), &dlg);
  json_edit->setReadOnly(true);
  json_edit->setMaximumHeight(130);
  lay->addWidget(json_edit);

  lay->addWidget(new QLabel("<b>OpenAI Codex CLI (~/.codex/config.toml)</b>", &dlg));
  auto* toml_edit = new QPlainTextEdit(codex_toml_snippet(), &dlg);
  toml_edit->setReadOnly(true);
  toml_edit->setMaximumHeight(110);
  lay->addWidget(toml_edit);

  auto* apply_lbl = new QLabel(&dlg);
  apply_lbl->setWordWrap(true);
  apply_lbl->setVisible(false);
  lay->addWidget(apply_lbl);

  auto* btns = new QDialogButtonBox(QDialogButtonBox::Close, &dlg);
  auto* connect_btn = btns->addButton("Connect All CLIs", QDialogButtonBox::ActionRole);
  connect_btn->setProperty("primary", true);
  auto* copy_json = btns->addButton("Copy JSON", QDialogButtonBox::ActionRole);
  auto* copy_toml = btns->addButton("Copy TOML", QDialogButtonBox::ActionRole);
  connect(connect_btn, &QPushButton::clicked, &dlg, [this, apply_lbl] {
    QString err;
    const bool ok = sync_cli_mcp_configs(&err);
    apply_lbl->setText(ok ? QString::fromUtf8("✓ Connected Codex, Gemini CLI & Claude Code configs (~/.codex/config.toml, ~/.gemini/settings.json, ~/.claude.json).")
                          : QStringLiteral("Setup failed: ") + err);
    apply_lbl->setProperty("role", ok ? "pass" : "error");
    apply_lbl->setVisible(true);
  });
  connect(copy_json, &QPushButton::clicked, &dlg,
          [json_edit] { QApplication::clipboard()->setText(json_edit->toPlainText()); });
  connect(copy_toml, &QPushButton::clicked, &dlg,
          [toml_edit] { QApplication::clipboard()->setText(toml_edit->toPlainText()); });
  connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
  lay->addWidget(btns);
  dlg.exec();
}

}  // namespace meshx::gui
