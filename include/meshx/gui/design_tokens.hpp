// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QColor>
#include <QString>

#include <utility>
#include <vector>

#include "meshx/core/math.hpp"

namespace meshx::gui {

enum class ThemeMode {
  Light,
  Dark,
};

enum class ViewportBgPreset {
  Auto = 0,
  ClassicCad = 1,
  StudioLight = 2,
  PureWhite = 3,
  SteelSlate = 4,
  DeepOcean = 5,
  TwilightCobalt = 6,
  ObsidianDark = 7,
  CarbonBlack = 8,
  WarmSand = 9,
  Custom = 10,
};

struct ViewportBgPresetInfo {
  ViewportBgPreset preset;
  const char* id;
  const char* label;
  Rgb top;
  Rgb bottom;
};

// Single source of truth for all UI and 3D viewport colors (Sprint GUI-1).
// No hex color literals are permitted in src/gui/ outside design_tokens.cpp.
struct Tokens {
  QString bg_base;
  QString bg_menubar;
  QString bg_surface;
  QString bg_elevated;
  QString bg_hover;
  QString bg_pressed;
  QString alt_row;
  QString border_subtle;
  QString border_strong;
  QString focus_ring;

  QString text_primary;
  QString text_muted;
  QString text_disabled;
  QString text_on_accent;

  QString accent_primary;
  QString accent_hover;
  QString accent_subtle;

  QString status_pass;
  QString status_warn;
  QString status_error;
  QString status_bc;
  QString status_info;

  // Translucent overlay surfaces (QColor with alpha)
  QColor hud_bg;
  QColor hud_border;
  QColor overlay_card_bg;
  QColor overlay_pill_bg;
  QColor toast_bg;
  QColor toast_text;

  // Axis & 3D viewport tokens
  QColor axis_x;
  QColor axis_y;
  QColor axis_z;
  QColor cube_edge;
  Rgb viewport_bottom;
  Rgb viewport_top;
  Rgb grid_minor;
  Rgb grid_major;
  Rgb mesh_edge_overlay;
};

const Tokens& light_tokens();
const Tokens& dark_tokens();
const Tokens& tokens_for(ThemeMode mode);
const Tokens& active_tokens();
ThemeMode active_theme_mode();
void set_active_theme_mode(ThemeMode mode);

// Deterministic 10-color swatch palette for materials and volumes.
QColor material_swatch_color(std::size_t index);

// WCAG 2.1 contrast ratio between two hex/QColor values (1.0 .. 21.0).
double wcag_contrast_ratio(const QColor& a, const QColor& b);

const std::vector<ViewportBgPresetInfo>& viewport_bg_presets();
ViewportBgPreset viewport_bg_preset_from_id(const QString& id);
const char* viewport_bg_preset_id(ViewportBgPreset preset);
std::pair<Rgb, Rgb> resolve_viewport_bg(ViewportBgPreset preset,
                                        ThemeMode mode,
                                        Rgb custom = Rgb{0.20f, 0.25f, 0.35f});

}  // namespace meshx::gui
