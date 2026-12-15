// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/vscode_bridge.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include "meshx/gui/agent_bridge.hpp"
#include "meshx/gui/command_dock.hpp"
#include "meshx/gui/main_window.hpp"
#include "meshx/gui/terminal_panel.hpp"

namespace meshx::gui {

namespace {

QString python_root_from_script(const QString& mcp_script) {
  if (mcp_script.isEmpty() || mcp_script == QLatin1String("meshx-mcp")) return {};
  return QFileInfo(QFileInfo(mcp_script).dir().absoluteFilePath(QStringLiteral("..")))
      .absoluteFilePath();
}

}  // namespace

QString resolve_mcp_server_script(const QString& start_dir) {
  QStringList roots;
  if (!start_dir.isEmpty()) roots << start_dir;
  roots << QDir::currentPath() << QCoreApplication::applicationDirPath();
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

QString resolve_meshx_lib(const QString& start_dir) {
  const QString env_lib = qEnvironmentVariable("MESHX_LIB").trimmed();
  if (!env_lib.isEmpty() && QFileInfo::exists(env_lib)) {
    return QFileInfo(env_lib).absoluteFilePath();
  }
  QStringList roots{QCoreApplication::applicationDirPath(), QDir::currentPath()};
  if (!start_dir.isEmpty()) roots << start_dir;
  for (const QString& start : roots) {
    QDir d(start);
    for (int depth = 0; depth < 6; ++depth) {
      for (const QString& rel : {QStringLiteral("libmeshx_c.so"),
                                 QStringLiteral("build/gui/libmeshx_c.so"),
                                 QStringLiteral("build/release/libmeshx_c.so"),
                                 QStringLiteral("build/libmeshx_c.so")}) {
        const QString cand = d.filePath(rel);
        if (QFileInfo::exists(cand)) return QFileInfo(cand).absoluteFilePath();
      }
      if (!d.cdUp()) break;
    }
  }
  return {};
}

QString resolve_vscode_executable(const QString& preferred) {
  if (!preferred.trimmed().isEmpty()) {
    const QFileInfo fi(preferred);
    if (fi.isAbsolute() && fi.isExecutable()) return fi.absoluteFilePath();
    const QString found = QStandardPaths::findExecutable(preferred);
    if (!found.isEmpty()) return found;
    return {};
  }
  for (const char* name : {"code", "code-insiders", "codium"}) {
    const QString exe = QStandardPaths::findExecutable(QString::fromLatin1(name));
    if (!exe.isEmpty()) return exe;
  }
  const QString home = QDir::homePath();
  const QStringList fallback_paths{
      QStringLiteral("/snap/bin/code"),
      QStringLiteral("/snap/bin/code-insiders"),
      QStringLiteral("/snap/bin/codium"),
      QStringLiteral("/usr/bin/code"),
      QStringLiteral("/usr/local/bin/code"),
      QStringLiteral("/usr/share/code/bin/code"),
      QStringLiteral("/opt/visual-studio-code/bin/code"),
      QStringLiteral("/var/lib/flatpak/exports/bin/com.visualstudio.code"),
      QStringLiteral("/var/lib/flatpak/exports/bin/com.vscodium.codium"),
      home + QStringLiteral("/.local/share/flatpak/exports/bin/com.visualstudio.code"),
      home + QStringLiteral("/.local/share/flatpak/exports/bin/com.vscodium.codium"),
  };
  for (const QString& path : fallback_paths) {
    const QFileInfo fi(path);
    if (fi.exists() && fi.isFile() && fi.isExecutable()) return fi.absoluteFilePath();
  }
  return {};
}

bool sync_vscode_workspace_mcp(const QString& workspace_dir,
                               const QString& mcp_script,
                               const QString& meshx_lib,
                               const QString& bridge_socket,
                               QString* out_path,
                               QString* out_err,
                               const QString& python_exec) {
  const QString ws = workspace_dir.isEmpty() ? QDir::currentPath()
                                             : QFileInfo(workspace_dir).absoluteFilePath();
  if (!QDir(ws).exists()) {
    if (out_err) *out_err = QStringLiteral("Workspace directory does not exist: ") + ws;
    return false;
  }

  const QString vscode_dir = QDir(ws).filePath(QStringLiteral(".vscode"));
  if (!QDir().mkpath(vscode_dir)) {
    if (out_err) *out_err = QStringLiteral("Failed to create .vscode directory: ") + vscode_dir;
    return false;
  }

  const QString cfg_path = QDir(vscode_dir).filePath(QStringLiteral("mcp.json"));
  if (out_path) *out_path = cfg_path;

  QJsonObject root;
  QFile existing(cfg_path);
  if (existing.exists()) {
    if (!existing.open(QIODevice::ReadOnly)) {
      if (out_err) *out_err = QStringLiteral("Cannot read ") + cfg_path;
      return false;
    }
    const QByteArray raw = existing.readAll().trimmed();
    existing.close();
    if (!raw.isEmpty()) {
      QJsonParseError perr;
      const QJsonDocument doc = QJsonDocument::fromJson(raw, &perr);
      if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (out_err) {
          *out_err = QStringLiteral("Existing .vscode/mcp.json is invalid JSON: ") + perr.errorString();
        }
        return false;
      }
      root = doc.object();
    }
  }

  QJsonObject servers;
  const QJsonValue prev_servers = root.value(QStringLiteral("servers"));
  if (prev_servers.isObject()) servers = prev_servers.toObject();

  const QString script = mcp_script.isEmpty() ? resolve_mcp_server_script(ws) : mcp_script;
  const QString py_root = python_root_from_script(script);

  QJsonObject entry;
  entry[QStringLiteral("type")] = QStringLiteral("stdio");
  if (script == QLatin1String("meshx-mcp")) {
    entry[QStringLiteral("command")] = QStringLiteral("meshx-mcp");
    entry[QStringLiteral("args")] = QJsonArray{};
  } else {
    entry[QStringLiteral("command")] =
        python_exec.trimmed().isEmpty() ? QStringLiteral("python3") : python_exec;
    entry[QStringLiteral("args")] = QJsonArray{script};
  }

  QJsonObject env;
  if (!py_root.isEmpty()) env[QStringLiteral("PYTHONPATH")] = py_root;
  if (!meshx_lib.isEmpty()) env[QStringLiteral("MESHX_LIB")] = meshx_lib;
  if (!bridge_socket.isEmpty()) env[QStringLiteral("MESHX_GUI_SOCKET")] = bridge_socket;
  if (!env.isEmpty()) entry[QStringLiteral("env")] = env;

  servers[QStringLiteral("meshx")] = entry;
  root[QStringLiteral("servers")] = servers;

  QFile out(cfg_path);
  if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    if (out_err) *out_err = QStringLiteral("Cannot write ") + cfg_path;
    return false;
  }
  const QByteArray json_bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
  if (out.write(json_bytes) != json_bytes.size() || !out.flush()) {
    if (out_err) *out_err = QStringLiteral("Write failed for ") + cfg_path;
    return false;
  }
  return true;
}

