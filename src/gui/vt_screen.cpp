// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/vt_screen.hpp"

#include <QStringList>
#include <algorithm>

namespace meshx::gui {
namespace {

std::uint32_t xterm_256_rgb(int idx) {
  static constexpr std::uint8_t kStd[16][3] = {
      {30, 34, 42},    {224, 108, 117}, {152, 195, 121}, {229, 192, 123},
      {97, 175, 239},  {198, 120, 221}, {86, 182, 194},  {200, 206, 216},
      {92, 99, 112},   {240, 128, 138}, {172, 214, 142}, {244, 211, 144},
      {122, 194, 250}, {214, 146, 236}, {112, 204, 216}, {245, 247, 250},
  };
  if (idx < 0) idx = 0;
  if (idx < 16) {
    return (std::uint32_t(kStd[idx][0]) << 16) | (std::uint32_t(kStd[idx][1]) << 8) | kStd[idx][2];
  }
  if (idx < 232) {
    const int k = idx - 16;
    const int r = (k / 36) % 6;
    const int g = (k / 6) % 6;
    const int b = k % 6;
    auto comp = [](int v) -> std::uint32_t { return v == 0 ? 0 : std::uint32_t(55 + v * 40); };
    return (comp(r) << 16) | (comp(g) << 8) | comp(b);
  }
  const std::uint32_t gray = std::uint32_t(8 + (idx - 232) * 10);
  return (gray << 16) | (gray << 8) | gray;
}

std::vector<int> parse_ints(const QByteArray& b, char sep = ';') {
  std::vector<int> out;
  if (b.isEmpty()) return out;
  int val = 0;
  bool has = false;
  for (unsigned char c : b) {
    if (c >= '0' && c <= '9') {
      val = val * 10 + (c - '0');
      has = true;
    } else if (c == static_cast<unsigned char>(sep)) {
      out.push_back(has ? val : 0);
      val = 0;
      has = false;
    }
  }
  out.push_back(has ? val : 0);
  return out;
}

}  // namespace

VtScreen::VtScreen(int rows, int cols, int max_scrollback)
    : rows_(std::max(2, rows)),
      cols_(std::max(10, cols)),
      max_scrollback_(std::max(100, max_scrollback)),
      scroll_bottom_(rows_ - 1) {
  grid_.assign(rows_, std::vector<VtCell>(cols_, VtCell{}));
}

void VtScreen::resize(int rows, int cols) {
  rows = std::max(2, rows);
  cols = std::max(10, cols);
  if (rows == rows_ && cols == cols_) return;
  std::vector<std::vector<VtCell>> next(rows, std::vector<VtCell>(cols, VtCell{}));
  const int copy_r = std::min(rows_, rows);
  const int copy_c = std::min(cols_, cols);
  const int r_off = std::max(0, rows_ - rows);
  for (int r = 0; r < copy_r; ++r) {
    for (int c = 0; c < copy_c; ++c) next[r][c] = grid_[r + r_off][c];
  }
  grid_ = std::move(next);
  rows_ = rows;
  cols_ = cols;
  scroll_top_ = 0;
  scroll_bottom_ = rows_ - 1;
  cur_r_ = std::clamp(cur_r_ - r_off, 0, rows_ - 1);
  cur_c_ = std::clamp(cur_c_, 0, cols_ - 1);
  wrap_pending_ = false;
}

void VtScreen::clear_all() {
  scrollback_.clear();
  for (auto& row : grid_) std::fill(row.begin(), row.end(), VtCell{});
  cur_r_ = 0;
  cur_c_ = 0;
  wrap_pending_ = false;
}

const std::vector<VtCell>& VtScreen::line_at_history(int hist_idx) const {
  return scrollback_[static_cast<std::size_t>(hist_idx)];
}

const std::vector<VtCell>& VtScreen::visible_row(int r) const {
  return grid_[static_cast<std::size_t>(r)];
}

QString VtScreen::plain_text() const {
  QStringList lines;
  if (!alt_active_) {
    for (const auto& row : scrollback_) {
      QString s;
      for (const VtCell& cell : row) s.append(cell.ch);
      while (s.endsWith(' ')) s.chop(1);
      lines.append(s);
    }
  }
  for (const auto& row : grid_) {
    QString s;
    for (const VtCell& cell : row) s.append(cell.ch);
    while (s.endsWith(' ')) s.chop(1);
    lines.append(s);
  }
  while (!lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
  return lines.join('\n');
}

void VtScreen::scroll_up(int top, int bottom, int n) {
  top = std::clamp(top, 0, rows_ - 1);
  bottom = std::clamp(bottom, top, rows_ - 1);
  n = std::clamp(n, 1, bottom - top + 1);
  if (!alt_active_ && top == 0) {
    for (int k = 0; k < n; ++k) {
      scrollback_.push_back(grid_[static_cast<std::size_t>(k)]);
      if (static_cast<int>(scrollback_.size()) > max_scrollback_) {
        scrollback_.erase(scrollback_.begin());
      }
    }
  }
  for (int r = top; r <= bottom - n; ++r) {
    grid_[static_cast<std::size_t>(r)] = std::move(grid_[static_cast<std::size_t>(r + n)]);
  }
  for (int r = bottom - n + 1; r <= bottom; ++r) {
    grid_[static_cast<std::size_t>(r)].assign(cols_, VtCell{});
  }
}

void VtScreen::scroll_down(int top, int bottom, int n) {
  top = std::clamp(top, 0, rows_ - 1);
  bottom = std::clamp(bottom, top, rows_ - 1);
  n = std::clamp(n, 1, bottom - top + 1);
  for (int r = bottom; r >= top + n; --r) {
    grid_[static_cast<std::size_t>(r)] = std::move(grid_[static_cast<std::size_t>(r - n)]);
  }
  for (int r = top; r < top + n; ++r) {
    grid_[static_cast<std::size_t>(r)].assign(cols_, VtCell{});
  }
}

void VtScreen::line_feed() {
  wrap_pending_ = false;
  if (cur_r_ == scroll_bottom_) scroll_up(scroll_top_, scroll_bottom_, 1);
  else if (cur_r_ + 1 < rows_) ++cur_r_;
}

void VtScreen::reverse_index() {
  wrap_pending_ = false;
  if (cur_r_ == scroll_top_) scroll_down(scroll_top_, scroll_bottom_, 1);
  else if (cur_r_ > 0) --cur_r_;
}

void VtScreen::put_codepoint(char32_t cp) {
  if (cp < 0x20 || cp == 0x7F) return;
  if (wrap_pending_) {
    cur_c_ = 0;
    line_feed();
  }
  VtCell cell = cur_attr_;
  cell.ch = (cp <= 0xFFFF) ? QChar(static_cast<ushort>(cp)) : QChar(0xFFFD);
  grid_[static_cast<std::size_t>(cur_r_)][static_cast<std::size_t>(cur_c_)] = cell;
  if (cur_c_ + 1 >= cols_) wrap_pending_ = true;
  else ++cur_c_;
}

void VtScreen::erase_in_line(int mode) {
  auto& row = grid_[static_cast<std::size_t>(cur_r_)];
  VtCell blank;
  blank.bg_idx = cur_attr_.bg_idx;
  blank.bg_true = cur_attr_.bg_true;
  blank.bg_rgb = cur_attr_.bg_rgb;
  if (mode == 0) std::fill(row.begin() + cur_c_, row.end(), blank);
  else if (mode == 1) std::fill(row.begin(), row.begin() + cur_c_ + 1, blank);
  else std::fill(row.begin(), row.end(), blank);
}

void VtScreen::erase_in_display(int mode) {
  VtCell blank;
  blank.bg_idx = cur_attr_.bg_idx;
  blank.bg_true = cur_attr_.bg_true;
  blank.bg_rgb = cur_attr_.bg_rgb;
  if (mode == 0) {
    erase_in_line(0);
    for (int r = cur_r_ + 1; r < rows_; ++r) {
      std::fill(grid_[static_cast<std::size_t>(r)].begin(),
                grid_[static_cast<std::size_t>(r)].end(), blank);
    }
  } else if (mode == 1) {
    erase_in_line(1);
    for (int r = 0; r < cur_r_; ++r) {
      std::fill(grid_[static_cast<std::size_t>(r)].begin(),
                grid_[static_cast<std::size_t>(r)].end(), blank);
    }
  } else {
    for (int r = 0; r < rows_; ++r) {
      std::fill(grid_[static_cast<std::size_t>(r)].begin(),
                grid_[static_cast<std::size_t>(r)].end(), blank);
    }
  }
}

void VtScreen::switch_alt_screen(bool enter) {
  if (enter == alt_active_) return;
  if (enter) {
    saved_grid_ = grid_;
    saved_r_ = cur_r_;
    saved_c_ = cur_c_;
    saved_attr_ = cur_attr_;
    alt_active_ = true;
    erase_in_display(2);
    cur_r_ = 0;
    cur_c_ = 0;
  } else {
    alt_active_ = false;
    if (static_cast<int>(saved_grid_.size()) == rows_ && !saved_grid_.empty() &&
        static_cast<int>(saved_grid_[0].size()) == cols_) {
      grid_ = std::move(saved_grid_);
    } else {
      erase_in_display(2);
    }
    cur_r_ = std::clamp(saved_r_, 0, rows_ - 1);
    cur_c_ = std::clamp(saved_c_, 0, cols_ - 1);
    cur_attr_ = saved_attr_;
  }
  wrap_pending_ = false;
}

void VtScreen::apply_sgr(const std::vector<int>& args) {
  if (args.empty()) {
    cur_attr_ = VtCell{};
    return;
  }
  for (std::size_t i = 0; i < args.size(); ++i) {
    const int p = args[i];
    if (p == 0) cur_attr_ = VtCell{};
    else if (p == 1) cur_attr_.bold = true;
    else if (p == 2) cur_attr_.dim = true;
    else if (p == 7) cur_attr_.inverse = true;
    else if (p == 22) { cur_attr_.bold = false; cur_attr_.dim = false; }
    else if (p == 27) cur_attr_.inverse = false;
    else if (p >= 30 && p <= 37) { cur_attr_.fg_idx = static_cast<std::int8_t>(p - 30); cur_attr_.fg_true = false; }
    else if (p == 39) { cur_attr_.fg_idx = -1; cur_attr_.fg_true = false; }
    else if (p >= 40 && p <= 47) { cur_attr_.bg_idx = static_cast<std::int8_t>(p - 40); cur_attr_.bg_true = false; }
    else if (p == 49) { cur_attr_.bg_idx = -1; cur_attr_.bg_true = false; }
    else if (p >= 90 && p <= 97) { cur_attr_.fg_idx = static_cast<std::int8_t>(p - 90 + 8); cur_attr_.fg_true = false; }
    else if (p >= 100 && p <= 107) { cur_attr_.bg_idx = static_cast<std::int8_t>(p - 100 + 8); cur_attr_.bg_true = false; }
    else if ((p == 38 || p == 48) && i + 1 < args.size()) {
      const bool is_fg = (p == 38);
      if (args[i + 1] == 5 && i + 2 < args.size()) {
        const std::uint32_t rgb = xterm_256_rgb(args[i + 2]);
        if (is_fg) { cur_attr_.fg_rgb = rgb; cur_attr_.fg_true = true; cur_attr_.fg_idx = -1; }
        else { cur_attr_.bg_rgb = rgb; cur_attr_.bg_true = true; cur_attr_.bg_idx = -1; }
        i += 2;
      } else if (args[i + 1] == 2 && i + 4 < args.size()) {
        const std::uint32_t rgb = (std::uint32_t(args[i + 2] & 0xFF) << 16) |
                                  (std::uint32_t(args[i + 3] & 0xFF) << 8) |
                                  std::uint32_t(args[i + 4] & 0xFF);
        if (is_fg) { cur_attr_.fg_rgb = rgb; cur_attr_.fg_true = true; cur_attr_.fg_idx = -1; }
        else { cur_attr_.bg_rgb = rgb; cur_attr_.bg_true = true; cur_attr_.bg_idx = -1; }
        i += 4;
      }
    }
  }
}

void VtScreen::dispatch_csi(const QByteArray& params, char fin,
                            const std::function<void(const QByteArray&)>& write_back) {
  const bool priv = !params.isEmpty() && (params[0] == '?' || params[0] == '>');
  const QByteArray clean = priv ? params.mid(1) : params;
  const std::vector<int> args = parse_ints(clean);
  auto arg0 = [&](int idx, int def) {
    return (idx < static_cast<int>(args.size()) && args[static_cast<std::size_t>(idx)] > 0)
               ? args[static_cast<std::size_t>(idx)]
               : def;
  };
  if (priv) {
    if (fin == 'h' || fin == 'l') {
      const bool on = (fin == 'h');
      for (int m : args) {
        if (m == 25) cursor_visible_ = on;
        else if (m == 1) app_cursor_keys_ = on;
        else if (m == 1000 || m == 1002 || m == 1003) mouse_tracking_ = on;
        else if (m == 1006) mouse_sgr_ = on;
        else if (m == 1007) alt_scroll_ = on;
        else if (m == 2004) bracketed_paste_ = on;
        else if (m == 1049 || m == 47 || m == 1047) switch_alt_screen(on);
      }
    }
    return;
  }
  wrap_pending_ = false;
  switch (fin) {
    case 'A': cur_r_ = std::max(scroll_top_, cur_r_ - arg0(0, 1)); break;
    case 'B': cur_r_ = std::min(scroll_bottom_, cur_r_ + arg0(0, 1)); break;
    case 'C': cur_c_ = std::min(cols_ - 1, cur_c_ + arg0(0, 1)); break;
    case 'D': cur_c_ = std::max(0, cur_c_ - arg0(0, 1)); break;
    case 'E': cur_r_ = std::min(rows_ - 1, cur_r_ + arg0(0, 1)); cur_c_ = 0; break;
    case 'F': cur_r_ = std::max(0, cur_r_ - arg0(0, 1)); cur_c_ = 0; break;
    case 'G': cur_c_ = std::clamp(arg0(0, 1) - 1, 0, cols_ - 1); break;
    case 'd': cur_r_ = std::clamp(arg0(0, 1) - 1, 0, rows_ - 1); break;
    case 'H': case 'f':
      cur_r_ = std::clamp(arg0(0, 1) - 1, 0, rows_ - 1);
      cur_c_ = std::clamp(arg0(1, 1) - 1, 0, cols_ - 1);
      break;
    case 'J': erase_in_display(args.empty() ? 0 : args[0]); break;
    case 'K': erase_in_line(args.empty() ? 0 : args[0]); break;
    case 'L': scroll_down(cur_r_, scroll_bottom_, arg0(0, 1)); break;
    case 'M': scroll_up(cur_r_, scroll_bottom_, arg0(0, 1)); break;
    case 'S': scroll_up(scroll_top_, scroll_bottom_, arg0(0, 1)); break;
    case 'T': scroll_down(scroll_top_, scroll_bottom_, arg0(0, 1)); break;
    case 'P': {
      const int n = std::clamp(arg0(0, 1), 1, cols_ - cur_c_);
      auto& row = grid_[static_cast<std::size_t>(cur_r_)];
      for (int c = cur_c_; c + n < cols_; ++c) row[c] = row[c + n];
      for (int c = cols_ - n; c < cols_; ++c) row[c] = VtCell{};
      break;
    }
    case '@': {
      const int n = std::clamp(arg0(0, 1), 1, cols_ - cur_c_);
      auto& row = grid_[static_cast<std::size_t>(cur_r_)];
      for (int c = cols_ - 1; c >= cur_c_ + n; --c) row[c] = row[c - n];
      for (int c = cur_c_; c < cur_c_ + n; ++c) row[c] = VtCell{};
      break;
    }
    case 'X': {
      const int n = std::clamp(arg0(0, 1), 1, cols_ - cur_c_);
      auto& row = grid_[static_cast<std::size_t>(cur_r_)];
      for (int c = cur_c_; c < cur_c_ + n; ++c) row[c] = VtCell{};
      break;
    }
    case 'r':
      scroll_top_ = std::clamp(arg0(0, 1) - 1, 0, rows_ - 2);
      scroll_bottom_ = std::clamp(arg0(1, rows_) - 1, scroll_top_ + 1, rows_ - 1);
      cur_r_ = 0; cur_c_ = 0;
      break;
    case 's': saved_r_ = cur_r_; saved_c_ = cur_c_; break;
    case 'u': cur_r_ = std::clamp(saved_r_, 0, rows_ - 1); cur_c_ = std::clamp(saved_c_, 0, cols_ - 1); break;
    case 'm': apply_sgr(args); break;
    case 'n':
      if (write_back && !args.empty() && args[0] == 6) {
        write_back(QByteArray("\x1b[") + QByteArray::number(cur_r_ + 1) + ';' +
                   QByteArray::number(cur_c_ + 1) + 'R');
      }
      break;
    default: break;
  }
}

void VtScreen::feed(const QByteArray& bytes, const std::function<void(const QByteArray&)>& write_back) {
  for (unsigned char b : bytes) {
    if (state_ == ParseState::Osc) {
      if (b == 0x07) {
        const int semi = esc_buf_.indexOf(';');
        if (semi > 0 && (esc_buf_.startsWith("0;") || esc_buf_.startsWith("2;"))) {
          title_ = QString::fromUtf8(esc_buf_.mid(semi + 1));
        }
        state_ = ParseState::Ground;
      } else if (b == 0x1B) {
        state_ = ParseState::OscEsc;
      } else if (esc_buf_.size() < 512) {
        esc_buf_.append(static_cast<char>(b));
      }
      continue;
    }
    if (state_ == ParseState::OscEsc) {
      if (b == '\\') state_ = ParseState::Ground;
      else state_ = ParseState::Osc;
      continue;
    }
    if (state_ == ParseState::Charset) {
      state_ = ParseState::Ground;
      continue;
    }
    if (state_ == ParseState::Esc) {
      if (b == '[') { esc_buf_.clear(); state_ = ParseState::Csi; }
      else if (b == ']') { esc_buf_.clear(); state_ = ParseState::Osc; }
      else if (b == '(' || b == ')' || b == '*' || b == '+') state_ = ParseState::Charset;
      else {
        if (b == '7') { saved_r_ = cur_r_; saved_c_ = cur_c_; saved_attr_ = cur_attr_; }
        else if (b == '8') { cur_r_ = std::clamp(saved_r_, 0, rows_ - 1); cur_c_ = std::clamp(saved_c_, 0, cols_ - 1); cur_attr_ = saved_attr_; }
        else if (b == 'M') reverse_index();
        state_ = ParseState::Ground;
      }
      continue;
    }
    if (state_ == ParseState::Csi) {
      if (b >= 0x40 && b <= 0x7E) {
        dispatch_csi(esc_buf_, static_cast<char>(b), write_back);
        state_ = ParseState::Ground;
      } else if (esc_buf_.size() < 128) {
        esc_buf_.append(static_cast<char>(b));
      } else {
        state_ = ParseState::Ground;
      }
      continue;
    }

    // Ground state: UTF-8 + control chars
    if (b == 0x1B) { utf8_buf_.clear(); state_ = ParseState::Esc; continue; }
    if (b == '\r') { cur_c_ = 0; wrap_pending_ = false; continue; }
    if (b == '\n' || b == '\v' || b == '\f') { line_feed(); continue; }
    if (b == '\b') { if (cur_c_ > 0) --cur_c_; wrap_pending_ = false; continue; }
    if (b == '\t') {
      const int next_tab = std::min(cols_ - 1, ((cur_c_ / 8) + 1) * 8);
      cur_c_ = next_tab;
      wrap_pending_ = false;
      continue;
    }
    if (b < 0x80) {
      utf8_buf_.clear();
      put_codepoint(b);
    } else {
      utf8_buf_.append(static_cast<char>(b));
      const QString dec = QString::fromUtf8(utf8_buf_);
      const bool incomplete = (utf8_buf_.size() < 4) &&
                              ((static_cast<unsigned char>(utf8_buf_[0]) >= 0xC2 && utf8_buf_.size() == 1) ||
                               (static_cast<unsigned char>(utf8_buf_[0]) >= 0xE0 && utf8_buf_.size() < 3) ||
                               (static_cast<unsigned char>(utf8_buf_[0]) >= 0xF0 && utf8_buf_.size() < 4));
      if (!incomplete || dec.isEmpty() || dec[0] != QChar(0xFFFD)) {
        for (uint cp : dec.toUcs4()) put_codepoint(cp);
        utf8_buf_.clear();
      }
    }
  }
}

}  // namespace meshx::gui
