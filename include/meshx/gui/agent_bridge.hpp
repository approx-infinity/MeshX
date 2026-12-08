// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QLocalServer>
#include <QLocalSocket>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVector>

namespace meshx::gui {

class MainWindow;

// Local UNIX-domain JSON-RPC bridge allowing external AI agents / meshx-mcp
// to inspect state and drive commands directly inside a live MeshX GUI window.
class AgentBridge : public QObject {
  Q_OBJECT
 public:
  explicit AgentBridge(MainWindow* win, QObject* parent = nullptr);
  ~AgentBridge() override;

  QString socket_path() const { return socket_path_; }
  bool is_listening() const { return server_ && server_->isListening(); }

  static QString runtime_dir();
  static QString discovery_file_path();

 private slots:
  void on_new_connection();
  void on_ready_read();
  void on_async_finished(bool ok, const QString& err);

 private:
  struct PendingCommand {
    QPointer<QLocalSocket> sock;
    QJsonValue req_id;
    QString cmd;
    qsizetype console_start = 0;
  };

  void handle_line(QLocalSocket* sock, const QByteArray& line);
  void finish_or_defer_command(QLocalSocket* sock,
                               const QJsonValue& req_id,
                               const QString& label,
                               qsizetype console_start,
                               bool wait_done);
  QJsonObject build_state_json() const;
  QJsonObject build_ping_json() const;
  void send_result(QLocalSocket* sock, const QJsonValue& id, const QJsonObject& result);
  void send_error(QLocalSocket* sock, const QJsonValue& id, const QString& message);
  void update_discovery(bool remove_self);

  MainWindow* win_ = nullptr;
  QLocalServer* server_ = nullptr;
  QString socket_path_;
  bool register_discovery_ = true;
  QHash<QLocalSocket*, QByteArray> rx_buffers_;
  QVector<PendingCommand> pending_;
};

}  // namespace meshx::gui
