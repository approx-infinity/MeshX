// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/terminal_panel.hpp"
#include "meshx/gui/design_tokens.hpp"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>

#if defined(__unix__)
#include <errno.h>
#include <fcntl.h>
#include <pty.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace meshx::gui {
namespace {

QColor ansi_16_color(int idx, const Tokens& t, bool dark) {
  switch (idx) {
    case 0: return dark ? QColor(30, 34, 42) : QColor(45, 52, 64);
    case 1: return QColor(t.status_error);
    case 2: return QColor(t.status_pass);
    case 3: return QColor(t.status_warn);
    case 4: return QColor(t.accent_primary);
    case 5: return QColor(t.status_bc);
    case 6: return QColor(t.status_info);
    case 7: return dark ? QColor(210, 216, 224) : QColor(228, 232, 238);
    case 8: return QColor(t.text_muted);
    case 9: return QColor(t.status_error).lighter(115);
    case 10: return QColor(t.status_pass).lighter(115);
    case 11: return QColor(t.status_warn).lighter(115);
    case 12: return QColor(t.accent_hover);
    case 13: return QColor(t.status_bc).lighter(115);
    case 14: return QColor(t.status_info).lighter(115);
    default: return QColor(t.text_on_accent);
  }
}

}  // namespace

TerminalCanvasWidget::TerminalCanvasWidget(QWidget* parent) : QWidget(parent) {
  setObjectName("TermCanvas");
  setFocusPolicy(Qt::StrongFocus);
  setAttribute(Qt::WA_InputMethodEnabled, true);
  setMouseTracking(false);

  font_ = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  font_.setPointSizeF(9.0);
  QFontMetrics fm(font_);
  cell_w_ = std::max(6, fm.horizontalAdvance(QLatin1Char('M')));
  cell_h_ = std::max(12, fm.height() + 2);
  ascent_ = fm.ascent() + 1;

  reap_timer_ = new QTimer(this);
  reap_timer_->setInterval(400);
  connect(reap_timer_, &QTimer::timeout, this, [this] {
#if defined(__unix__)
    if (child_pid_ > 0) {
      int st = 0;
      const pid_t w = ::waitpid(static_cast<pid_t>(child_pid_), &st, WNOHANG);
      if (w > 0) {
        child_pid_ = -1;
        stop_process();
        const int code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
        screen_.feed(QString("\r\n[process exited with code %1]\r\n").arg(code).toUtf8());
        update();
      }
    }
#endif
  });
}

TerminalCanvasWidget::~TerminalCanvasWidget() { stop_process(false); }

bool TerminalCanvasWidget::start_process(const QString& program, const QStringList& args,
                                         const QProcessEnvironment& env,
                                         const QString& working_dir) {
  stop_process(false);
  update_grid_size();
#if defined(__unix__)
  int master_fd = -1;
  int slave_fd = -1;
  struct winsize ws {};
  ws.ws_row = static_cast<unsigned short>(screen_.rows());
  ws.ws_col = static_cast<unsigned short>(screen_.cols());
  if (::openpty(&master_fd, &slave_fd, nullptr, nullptr, &ws) != 0) {
    screen_.feed(QByteArray("Error: openpty() failed.\r\n"));
    update();
    return false;
  }

  // Prepare raw C arrays before fork() for async-signal safety.
  const QByteArray prog_ba = program.toLocal8Bit();
  const QByteArray cwd_ba = working_dir.toLocal8Bit();
  std::vector<QByteArray> arg_store;
  arg_store.push_back(prog_ba);
  for (const QString& a : args) arg_store.push_back(a.toLocal8Bit());
  std::vector<char*> argv_ptrs;
  for (QByteArray& a : arg_store) argv_ptrs.push_back(a.data());
  argv_ptrs.push_back(nullptr);

  std::vector<QByteArray> env_store;
  for (const QString& kv : env.toStringList()) env_store.push_back(kv.toLocal8Bit());
  std::vector<char*> env_ptrs;
  for (QByteArray& e : env_store) env_ptrs.push_back(e.data());
  env_ptrs.push_back(nullptr);

  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(master_fd);
    ::close(slave_fd);
    return false;
  }
  if (pid == 0) {
    ::close(master_fd);
    ::setsid();
    ::ioctl(slave_fd, TIOCSCTTY, 0);
    ::dup2(slave_fd, STDIN_FILENO);
    ::dup2(slave_fd, STDOUT_FILENO);
    ::dup2(slave_fd, STDERR_FILENO);
    if (slave_fd > STDERR_FILENO) ::close(slave_fd);
    if (!cwd_ba.isEmpty() && ::chdir(cwd_ba.constData()) != 0) {}
    environ = env_ptrs.data();
    ::execvp(prog_ba.constData(), argv_ptrs.data());
    _exit(127);
  }

  ::close(slave_fd);
  const int flags = ::fcntl(master_fd, F_GETFL, 0);
  if (flags >= 0) ::fcntl(master_fd, F_SETFL, flags | O_NONBLOCK);

  master_fd_ = master_fd;
  child_pid_ = static_cast<qint64>(pid);
  notifier_ = new QSocketNotifier(master_fd_, QSocketNotifier::Read, this);
  connect(notifier_, &QSocketNotifier::activated, this, &TerminalCanvasWidget::on_pty_ready);
  reap_timer_->start();
  emit running_changed(true);
  return true;
