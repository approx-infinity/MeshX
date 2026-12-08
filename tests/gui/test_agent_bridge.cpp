// SPDX-License-Identifier: BSD-3-Clause
#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLocalSocket>
#include <QPixmap>
#include <QScrollBar>
#include <QSurfaceFormat>
#include <QWheelEvent>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>

#include "meshx/gui/agent_bridge.hpp"
#include "meshx/gui/command_dock.hpp"
#include "meshx/gui/main_window.hpp"
#include "meshx/gui/terminal_panel.hpp"
#include "meshx/gui/vt_screen.hpp"

#define BRIDGE_REQUIRE(cond)                                                          \
  do {                                                                                \
    if (!(cond)) {                                                                    \
      throw std::runtime_error(std::string("Requirement failed: ") + #cond +          \
                               " at " + __FILE__ + ":" + std::to_string(__LINE__));   \
    }                                                                                 \
  } while (false)

namespace {

QJsonObject rpc_call(const QString& sock_path,
                     int id,
                     const QString& method,
                     const QJsonObject& params = {}) {
  QLocalSocket sock;
  sock.connectToServer(sock_path);
  QElapsedTimer conn_timer;
  conn_timer.start();
  while (sock.state() != QLocalSocket::ConnectedState && conn_timer.elapsed() < 3000) {
    QCoreApplication::processEvents();
  }
  BRIDGE_REQUIRE(sock.state() == QLocalSocket::ConnectedState);

  QJsonObject req;
  req[QStringLiteral("id")] = id;
  req[QStringLiteral("method")] = method;
  req[QStringLiteral("params")] = params;
  sock.write(QJsonDocument(req).toJson(QJsonDocument::Compact) + '\n');
  sock.flush();

  QByteArray buf;
  QElapsedTimer wait_timer;
  wait_timer.start();
  while (!buf.contains('\n') && wait_timer.elapsed() < 15000) {
    QCoreApplication::processEvents();
    buf.append(sock.readAll());
  }
  BRIDGE_REQUIRE(buf.contains('\n'));
  const QByteArray line = buf.left(buf.indexOf('\n')).trimmed();
  const auto doc = QJsonDocument::fromJson(line);
  BRIDGE_REQUIRE(doc.isObject());
  return doc.object();
}

}  // namespace