bool sync_cli_mcp_configs(const QString& mcp_script,
                          const QString& meshx_lib,
                          const QString& python_exec,
                          QString* out_err) {
  const QString script = mcp_script.isEmpty() ? resolve_mcp_server_script() : mcp_script;
  const QString lib = meshx_lib.isEmpty() ? resolve_meshx_lib() : meshx_lib;
  const QString py_root = python_root_from_script(script);

  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  if (!py_root.isEmpty()) {
    const QString prev_py = env.value(QStringLiteral("PYTHONPATH"));
    env.insert(QStringLiteral("PYTHONPATH"),
               prev_py.isEmpty() ? py_root : (py_root + QStringLiteral(":") + prev_py));
  }
  if (!lib.isEmpty()) env.insert(QStringLiteral("MESHX_LIB"), lib);

  QStringList args{QStringLiteral("-m"), QStringLiteral("meshx.cli_setup")};
  if (script != QLatin1String("meshx-mcp")) args << QStringLiteral("--mcp-script") << script;
  if (!lib.isEmpty()) args << QStringLiteral("--lib-path") << lib;

  QProcess p;
  p.setProcessEnvironment(env);
  p.start(python_exec.trimmed().isEmpty() ? QStringLiteral("python3") : python_exec, args);
  if (!p.waitForFinished(5000)) {
    if (out_err) *out_err = QStringLiteral("Timed out running python3 -m meshx.cli_setup");
    return false;
  }
  if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
    if (out_err) *out_err = QString::fromUtf8(p.readAllStandardError());
    return false;
  }
  return true;
}