#else
  (void)program; (void)args; (void)env; (void)working_dir;
  screen_.feed(QByteArray("Interactive PTY terminal is currently supported on Linux/POSIX.\r\n"));
  update();
  return false;
#endif
}

void TerminalCanvasWidget::stop_process(bool emit_signal) {
  if (reap_timer_) reap_timer_->stop();
  if (notifier_) {
    notifier_->setEnabled(false);
    notifier_->deleteLater();
    notifier_ = nullptr;
  }
#if defined(__unix__)
  if (master_fd_ >= 0) {
    ::close(master_fd_);
    master_fd_ = -1;
  }
  if (child_pid_ > 0) {
    ::kill(static_cast<pid_t>(child_pid_), SIGHUP);
    int st = 0;
    ::waitpid(static_cast<pid_t>(child_pid_), &st, WNOHANG);
    child_pid_ = -1;
  }
#endif
  if (emit_signal) emit running_changed(false);
}

void TerminalCanvasWidget::on_pty_ready() {
#if defined(__unix__)
  if (master_fd_ < 0) return;
  QByteArray total;
  bool eof_hit = false;
  char buf[8192];
  for (int iter = 0; iter < 32; ++iter) {
    const ssize_t n = ::read(master_fd_, buf, sizeof(buf));
    if (n > 0) {
      total.append(buf, static_cast<int>(n));
    } else if (n == 0) {
      eof_hit = true;
      break;
    } else {
      if (errno != EAGAIN && errno != EWOULDBLOCK) eof_hit = true;
      break;
    }
  }
  if (!total.isEmpty()) {
    const int prev_hist = screen_.scrollback_size();
    const QString old_title = screen_.window_title();
    screen_.feed(total, [this](const QByteArray& reply) { send_input(reply); });
    const int new_hist = screen_.scrollback_size();
    if (scroll_offset_ > 0 && new_hist >= prev_hist) {
      scroll_offset_ = std::min(new_hist, scroll_offset_ + (new_hist - prev_hist));
    } else {
      scroll_offset_ = 0;
    }
    if (screen_.window_title() != old_title) emit title_changed(screen_.window_title());
    emit scroll_state_changed(new_hist, scroll_offset_, screen_.rows());
    emit output_received();
    update();
  }
  if (eof_hit) stop_process();
#endif
}

void TerminalCanvasWidget::send_input(const QByteArray& bytes) {
#if defined(__unix__)
  if (master_fd_ < 0 || bytes.isEmpty()) return;
  const char* ptr = bytes.constData();
  ssize_t rem = bytes.size();
  while (rem > 0) {
    const ssize_t w = ::write(master_fd_, ptr, static_cast<std::size_t>(rem));
    if (w > 0) { ptr += w; rem -= w; }
    else if (w < 0 && errno == EINTR) continue;
    else break;
  }
#else
  (void)bytes;
#endif
}

void TerminalCanvasWidget::clear_terminal() {
  screen_.clear_all();
  scroll_offset_ = 0;
  sel_r0_ = -1;
  emit scroll_state_changed(0, 0, screen_.rows());
  update();
}

void TerminalCanvasWidget::set_scroll_offset(int offset) {
  const int hist = screen_.scrollback_size();
  const int next = std::clamp(offset, 0, hist);
  if (next != scroll_offset_) {
    scroll_offset_ = next;
    emit scroll_state_changed(hist, scroll_offset_, screen_.rows());
    update();
  }
}

