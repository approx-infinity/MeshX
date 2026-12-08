// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QByteArray>
#include <QChar>
#include <QString>
#include <cstdint>
#include <functional>
#include <vector>

namespace meshx::gui {

struct VtCell {
  QChar ch = QLatin1Char(' ');
  std::uint32_t fg_rgb = 0;
  std::uint32_t bg_rgb = 0;
  std::int8_t fg_idx = -1;  // 0..15 standard/bright ANSI palette, -1 = default
  std::int8_t bg_idx = -1;
  bool fg_true = false;
  bool bg_true = false;
  bool bold = false;
  bool dim = false;
  bool inverse = false;
};

/// Lightweight headless VT100 / ANSI / xterm-256color screen buffer for PTY UIs
/// (supports bash, Claude Code, Gemini CLI, and OpenAI Codex CLI).
class VtScreen {
 public:
  explicit VtScreen(int rows = 24, int cols = 80, int max_scrollback = 2000);

  void resize(int rows, int cols);
  void clear_all();
  void feed(const QByteArray& bytes, const std::function<void(const QByteArray&)>& write_back = {});

  int rows() const { return rows_; }
  int cols() const { return cols_; }
  int cursor_row() const { return cur_r_; }
  int cursor_col() const { return cur_c_; }
  bool cursor_visible() const { return cursor_visible_; }
  bool app_cursor_keys() const { return app_cursor_keys_; }
  bool bracketed_paste() const { return bracketed_paste_; }
  bool alt_screen_active() const { return alt_active_; }
  bool mouse_tracking() const { return mouse_tracking_; }
  bool mouse_sgr() const { return mouse_sgr_; }
  bool alt_scroll() const { return alt_scroll_; }
  int scrollback_size() const { return alt_active_ ? 0 : static_cast<int>(scrollback_.size()); }

  const std::vector<VtCell>& line_at_history(int hist_idx) const;
  const std::vector<VtCell>& visible_row(int r) const;
  QString plain_text() const;
  QString window_title() const { return title_; }

 private:
  void put_codepoint(char32_t cp);
  void line_feed();
  void reverse_index();
  void scroll_up(int top, int bottom, int n);
  void scroll_down(int top, int bottom, int n);
  void erase_in_line(int mode);
  void erase_in_display(int mode);
  void dispatch_csi(const QByteArray& params, char fin,
                    const std::function<void(const QByteArray&)>& write_back);
  void apply_sgr(const std::vector<int>& args);
  void switch_alt_screen(bool enter);

  int rows_ = 24;
  int cols_ = 80;
  int max_scrollback_ = 2000;
  int cur_r_ = 0;
  int cur_c_ = 0;
  int saved_r_ = 0;
  int saved_c_ = 0;
  int scroll_top_ = 0;
  int scroll_bottom_ = 23;
  bool wrap_pending_ = false;
  bool cursor_visible_ = true;
  bool app_cursor_keys_ = false;
  bool bracketed_paste_ = false;
  bool alt_active_ = false;
  bool mouse_tracking_ = false;
  bool mouse_sgr_ = false;
  bool alt_scroll_ = false;

  VtCell cur_attr_;
  VtCell saved_attr_;
  std::vector<std::vector<VtCell>> grid_;
  std::vector<std::vector<VtCell>> saved_grid_;
  std::vector<std::vector<VtCell>> scrollback_;

  enum class ParseState { Ground, Esc, Csi, Osc, OscEsc, Charset };
  ParseState state_ = ParseState::Ground;
  QByteArray esc_buf_;
  QByteArray utf8_buf_;
  QString title_;
};

}  // namespace meshx::gui
