// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/agent_bridge.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include <algorithm>
#include <cstdint>
#include <set>

#if defined(__unix__) || defined(__APPLE__)
#include <signal.h>
#include <unistd.h>
#endif

#include "meshx/gui/command_exec.hpp"
#include "meshx/gui/main_window.hpp"

namespace meshx::gui {

namespace {

QString current_uid_tag() {
#if defined(__unix__) || defined(__APPLE__)
  return QString::number(static_cast<unsigned long>(::getuid()));
#else
  return QStringLiteral("user");
#endif
}

bool pid_alive(qint64 pid) {
  if (pid <= 0) return false;
#if defined(__unix__) || defined(__APPLE__)
  return ::kill(static_cast<pid_t>(pid), 0) == 0;
#else
  return true;
#endif
}

QJsonArray bbox_json(const BBox& b) {
  if (b.empty()) return QJsonArray{};
  return QJsonArray{
      QJsonArray{b.lo.x, b.lo.y, b.lo.z},
      QJsonArray{b.hi.x, b.hi.y, b.hi.z},
  };
}

}  // namespace

QString AgentBridge::runtime_dir() {
  return QDir(QDir::tempPath()).filePath(QStringLiteral("meshx-gui-") + current_uid_tag());
}

QString AgentBridge::discovery_file_path() {
  return QDir(runtime_dir()).filePath(QStringLiteral("sessions.json"));
}

AgentBridge::AgentBridge(MainWindow* win, QObject* parent)
    : QObject(parent), win_(win) {
  const QString env_sock = qEnvironmentVariable("MESHX_GUI_SOCKET");
  if (env_sock.compare(QStringLiteral("off"), Qt::CaseInsensitive) == 0 ||
      env_sock == QStringLiteral("0")) {
    return;
  }

  if (!env_sock.isEmpty()) {
    socket_path_ = env_sock;
    register_discovery_ = false;
    QDir().mkpath(QFileInfo(socket_path_).absolutePath());
  } else {
    const QString rdir = runtime_dir();
    QDir().mkpath(rdir);
    QFile::setPermissions(rdir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    socket_path_ = QDir(rdir).filePath(
        QString("meshx-gui-%1.sock").arg(QCoreApplication::applicationPid()));
    register_discovery_ = true;
  }

  QLocalServer::removeServer(socket_path_);
  server_ = new QLocalServer(this);
  server_->setSocketOptions(QLocalServer::UserAccessOption);
  connect(server_, &QLocalServer::newConnection, this, &AgentBridge::on_new_connection);
  if (server_->listen(socket_path_)) {
    QFile::setPermissions(socket_path_, QFile::ReadOwner | QFile::WriteOwner);
    if (register_discovery_) update_discovery(false);
    if (win_ && win_->command_dock()) win_->command_dock()->set_bridge_socket(socket_path_);
  }
  connect(win_, &MainWindow::async_task_finished, this, &AgentBridge::on_async_finished);
}

AgentBridge::~AgentBridge() {
  if (register_discovery_) update_discovery(true);
  if (server_) {
    server_->close();
    QLocalServer::removeServer(socket_path_);
  }
}

void AgentBridge::update_discovery(bool remove_self) {
  const QString path = discovery_file_path();
  QDir().mkpath(QFileInfo(path).absolutePath());
  QJsonArray next;
  const qint64 self_pid = QCoreApplication::applicationPid();

  QFile in_file(path);
  if (in_file.open(QIODevice::ReadOnly)) {
    const auto doc = QJsonDocument::fromJson(in_file.readAll());
    if (doc.isArray()) {
      for (const auto& val : doc.array()) {
        const auto obj = val.toObject();
        const qint64 pid = obj.value(QStringLiteral("pid")).toInteger();
        const QString sock = obj.value(QStringLiteral("socket")).toString();
        if (pid == self_pid || sock == socket_path_) continue;
        if (pid_alive(pid) && QFileInfo::exists(sock)) next.append(obj);
      }
    }
  }
  if (!remove_self && server_ && server_->isListening()) {
    QJsonObject self;
    self[QStringLiteral("pid")] = self_pid;
    self[QStringLiteral("socket")] = socket_path_;
    self[QStringLiteral("title")] = win_ ? win_->windowTitle() : QStringLiteral("MeshX");
    next.append(self);
  }

  QSaveFile out(path);
  if (out.open(QIODevice::WriteOnly)) {
    out.write(QJsonDocument(next).toJson(QJsonDocument::Compact));
    out.commit();
  }
}

void AgentBridge::on_new_connection() {
  while (QLocalSocket* sock = server_->nextPendingConnection()) {
    rx_buffers_.insert(sock, QByteArray());
    connect(sock, &QLocalSocket::readyRead, this, &AgentBridge::on_ready_read);
    connect(sock, &QLocalSocket::disconnected, this, [this, sock] {
      rx_buffers_.remove(sock);
      sock->deleteLater();
    });
  }
}

void AgentBridge::on_ready_read() {
  auto* sock = qobject_cast<QLocalSocket*>(sender());
  if (!sock) return;
  QByteArray& buf = rx_buffers_[sock];
  buf.append(sock->readAll());
  while (true) {
    const int idx = buf.indexOf('\n');
    if (idx < 0) break;
    const QByteArray line = buf.left(idx).trimmed();
    buf.remove(0, idx + 1);
    if (!line.isEmpty()) handle_line(sock, line);
  }
}

void AgentBridge::handle_line(QLocalSocket* sock, const QByteArray& line) {
  QJsonParseError perr{};
  const QJsonDocument doc = QJsonDocument::fromJson(line, &perr);
  if (perr.error != QJsonParseError::NoError || !doc.isObject()) {
    send_error(sock, QJsonValue::Null,
               QStringLiteral("Invalid JSON request: ") + perr.errorString());
    return;
  }
  const QJsonObject req = doc.object();
  const QJsonValue req_id = req.value(QStringLiteral("id"));
  const QString method = req.value(QStringLiteral("method")).toString();
  const QJsonObject params = req.value(QStringLiteral("params")).toObject();

  if (method == QStringLiteral("ping")) {
    send_result(sock, req_id, build_ping_json());
    return;
  }
  if (method == QStringLiteral("get_state")) {
    send_result(sock, req_id, build_state_json());
    return;
  }
  if (method == QStringLiteral("set_workbench")) {
    if (win_->is_busy()) {
      send_error(sock, req_id, QStringLiteral("GUI is busy executing another task"));
      return;
    }
    const QString wb = params.value(QStringLiteral("workbench")).toString().toLower();
    if (wb != QStringLiteral("dagmc") && wb != QStringLiteral("fem")) {
      send_error(sock, req_id, QStringLiteral("workbench must be 'dagmc' or 'fem'"));
      return;
    }
    win_->set_workbench(wb == QStringLiteral("fem") ? WorkbenchMode::Fem : WorkbenchMode::Dagmc);
    send_result(sock, req_id, build_state_json());
    return;
  }
  if (method == QStringLiteral("select_volumes")) {
    std::set<std::uint32_t> ids;
    for (const auto& v : params.value(QStringLiteral("volume_ids")).toArray()) {
      const qint64 id = v.toInteger(-1);
      if (id >= 0) ids.insert(static_cast<std::uint32_t>(id));
    }
    win_->app_state()->select_volumes(ids);
    send_result(sock, req_id, build_state_json());
    return;
  }
  if (method == QStringLiteral("capture_screenshot")) {
    const QString out_path = params.value(QStringLiteral("path")).toString();
    if (out_path.isEmpty() || !win_->viewport()) {
      send_error(sock, req_id, QStringLiteral("Missing 'path' or viewport unavailable"));
      return;
    }
    QDir().mkpath(QFileInfo(out_path).absolutePath());
    const QImage img = win_->viewport()->grabFramebuffer();
    if (img.isNull() || !img.save(out_path)) {
      send_error(sock, req_id, QStringLiteral("Failed to save screenshot to ") + out_path);
      return;
    }
    QJsonObject res;
    res[QStringLiteral("path")] = out_path;
    res[QStringLiteral("width")] = img.width();
    res[QStringLiteral("height")] = img.height();
    send_result(sock, req_id, res);
    return;
  }
  if (method == QStringLiteral("execute_command")) {
    const QString single_cmd = params.value(QStringLiteral("command")).toString().trimmed();
    QStringList cmds;
    for (const auto& c : params.value(QStringLiteral("commands")).toArray()) {
      const QString s = c.toString().trimmed();
      if (!s.isEmpty()) cmds.append(s);
    }
    if (!single_cmd.isEmpty()) cmds.prepend(single_cmd);
    if (cmds.isEmpty()) {
      send_error(sock, req_id, QStringLiteral("Provide 'command' or 'commands'"));
      return;
    }
    if (win_->is_busy()) {
      send_error(sock, req_id, QStringLiteral("GUI is busy executing another task"));
      return;
    }
    const bool wait_done = params.value(QStringLiteral("wait")).toBool(true);
    const qsizetype c_start =
        win_->command_dock() ? win_->command_dock()->console_text().size() : 0;

    if (cmds.size() == 1) {
      win_->execute_command(cmds.first(), false);
    } else {
      win_->enqueue_commands(cmds);
    }
    finish_or_defer_command(sock, req_id, cmds.join(QStringLiteral("; ")), c_start, wait_done);
    return;
  }
  if (method == QStringLiteral("get_script")) {
    auto* cd = win_->command_dock();
    if (!cd) {
      send_error(sock, req_id, QStringLiteral("Command dock unavailable"));
      return;
    }
    QJsonObject res;
    res[QStringLiteral("text")] = cd->script_text();
    res[QStringLiteral("mode")] = cd->script_mode();
    send_result(sock, req_id, res);
    return;
  }
  if (method == QStringLiteral("set_script")) {
    auto* cd = win_->command_dock();
    if (!cd) {
      send_error(sock, req_id, QStringLiteral("Command dock unavailable"));
      return;
    }
    if (!params.contains(QStringLiteral("text"))) {
      send_error(sock, req_id, QStringLiteral("Missing 'text' field"));
      return;
    }
    const bool run_now = params.value(QStringLiteral("run")).toBool(false);
    if (run_now && win_->is_busy()) {
      send_error(sock, req_id, QStringLiteral("GUI is busy executing another task"));
      return;
    }
    const QString text = params.value(QStringLiteral("text")).toString();
    const QString mode = params.value(QStringLiteral("mode")).toString();
    cd->set_script_text(text, mode);
    if (params.value(QStringLiteral("show_tab")).toBool(false)) {
      cd->show_script_tab();
    }
    if (!run_now) {
      QJsonObject res;
      res[QStringLiteral("updated")] = true;
      res[QStringLiteral("mode")] = cd->script_mode();
      res[QStringLiteral("line_count")] = text.isEmpty() ? 0 : text.split('\n').size();
      send_result(sock, req_id, res);
      return;
    }
    const bool wait_done = params.value(QStringLiteral("wait")).toBool(true);
    const qsizetype c_start = cd->console_text().size();
    cd->trigger_run_script();
    finish_or_defer_command(sock, req_id, QStringLiteral("<Script tab>"), c_start, wait_done);
    return;
  }
  send_error(sock, req_id, QStringLiteral("Unknown method: ") + method);
}

void AgentBridge::finish_or_defer_command(QLocalSocket* sock,
                                          const QJsonValue& req_id,
                                          const QString& label,
                                          qsizetype console_start,
                                          bool wait_done) {
  if (!win_->is_busy() && !win_->has_queued_commands()) {
    const QString full =
        win_->command_dock() ? win_->command_dock()->console_text() : QString();
    QJsonObject res;
    res[QStringLiteral("command")] = label;
    res[QStringLiteral("task_ok")] = true;
    res[QStringLiteral("output")] = full.mid(console_start).trimmed();
    res[QStringLiteral("state")] = build_state_json();
    send_result(sock, req_id, res);
    return;
  }
  if (!wait_done) {
    QJsonObject res;
    res[QStringLiteral("command")] = label;
    res[QStringLiteral("accepted")] = true;
    res[QStringLiteral("busy")] = true;
    send_result(sock, req_id, res);
    return;
  }
  pending_.append(PendingCommand{sock, req_id, label, console_start});
}

void AgentBridge::on_async_finished(bool ok, const QString& err) {
  if (win_->is_busy() || win_->has_queued_commands()) return;
  const auto waiters = std::move(pending_);
  pending_.clear();
  const QString full =
      win_->command_dock() ? win_->command_dock()->console_text() : QString();
  const QJsonObject st = build_state_json();
  for (const auto& w : waiters) {
    if (!w.sock || w.sock->state() != QLocalSocket::ConnectedState) continue;
    QJsonObject res;
    res[QStringLiteral("command")] = w.cmd;
    res[QStringLiteral("task_ok")] = ok;
    if (!ok) res[QStringLiteral("task_error")] = err;
    res[QStringLiteral("output")] = full.mid(w.console_start).trimmed();
    res[QStringLiteral("state")] = st;
    send_result(w.sock, w.req_id, res);
  }
}

QJsonObject AgentBridge::build_ping_json() const {
  QJsonObject obj;
  obj[QStringLiteral("pong")] = true;
  obj[QStringLiteral("pid")] = QCoreApplication::applicationPid();
  obj[QStringLiteral("socket")] = socket_path_;
  obj[QStringLiteral("workbench")] =
      win_->workbench() == WorkbenchMode::Fem ? QStringLiteral("fem") : QStringLiteral("dagmc");
  obj[QStringLiteral("busy")] = win_->is_busy();
  obj[QStringLiteral("revision")] = static_cast<qint64>(win_->snapshot().revision);
  return obj;
}

QJsonObject AgentBridge::build_state_json() const {
  const ProjectSnapshot& s = win_->snapshot();
  QJsonObject obj;
  obj[QStringLiteral("pid")] = QCoreApplication::applicationPid();
  obj[QStringLiteral("socket")] = socket_path_;
  obj[QStringLiteral("busy")] = win_->is_busy();
  obj[QStringLiteral("workbench")] =
      win_->workbench() == WorkbenchMode::Fem ? QStringLiteral("fem") : QStringLiteral("dagmc");
  obj[QStringLiteral("revision")] = static_cast<qint64>(s.revision);
  obj[QStringLiteral("has_geometry")] = s.has_geometry;
  obj[QStringLiteral("has_facets")] = s.has_facets;
  obj[QStringLiteral("triangle_count")] = static_cast<qint64>(s.triangle_count);
  obj[QStringLiteral("tet_count")] = static_cast<qint64>(s.tet_count);
  obj[QStringLiteral("source_unit")] = QString::fromStdString(s.source_unit_name);
  obj[QStringLiteral("unit_scale")] = s.unit_scale;
  obj[QStringLiteral("graveyard")] = win_->pipeline_settings().graveyard;
  obj[QStringLiteral("errors")] = win_->problem_errors();
  obj[QStringLiteral("warnings")] = win_->problem_warnings();
  obj[QStringLiteral("watertight")] =
      win_->watertight_state() == 1 ? QStringLiteral("yes")
                                    : (win_->watertight_state() == 0 ? QStringLiteral("no")
                                                                     : QStringLiteral("unknown"));

  const auto& sel = win_->app_state()->selection();
  QJsonArray sel_arr;
  for (std::uint32_t vid : sel.volumes) sel_arr.append(static_cast<qint64>(vid));
  obj[QStringLiteral("selected_volumes")] = sel_arr;
  QJsonArray hid_arr;
  for (std::uint32_t vid : sel.hidden) hid_arr.append(static_cast<qint64>(vid));
  obj[QStringLiteral("hidden_volumes")] = hid_arr;

  QJsonArray vols;
  for (const auto& v : s.volumes) {
    QJsonObject vo;
    vo[QStringLiteral("id")] = static_cast<qint64>(v.id);
    vo[QStringLiteral("name")] = QString::fromStdString(v.name);
    vo[QStringLiteral("material")] = QString::fromStdString(v.material);
    vo[QStringLiteral("volume")] = v.volume;
    vo[QStringLiteral("bbox")] = bbox_json(v.bbox);
    vols.append(vo);
  }
  obj[QStringLiteral("volumes")] = vols;

  QJsonArray surfs;
  for (const auto& sf : s.surfaces) {
    QJsonObject so;
    so[QStringLiteral("id")] = static_cast<qint64>(sf.id);
    so[QStringLiteral("fwd_vol")] = static_cast<qint64>(sf.fwd_vol);
    so[QStringLiteral("rev_vol")] = static_cast<qint64>(sf.rev_vol);
    so[QStringLiteral("area")] = sf.area;
    so[QStringLiteral("bc")] = QString::fromStdString(sf.bc);
    surfs.append(so);
  }
  obj[QStringLiteral("surfaces")] = surfs;

  if (win_->command_dock()) {
    const QStringList lines = win_->command_dock()->console_text().split('\n');
    const qsizetype keep = std::min<qsizetype>(30, lines.size());
    obj[QStringLiteral("console_tail")] = lines.mid(lines.size() - keep).join('\n');
  }
  return obj;
}

void AgentBridge::send_result(QLocalSocket* sock, const QJsonValue& id, const QJsonObject& result) {
  QJsonObject msg;
  msg[QStringLiteral("id")] = id;
  msg[QStringLiteral("ok")] = true;
  msg[QStringLiteral("result")] = result;
  sock->write(QJsonDocument(msg).toJson(QJsonDocument::Compact) + '\n');
  sock->flush();
}

void AgentBridge::send_error(QLocalSocket* sock, const QJsonValue& id, const QString& message) {
  QJsonObject msg;
  msg[QStringLiteral("id")] = id;
  msg[QStringLiteral("ok")] = false;
  msg[QStringLiteral("error")] = message;
  sock->write(QJsonDocument(msg).toJson(QJsonDocument::Compact) + '\n');
  sock->flush();
}

}  // namespace meshx::gui