void TerminalCanvasWidget::update_grid_size() {
  const int cols = std::max(20, (width() - 12) / cell_w_);
  const int rows = std::max(4, (height() - 8) / cell_h_);
  screen_.resize(rows, cols);
  emit scroll_state_changed(screen_.scrollback_size(), scroll_offset_, screen_.rows());
#if defined(__unix__)
  if (master_fd_ >= 0) {
    struct winsize ws {};
    ws.ws_row = static_cast<unsigned short>(rows);
    ws.ws_col = static_cast<unsigned short>(cols);
    ::ioctl(master_fd_, TIOCSWINSZ, &ws);
  }
#endif
}

void TerminalCanvasWidget::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  update_grid_size();
}

QColor TerminalCanvasWidget::resolve_color(const VtCell& cell, bool foreground, bool dark_theme) const {
  const Tokens& t = tokens_for(active_theme_mode());
  const bool true_c = foreground ? cell.fg_true : cell.bg_true;
  const std::uint32_t rgb = foreground ? cell.fg_rgb : cell.bg_rgb;
  const int idx = foreground ? cell.fg_idx : cell.bg_idx;
  if (true_c) {
    return QColor(static_cast<int>((rgb >> 16) & 0xFF),
                  static_cast<int>((rgb >> 8) & 0xFF),
                  static_cast<int>(rgb & 0xFF));
  }
  if (idx >= 0) return ansi_16_color(idx, t, dark_theme);
  return QColor(foreground ? t.text_primary : t.bg_base);
}

void TerminalCanvasWidget::paintEvent(QPaintEvent*) {
  const ThemeMode mode = active_theme_mode();
  const Tokens& t = tokens_for(mode);
  const bool dark = (mode == ThemeMode::Dark);
  QPainter p(this);
  p.setFont(font_);
  p.fillRect(rect(), QColor(t.bg_base));

  const int pad_x = 6;
  const int pad_y = 4;
  const int hist = screen_.scrollback_size();
  scroll_offset_ = std::clamp(scroll_offset_, 0, hist);

  int sr0 = sel_r0_, sc0 = sel_c0_, sr1 = sel_r1_, sc1 = sel_c1_;
  if (sr0 > sr1 || (sr0 == sr1 && sc0 > sc1)) {
    std::swap(sr0, sr1);
    std::swap(sc0, sc1);
  }
  const bool has_sel = (sr0 >= 0);

  for (int r = 0; r < screen_.rows(); ++r) {
    const int abs_idx = hist - scroll_offset_ + r;
    const auto& row = (abs_idx < hist) ? screen_.line_at_history(abs_idx)
                                       : screen_.visible_row(abs_idx - hist);
    const int y = pad_y + r * cell_h_;
    for (int c = 0; c < screen_.cols(); ++c) {
      const VtCell& cell = row[static_cast<std::size_t>(c)];
      const int x = pad_x + c * cell_w_;
      const QRect cell_rc(x, y, cell_w_, cell_h_);

      bool sel = false;
      if (has_sel && r >= sr0 && r <= sr1) {
        if (sr0 == sr1) sel = (c >= sc0 && c <= sc1);
        else if (r == sr0) sel = (c >= sc0);
        else if (r == sr1) sel = (c <= sc1);
        else sel = true;
      }

      QColor fg = resolve_color(cell, !cell.inverse, dark);
      QColor bg = resolve_color(cell, cell.inverse, dark);
      if (cell.inverse && !cell.fg_true && cell.fg_idx < 0 && !cell.bg_true && cell.bg_idx < 0) {
        fg = QColor(t.bg_base);
        bg = QColor(t.text_primary);
      }
      if (sel) {
        bg = QColor(t.accent_subtle);
      }
      if (bg != QColor(t.bg_base)) p.fillRect(cell_rc, bg);

      const bool at_cursor = (scroll_offset_ == 0 && screen_.cursor_visible() &&
                              r == screen_.cursor_row() && c == screen_.cursor_col());
      if (at_cursor) {
        p.fillRect(cell_rc, QColor(t.accent_primary));
        fg = QColor(t.text_on_accent);
      }

      if (cell.ch != QLatin1Char(' ')) {
        if (cell.bold != font_.bold()) {
          QFont f = font_;
          f.setBold(cell.bold);
          p.setFont(f);
        }
        p.setPen((cell.dim && !at_cursor) ? QColor(t.text_muted) : fg);
        p.drawText(x, y + ascent_, QString(cell.ch));
        if (cell.bold) p.setFont(font_);
      }
    }
  }
}

}  // namespace meshx::gui
