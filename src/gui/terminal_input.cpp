// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/terminal_panel.hpp"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QWheelEvent>

#include <algorithm>

namespace meshx::gui {

void TerminalCanvasWidget::inputMethodEvent(QInputMethodEvent* event) {
  if (!event->commitString().isEmpty()) send_input(event->commitString().toUtf8());
  event->accept();
}

bool TerminalCanvasWidget::event(QEvent* ev) {
  if (ev->type() == QEvent::ShortcutOverride) {
    auto* ke = static_cast<QKeyEvent*>(ev);
    if (ke->key() != Qt::Key_F12) {
      ev->accept();
      return true;
    }
  } else if (ev->type() == QEvent::KeyPress) {
    auto* ke = static_cast<QKeyEvent*>(ev);
    if (ke->key() == Qt::Key_Tab) {
      send_input("\t");
      return true;
    }
    if (ke->key() == Qt::Key_Backtab) {
      send_input("\x1b[Z");
      return true;
    }
  }
  return QWidget::event(ev);
}

void TerminalCanvasWidget::keyPressEvent(QKeyEvent* event) {
  if ((event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) ==
      (Qt::ControlModifier | Qt::ShiftModifier)) {
    if (event->key() == Qt::Key_C) { copy_selection(); return; }
    if (event->key() == Qt::Key_V) { paste_clipboard(); return; }
  }
  if (!screen_.alt_screen_active() && (event->modifiers() & Qt::ShiftModifier)) {
    if (event->key() == Qt::Key_PageUp) {
      set_scroll_offset(scroll_offset_ + std::max(1, screen_.rows() - 2));
      return;
    }
    if (event->key() == Qt::Key_PageDown) {
      set_scroll_offset(scroll_offset_ - std::max(1, screen_.rows() - 2));
      return;
    }
    if (event->key() == Qt::Key_Home) {
      set_scroll_offset(screen_.scrollback_size());
      return;
    }
    if (event->key() == Qt::Key_End) {
      set_scroll_offset(0);
      return;
    }
  }
  if (scroll_offset_ > 0 && !(event->modifiers() & Qt::ShiftModifier && event->key() == Qt::Key_Shift)) {
    set_scroll_offset(0);
  }
  const bool app = screen_.app_cursor_keys();
  switch (event->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter: send_input("\r"); return;
    case Qt::Key_Backspace: send_input("\x7f"); return;
    case Qt::Key_Tab: send_input("\t"); return;
    case Qt::Key_Backtab: send_input("\x1b[Z"); return;
    case Qt::Key_Escape: send_input("\x1b"); return;
    case Qt::Key_Up: send_input(app ? "\x1bOA" : "\x1b[A"); return;
    case Qt::Key_Down: send_input(app ? "\x1bOB" : "\x1b[B"); return;
    case Qt::Key_Right: send_input(app ? "\x1bOC" : "\x1b[C"); return;
    case Qt::Key_Left: send_input(app ? "\x1bOD" : "\x1b[D"); return;
    case Qt::Key_Home: send_input("\x1b[H"); return;
    case Qt::Key_End: send_input("\x1b[F"); return;
    case Qt::Key_Insert: send_input("\x1b[2~"); return;
    case Qt::Key_Delete: send_input("\x1b[3~"); return;
    case Qt::Key_PageUp: send_input("\x1b[5~"); return;
    case Qt::Key_PageDown: send_input("\x1b[6~"); return;
    default: break;
  }
  if ((event->modifiers() & Qt::ControlModifier) && !(event->modifiers() & Qt::AltModifier)) {
    const int k = event->key();
    if (k >= Qt::Key_A && k <= Qt::Key_Z) {
      const char ctrl = static_cast<char>(k - Qt::Key_A + 1);
      send_input(QByteArray(1, ctrl));
      return;
    }
  }
  const QString txt = event->text();
  if ((event->modifiers() & Qt::AltModifier) && !txt.isEmpty()) {
    send_input("\x1b" + txt.toUtf8());
    return;
  }
  if (!txt.isEmpty()) send_input(txt.toUtf8());
  else QWidget::keyPressEvent(event);
}

std::pair<int, int> TerminalCanvasWidget::cell_at_pos(const QPoint& pt) const {
  const int c = std::clamp((pt.x() - 6) / cell_w_, 0, screen_.cols() - 1);
  const int r = std::clamp((pt.y() - 4) / cell_h_, 0, screen_.rows() - 1);
  return {r, c};
}

void TerminalCanvasWidget::mousePressEvent(QMouseEvent* event) {
  setFocus(Qt::MouseFocusReason);
  if (event->button() == Qt::MiddleButton) { paste_clipboard(); return; }
  if (event->button() == Qt::LeftButton) {
    selecting_ = true;
    auto [r, c] = cell_at_pos(event->pos());
    sel_r0_ = sel_r1_ = r;
    sel_c0_ = sel_c1_ = c;
    update();
  }
}

void TerminalCanvasWidget::mouseMoveEvent(QMouseEvent* event) {
  if (!selecting_) return;
  auto [r, c] = cell_at_pos(event->pos());
  sel_r1_ = r;
  sel_c1_ = c;
  update();
}

void TerminalCanvasWidget::mouseReleaseEvent(QMouseEvent*) { selecting_ = false; }

void TerminalCanvasWidget::wheelEvent(QWheelEvent* event) {
  int delta = event->angleDelta().y();
  if (delta == 0 && !event->pixelDelta().isNull()) {
    delta = event->pixelDelta().y() * 3;
  }
  if (delta == 0) {
    event->ignore();
    return;
  }
  wheel_accum_ += delta;
  constexpr int kStepUnits = 40;
  int steps = wheel_accum_ / kStepUnits;
  wheel_accum_ -= steps * kStepUnits;
  if (steps == 0) {
    steps = (delta > 0) ? 1 : -1;
    wheel_accum_ = 0;
  }

  if (screen_.mouse_tracking()) {
    const auto [r, c] = cell_at_pos(event->position().toPoint());
    const int btn = (steps > 0) ? 64 : 65;
    const int count = std::min(6, std::abs(steps));
    for (int k = 0; k < count; ++k) {
      if (screen_.mouse_sgr()) {
        send_input(QByteArray("\x1b[<") + QByteArray::number(btn) + ';' +
                   QByteArray::number(c + 1) + ';' + QByteArray::number(r + 1) + 'M');
      } else {
        QByteArray legacy("\x1b[M");
        legacy.append(static_cast<char>(32 + btn));
        legacy.append(static_cast<char>(32 + std::min(222, c + 1)));
        legacy.append(static_cast<char>(32 + std::min(222, r + 1)));
        send_input(legacy);
      }
    }
    event->accept();
    return;
  }

  if (screen_.alt_screen_active()) {
    const QByteArray seq = (steps > 0)
                               ? (screen_.app_cursor_keys() ? QByteArray("\x1bOA") : QByteArray("\x1b[A"))
                               : (screen_.app_cursor_keys() ? QByteArray("\x1bOB") : QByteArray("\x1b[B"));
    const int lines = std::min(9, std::abs(steps) * 3);
    for (int k = 0; k < lines; ++k) send_input(seq);
    event->accept();
    return;
  }

  set_scroll_offset(scroll_offset_ + steps * 3);
  event->accept();
}

void TerminalCanvasWidget::contextMenuEvent(QContextMenuEvent* event) {
  QMenu menu(this);
  menu.addAction("Copy", this, &TerminalCanvasWidget::copy_selection);
  menu.addAction("Paste", this, &TerminalCanvasWidget::paste_clipboard);
  menu.addSeparator();
  menu.addAction("Clear", this, &TerminalCanvasWidget::clear_terminal);
  menu.exec(event->globalPos());
}

QString TerminalCanvasWidget::selected_text() const {
  if (sel_r0_ < 0) return {};
  int r0 = sel_r0_, c0 = sel_c0_, r1 = sel_r1_, c1 = sel_c1_;
  if (r0 > r1 || (r0 == r1 && c0 > c1)) { std::swap(r0, r1); std::swap(c0, c1); }
  const int hist = screen_.scrollback_size();
  QStringList lines;
  for (int r = r0; r <= r1; ++r) {
    const int abs_idx = hist - scroll_offset_ + r;
    if (abs_idx < 0 || abs_idx >= hist + screen_.rows()) continue;
    const auto& row = (abs_idx < hist) ? screen_.line_at_history(abs_idx)
                                       : screen_.visible_row(abs_idx - hist);
    const int start_c = (r == r0) ? c0 : 0;
    const int end_c = (r == r1) ? c1 : (screen_.cols() - 1);
    QString line;
    for (int c = start_c; c <= end_c && c < static_cast<int>(row.size()); ++c) {
      line.append(row[static_cast<std::size_t>(c)].ch);
    }
    while (line.endsWith(' ')) line.chop(1);
    lines.append(line);
  }
  return lines.join('\n');
}

void TerminalCanvasWidget::copy_selection() {
  const QString s = selected_text();
  if (!s.isEmpty()) QApplication::clipboard()->setText(s);
}

void TerminalCanvasWidget::paste_clipboard() {
  const QByteArray txt = QApplication::clipboard()->text().toUtf8();
  if (txt.isEmpty()) return;
  if (screen_.bracketed_paste()) send_input("\x1b[200~" + txt + "\x1b[201~");
  else send_input(txt);
}

}  // namespace meshx::gui
