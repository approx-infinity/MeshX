// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/theme.hpp"

#include <QApplication>
#include <QFile>
#include <QFont>
#include <QStyleFactory>

#include <algorithm>
#include <utility>
#include <vector>

static void ensure_gui_resources() {
  static bool initialized = false;
  if (!initialized) {
    Q_INIT_RESOURCE(gui);
    initialized = true;
  }
}

namespace meshx::gui {

QColor icon_color_for_theme(ThemeMode mode) {
  return QColor(tokens_for(mode).text_primary);
}

QPalette build_palette(ThemeMode mode) {
  const Tokens& t = tokens_for(mode);
  QPalette pal;
  pal.setColor(QPalette::Window, QColor(t.bg_base));
  pal.setColor(QPalette::WindowText, QColor(t.text_primary));
  pal.setColor(QPalette::Base, QColor(t.bg_surface));
  pal.setColor(QPalette::AlternateBase, QColor(t.alt_row));
  pal.setColor(QPalette::ToolTipBase, QColor(t.bg_elevated));
  pal.setColor(QPalette::ToolTipText, QColor(t.text_primary));
  pal.setColor(QPalette::Text, QColor(t.text_primary));
  pal.setColor(QPalette::Button, QColor(t.bg_elevated));
  pal.setColor(QPalette::ButtonText, QColor(t.text_primary));
  pal.setColor(QPalette::Highlight, QColor(t.accent_primary));
  pal.setColor(QPalette::HighlightedText, QColor(t.text_on_accent));
  pal.setColor(QPalette::Disabled, QPalette::Text, QColor(t.text_disabled));
  pal.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(t.text_disabled));
  return pal;
}

QString build_stylesheet(ThemeMode mode) {
  ensure_gui_resources();
  const Tokens& t = tokens_for(mode);
  QFile f(":/styles/app.qss");
  QString qss;
  if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
    qss = QString::fromUtf8(f.readAll());
  }
  const std::vector<std::pair<const char*, QString>> table = {
      {"@bg_base@", t.bg_base},
      {"@bg_menubar@", t.bg_menubar},
      {"@bg_surface@", t.bg_surface},
      {"@bg_elevated@", t.bg_elevated},
      {"@bg_hover@", t.bg_hover},
      {"@bg_pressed@", t.bg_pressed},
      {"@alt_row@", t.alt_row},
      {"@border_subtle@", t.border_subtle},
      {"@border_strong@", t.border_strong},
      {"@focus_ring@", t.focus_ring},
      {"@text_primary@", t.text_primary},
      {"@text_muted@", t.text_muted},
      {"@text_disabled@", t.text_disabled},
      {"@text_on_accent@", t.text_on_accent},
      {"@accent_primary@", t.accent_primary},
      {"@accent_hover@", t.accent_hover},
      {"@accent_subtle@", t.accent_subtle},
      {"@status_pass@", t.status_pass},
      {"@status_warn@", t.status_warn},
      {"@status_error@", t.status_error},
      {"@status_bc@", t.status_bc},
      {"@status_info@", t.status_info},
  };
  for (const auto& [k, v] : table) {
    qss.replace(QLatin1String(k), v);
  }
  const bool dark = (mode == ThemeMode::Dark);
  qss.replace(QLatin1String("@chevron_down_icon@"),
              dark ? QLatin1String(":/icons/chevron_down_dark.png")
                   : QLatin1String(":/icons/chevron_down_light.png"));
  qss.replace(QLatin1String("@menu_check_icon@"),
              dark ? QLatin1String(":/icons/check_accent_dark.png")
                   : QLatin1String(":/icons/check_accent_light.png"));
  qss.replace(QLatin1String("@menu_check_white_icon@"),
              QLatin1String(":/icons/check_white.png"));
  return qss;
}

void apply_application_theme(ThemeMode mode) {
  set_active_theme_mode(mode);
  static bool fusion_set = false;
  if (!fusion_set) {
    if (auto* st = QStyleFactory::create("Fusion")) {
      QApplication::setStyle(st);
    }
    QFont base_font = QApplication::font();
    const double pt = (base_font.pointSizeF() > 0.0) ? base_font.pointSizeF() : 10.0;
    base_font.setPointSizeF(std::max(7.5, std::min(8.0, pt - 2.0)));
    base_font.setWeight(QFont::Normal);
    QApplication::setFont(base_font);
    fusion_set = true;
  }
  qApp->setPalette(build_palette(mode));
  qApp->setStyleSheet(build_stylesheet(mode));
}

}  // namespace meshx::gui