int main(int argc, char** argv) {
  QSurfaceFormat fmt;
  fmt.setVersion(3, 3);
  fmt.setProfile(QSurfaceFormat::CoreProfile);
  QSurfaceFormat::setDefaultFormat(fmt);

  const auto tmp_dir = std::filesystem::temp_directory_path() / "meshx_agent_bridge_test";
  std::filesystem::create_directories(tmp_dir);
  const auto sock_file = tmp_dir / "bridge_test.sock";
  const auto stl_path = tmp_dir / "tet.stl";
  qputenv("MESHX_GUI_SOCKET", QByteArray::fromStdString(sock_file.string()));

  {
    FILE* f = std::fopen(stl_path.string().c_str(), "w");
    BRIDGE_REQUIRE(f != nullptr);
    std::fputs(
        "solid tet\n"
        "facet normal 0 0 -1\n outer loop\n  vertex 0 0 0\n  vertex 0 1 0\n  vertex 1 0 0\n endloop\nendfacet\n"
        "facet normal 0 -1 0\n outer loop\n  vertex 0 0 0\n  vertex 1 0 0\n  vertex 0 0 1\n endloop\nendfacet\n"
        "facet normal -1 0 0\n outer loop\n  vertex 0 0 0\n  vertex 0 0 1\n  vertex 0 1 0\n endloop\nendfacet\n"
        "facet normal 1 1 1\n outer loop\n  vertex 1 0 0\n  vertex 0 1 0\n  vertex 0 0 1\n endloop\nendfacet\n"
        "endsolid tet\n",
        f);
    std::fclose(f);
  }

  QApplication app(argc, argv);
  meshx::gui::MainWindow win;
  BRIDGE_REQUIRE(win.agent_bridge() != nullptr);
  BRIDGE_REQUIRE(win.agent_bridge()->is_listening());
  const QString sp = win.agent_bridge()->socket_path();

  // 1. ping
  const QJsonObject ping_resp = rpc_call(sp, 1, QStringLiteral("ping"));
  BRIDGE_REQUIRE(ping_resp.value(QStringLiteral("ok")).toBool());
  BRIDGE_REQUIRE(ping_resp.value(QStringLiteral("result")).toObject().value(QStringLiteral("pong")).toBool());

  // 2. Async import via execute_command(wait=true)
  QJsonObject imp_params;
  imp_params[QStringLiteral("command")] =
      QStringLiteral("import \"") + QString::fromStdString(stl_path.string()) + QStringLiteral("\"");
  imp_params[QStringLiteral("wait")] = true;
  const QJsonObject imp_resp = rpc_call(sp, 2, QStringLiteral("execute_command"), imp_params);
  BRIDGE_REQUIRE(imp_resp.value(QStringLiteral("ok")).toBool());
  const QJsonObject imp_res = imp_resp.value(QStringLiteral("result")).toObject();
  BRIDGE_REQUIRE(imp_res.value(QStringLiteral("task_ok")).toBool());
  BRIDGE_REQUIRE(imp_res.value(QStringLiteral("state")).toObject().value(QStringLiteral("volumes")).toArray().size() == 1);

  // 3. Synchronous command (`material`) + state check
  QJsonObject mat_params;
  mat_params[QStringLiteral("command")] = QStringLiteral("material * tungsten");
  const QJsonObject mat_resp = rpc_call(sp, 3, QStringLiteral("execute_command"), mat_params);
  BRIDGE_REQUIRE(mat_resp.value(QStringLiteral("ok")).toBool());
  const auto vols = mat_resp.value(QStringLiteral("result"))
                        .toObject()
                        .value(QStringLiteral("state"))
                        .toObject()
                        .value(QStringLiteral("volumes"))
                        .toArray();
  BRIDGE_REQUIRE(vols.size() == 1);
  BRIDGE_REQUIRE(vols.at(0).toObject().value(QStringLiteral("material")).toString() == QStringLiteral("tungsten"));

  // 4. select_volumes + set_workbench
  QJsonObject sel_params;
  sel_params[QStringLiteral("volume_ids")] = QJsonArray{1};
  const QJsonObject sel_resp = rpc_call(sp, 4, QStringLiteral("select_volumes"), sel_params);
  BRIDGE_REQUIRE(sel_resp.value(QStringLiteral("ok")).toBool());
  BRIDGE_REQUIRE(sel_resp.value(QStringLiteral("result"))
                     .toObject()
                     .value(QStringLiteral("selected_volumes"))
                     .toArray()
                     .contains(1));

  QJsonObject wb_params;
  wb_params[QStringLiteral("workbench")] = QStringLiteral("fem");
  const QJsonObject wb_resp = rpc_call(sp, 5, QStringLiteral("set_workbench"), wb_params);
  BRIDGE_REQUIRE(wb_resp.value(QStringLiteral("ok")).toBool());
  BRIDGE_REQUIRE(wb_resp.value(QStringLiteral("result")).toObject().value(QStringLiteral("workbench")).toString() == QStringLiteral("fem"));

  // Switch back to DAGMC
  wb_params[QStringLiteral("workbench")] = QStringLiteral("dagmc");
  rpc_call(sp, 6, QStringLiteral("set_workbench"), wb_params);

  // 5. Unknown method yields ok=false cleanly
  const QJsonObject err_resp = rpc_call(sp, 7, QStringLiteral("no_such_method"));
  BRIDGE_REQUIRE(!err_resp.value(QStringLiteral("ok")).toBool());

  // 6. Verify AgentBridge set_script & get_script on CommandDockWidget
  BRIDGE_REQUIRE(win.command_dock() != nullptr);
  QJsonObject ss_params;
  ss_params[QStringLiteral("text")] = QStringLiteral("material * copper");
  ss_params[QStringLiteral("mode")] = QStringLiteral("cli");
  ss_params[QStringLiteral("run")] = true;
  const QJsonObject ss_resp = rpc_call(sp, 8, QStringLiteral("set_script"), ss_params);
  BRIDGE_REQUIRE(ss_resp.value(QStringLiteral("ok")).toBool());
  BRIDGE_REQUIRE(ss_resp.value(QStringLiteral("result"))
                     .toObject()
                     .value(QStringLiteral("state"))
                     .toObject()
                     .value(QStringLiteral("volumes"))
                     .toArray()
                     .at(0)
                     .toObject()
                     .value(QStringLiteral("material"))
                     .toString() == QStringLiteral("copper"));

  const QJsonObject gs_resp = rpc_call(sp, 9, QStringLiteral("get_script"));
  BRIDGE_REQUIRE(gs_resp.value(QStringLiteral("ok")).toBool());
  BRIDGE_REQUIRE(gs_resp.value(QStringLiteral("result")).toObject().value(QStringLiteral("text")).toString() ==
                 QStringLiteral("material * copper"));
  BRIDGE_REQUIRE(gs_resp.value(QStringLiteral("result")).toObject().value(QStringLiteral("mode")).toString() ==
                 QStringLiteral("cli"));

  // 7. VtScreen ANSI/VT100/alt-screen/mouse-tracking + live TerminalPanel PTY in bottom dock
  {
    meshx::gui::VtScreen vt(10, 40);
    vt.feed(QByteArray("hello world\x1b[6GMeshX\r\nsecond\x1b[38;2;10;20;30m!\x1b[0m"));
    BRIDGE_REQUIRE(vt.plain_text().contains(QStringLiteral("helloMeshXd")));
    BRIDGE_REQUIRE(vt.plain_text().contains(QStringLiteral("second!")));
    vt.feed(QByteArray("\x1b[?1049h\x1b[?1000h\x1b[?1006hALT SCREEN"));
    BRIDGE_REQUIRE(vt.alt_screen_active() && vt.mouse_tracking() && vt.mouse_sgr());
    vt.feed(QByteArray("\x1b[?1000l\x1b[?1049l"));
    BRIDGE_REQUIRE(!vt.alt_screen_active() && !vt.mouse_tracking());
    BRIDGE_REQUIRE(vt.plain_text().contains(QStringLiteral("second!")));
    BRIDGE_REQUIRE(!vt.plain_text().contains(QStringLiteral("ALT SCREEN")));
  }

  auto* term = win.command_dock()->terminal_panel();
  BRIDGE_REQUIRE(term != nullptr);
  BRIDGE_REQUIRE(term->bridge_socket() == sp);
  BRIDGE_REQUIRE(term->mcp_json_snippet().contains(sp));
  BRIDGE_REQUIRE(term->codex_toml_snippet().contains(sp));
  win.command_dock()->show_terminal_tab();
  BRIDGE_REQUIRE(win.command_dock()->is_terminal_active());
  term->resize(640, 240);
  if (auto* cv = term->findChild<meshx::gui::TerminalCanvasWidget*>(QStringLiteral("TermCanvas"))) {
    cv->resize(620, 200);
  }
  QApplication::processEvents();
  term->start_command(
      QStringLiteral("/bin/sh"),
      {QStringLiteral("-c"), QStringLiteral("printf 'PTY_OK:%s\\n' \"$MESHX_GUI_SOCKET\"; seq 1 50; echo SEQ_DONE")});
  QElapsedTimer pt;
  pt.start();
  while (pt.elapsed() < 2000 && !term->transcript_text().contains(QStringLiteral("SEQ_DONE"))) {
    QApplication::processEvents(QEventLoop::AllEvents, 20);
  }
  QString flat_out = term->transcript_text();
  flat_out.remove(QLatin1Char('\n'));
  BRIDGE_REQUIRE(flat_out.contains(QStringLiteral("PTY_OK:") + sp));
  // Verify terminal wheel scroll & scrollbar update cleanly
  auto* term_sb = term->findChild<QScrollBar*>(QStringLiteral("TermScrollBar"));
  BRIDGE_REQUIRE(term_sb != nullptr && term_sb->maximum() > 0);
  if (auto* canvas = term->findChild<meshx::gui::TerminalCanvasWidget*>(QStringLiteral("TermCanvas"))) {
    QWheelEvent whe(QPointF(50, 50), QPointF(50, 50), QPoint(0, 0), QPoint(0, 120),
                    Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(canvas, &whe);
    BRIDGE_REQUIRE(canvas->scroll_offset() > 0);
  }
  // Verify shortcut-bound letters ('f', 'w', 'x', 't') trigger ShortcutOverride accept on canvas.
  if (auto* canvas = term->findChild<meshx::gui::TerminalCanvasWidget*>(QStringLiteral("TermCanvas"))) {
    for (const auto& [qt_key, txt] : std::vector<std::pair<Qt::Key, QString>>{
             {Qt::Key_F, QStringLiteral("f")},
             {Qt::Key_W, QStringLiteral("w")},
             {Qt::Key_X, QStringLiteral("x")},
             {Qt::Key_T, QStringLiteral("t")},
         }) {
      QKeyEvent ov(QEvent::ShortcutOverride, qt_key, Qt::NoModifier, txt);
      QApplication::sendEvent(canvas, &ov);
      BRIDGE_REQUIRE(ov.isAccepted());
    }
  }
  const QPixmap term_grab = term->grab();
  BRIDGE_REQUIRE(!term_grab.isNull() && term_grab.width() > 0 && term_grab.height() > 0);

  const QString bin_dir = term->runtime_bin_dir();
  BRIDGE_REQUIRE(QFileInfo::exists(bin_dir + QStringLiteral("/meshx-gui-ctl")));
  BRIDGE_REQUIRE(QFileInfo::exists(bin_dir + QStringLiteral("/meshx-mcp")));
  BRIDGE_REQUIRE(QFileInfo::exists(bin_dir + QStringLiteral("/codex")));
  BRIDGE_REQUIRE(QFileInfo::exists(bin_dir + QStringLiteral("/claude")));
  BRIDGE_REQUIRE(QFileInfo::exists(bin_dir + QStringLiteral("/meshx_bashrc")));
  term->start_command(
      QStringLiteral("/bin/bash"),
      {QStringLiteral("-c"),
       QStringLiteral(". \"%1/meshx_bashrc\"; printf 'WHICH:%s\\n' \"$(command -v codex)\"; "
                      "meshx-gui-ctl set-script --mode python --text 'import paramak\nresult = 42' && echo CTL_DONE")
           .arg(bin_dir)});
  QElapsedTimer ctl_t;
  ctl_t.start();
  while (ctl_t.elapsed() < 3000 && !term->transcript_text().contains(QStringLiteral("CTL_DONE"))) {
    QApplication::processEvents(QEventLoop::AllEvents, 20);
  }
  BRIDGE_REQUIRE(term->transcript_text().contains(QStringLiteral("WHICH:") + bin_dir + QStringLiteral("/codex")));
  BRIDGE_REQUIRE(win.command_dock()->script_mode() == QStringLiteral("python"));
  BRIDGE_REQUIRE(win.command_dock()->script_text().contains(QStringLiteral("result = 42")));
  // Writing script via meshx-gui-ctl must NOT switch away from the active Terminal tab!
  BRIDGE_REQUIRE(win.command_dock()->is_terminal_active());

  std::puts("GUI AgentBridge tests PASSED!");
  return 0;
}