VsCodeLaunchResult launch_vscode_workspace(const VsCodeLaunchConfig& cfg) {
  VsCodeLaunchResult res;
  res.workspace_dir = cfg.workspace_dir.isEmpty()
                          ? QDir::currentPath()
                          : QFileInfo(cfg.workspace_dir).absoluteFilePath();
  const QString mcp_script =
      cfg.mcp_script.isEmpty() ? resolve_mcp_server_script(res.workspace_dir) : cfg.mcp_script;
  const QString meshx_lib =
      cfg.meshx_lib.isEmpty() ? resolve_meshx_lib(res.workspace_dir) : cfg.meshx_lib;

  QString sync_err;
  if (!sync_vscode_workspace_mcp(res.workspace_dir, mcp_script, meshx_lib, cfg.bridge_socket,
                                 &res.mcp_config_path, &sync_err, cfg.python_executable)) {
    res.error = sync_err;
    return res;
  }
  if (cfg.sync_cli_configs) {
    res.cli_configs_synced =
        sync_cli_mcp_configs(mcp_script, meshx_lib, cfg.python_executable, nullptr);
  }

  res.code_executable = resolve_vscode_executable(cfg.code_binary);
  if (cfg.dry_run) {
    res.ok = true;
    return res;
  }
  if (res.code_executable.isEmpty()) {
    res.error = QStringLiteral(
        "VS Code ('code', 'code-insiders', or 'codium') not found in PATH, Snap, or Flatpak — synced MeshX MCP config at %1")
                    .arg(res.mcp_config_path);
    return res;
  }

  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  if (!cfg.bridge_socket.isEmpty()) env.insert(QStringLiteral("MESHX_GUI_SOCKET"), cfg.bridge_socket);
  if (!meshx_lib.isEmpty()) env.insert(QStringLiteral("MESHX_LIB"), meshx_lib);
  const QString py_root = python_root_from_script(mcp_script);
  if (!py_root.isEmpty()) {
    const QString prev_py = env.value(QStringLiteral("PYTHONPATH"));
    env.insert(QStringLiteral("PYTHONPATH"),
               prev_py.isEmpty() ? py_root : (py_root + QStringLiteral(":") + prev_py));
  }
  if (!cfg.extra_path.isEmpty()) {
    const QString prev_path = env.value(QStringLiteral("PATH"));
    env.insert(QStringLiteral("PATH"),
               prev_path.isEmpty() ? cfg.extra_path
                                   : (cfg.extra_path + QStringLiteral(":") + prev_path));
  }

  QProcess proc;
  proc.setProgram(res.code_executable);
  proc.setArguments({res.workspace_dir});
  proc.setWorkingDirectory(res.workspace_dir);
  proc.setProcessEnvironment(env);
  if (!proc.startDetached()) {
    res.error = QStringLiteral("Failed to launch VS Code (%1) in %2")
                    .arg(res.code_executable, res.workspace_dir);
    return res;
  }

  res.ok = true;
  return res;
}

void MainWindow::open_in_vscode() {
  VsCodeLaunchConfig cfg;
  cfg.workspace_dir = QDir::currentPath();
  if (agent_bridge_) cfg.bridge_socket = agent_bridge_->socket_path();
  if (command_dock_ && command_dock_->terminal_panel()) {
    cfg.extra_path = command_dock_->terminal_panel()->runtime_bin_dir();
  }
  cfg.sync_cli_configs = (QGuiApplication::platformName() != QLatin1String("offscreen"));

  const VsCodeLaunchResult res = launch_vscode_workspace(cfg);
  if (!res.ok) {
    show_status_text(res.error);
    if (command_dock_) command_dock_->log_error(res.error);
    if (QGuiApplication::platformName() != QLatin1String("offscreen")) {
      QMessageBox box(this);
      box.setIcon(res.code_executable.isEmpty() ? QMessageBox::Information : QMessageBox::Warning);
      box.setWindowTitle(res.code_executable.isEmpty() ? QStringLiteral("VS Code Not Found")
                                                       : QStringLiteral("Failed to Open VS Code"));
      if (res.code_executable.isEmpty()) {
        box.setTextFormat(Qt::RichText);
        box.setTextInteractionFlags(Qt::TextBrowserInteraction);
        box.setText(
            QStringLiteral(
                "<p><b>VS Code was not found</b> on this system (checked <code>PATH</code>, "
                "<code>/snap/bin</code>, and Flatpak exports).</p>"
                "<p>Your workspace MCP config was still synced at:<br><code>%1</code></p>"
                "<p>Install VS Code via Snap:<br><code>sudo snap install code --classic</code><br>"
                "or download from <a href=\"https://code.visualstudio.com/\">code.visualstudio.com</a>.</p>")
                .arg(res.mcp_config_path.toHtmlEscaped()));
      } else {
        box.setText(res.error);
      }
      box.exec();
    }
    return;
  }

  const QString msg = res.cli_configs_synced
                          ? QStringLiteral("Opened VS Code in %1 (synced .vscode/mcp.json & CLI/Codex MCP)")
                                .arg(res.workspace_dir)
                          : QStringLiteral("Opened VS Code in %1 (MCP synced: .vscode/mcp.json)")
                                .arg(res.workspace_dir);
  show_status_text(msg);
  if (command_dock_) command_dock_->log_info(msg);
}

}  // namespace meshx::gui
