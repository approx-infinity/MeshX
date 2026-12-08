// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/design_tokens.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace meshx::gui {
namespace {

ThemeMode g_active_mode = ThemeMode::Light;

double srgb_channel_lum(double c) {
  return (c <= 0.03928) ? (c / 12.92) : std::pow((c + 0.055) / 1.055, 2.4);
}

double relative_luminance(const QColor& col) {
  const double r = srgb_channel_lum(col.redF());
  const double g = srgb_channel_lum(col.greenF());
  const double b = srgb_channel_lum(col.blueF());
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

}  // namespace

const Tokens& light_tokens() {
  static const Tokens kLight = {
      "#EFEFEF",  // bg_base (Cubit-style clean neutral light window grey)
      "#E2E4E8",  // bg_menubar (slightly darker neutral strip than toolbar)
      "#FFFFFF",  // bg_surface
      "#F5F6F8",  // bg_elevated
      "#E5EBF3",  // bg_hover
      "#D8E1EE",  // bg_pressed
      "#F9FAFB",  // alt_row
      "#C8CDD6",  // border_subtle (crisp thin Cubit hairline border)
      "#AEB5C0",  // border_strong (clean medium-silver structural line)
      "#2563EB",  // focus_ring
      "#0F172A",  // text_primary   (17.9:1 on bg_surface)
      "#475569",  // text_muted     (7.5:1 on bg_surface, 6.4:1 on bg_base)
      "#94A3B8",  // text_disabled
      "#FFFFFF",  // text_on_accent
      "#1D4ED8",  // accent_primary (6.7:1 on bg_surface)
      "#1E40AF",  // accent_hover
      "#DBEAFE",  // accent_subtle
      "#047857",  // status_pass    (5.5:1 on bg_surface)
      "#B45309",  // status_warn    (5.0:1 on bg_surface)
      "#B91C1C",  // status_error   (6.5:1 on bg_surface)
      "#0E7490",  // status_bc      (5.4:1 on bg_surface)
      "#1D4ED8",  // status_info
      QColor(255, 255, 255, 238),
      QColor(148, 163, 184, 220),
      QColor(255, 255, 255, 232),
      QColor(255, 255, 255, 222),
      QColor(15, 23, 42, 235),
      QColor(248, 250, 252),
      QColor(220, 38, 38),
      QColor(22, 163, 74),
      QColor(37, 99, 235),
      QColor(100, 116, 139),
      Rgb{0.710f, 0.710f, 0.784f},  // viewport_bottom (#b5b5c8 soft light cool horizon)
      Rgb{0.2039f, 0.2039f, 0.4000f},  // viewport_top (#343466 classic CAD top)
      Rgb{0.48f, 0.50f, 0.60f},
      Rgb{0.34f, 0.36f, 0.48f},
      Rgb{0.18f, 0.22f, 0.28f},
  };
  return kLight;
}

const Tokens& dark_tokens() {
  static const Tokens kDark = {
      "#151821",  // bg_base
      "#0F1219",  // bg_menubar (slightly darker than toolbar)
      "#1C202B",  // bg_surface
      "#242937",  // bg_elevated
      "#2E3546",  // bg_hover
      "#384056",  // bg_pressed
      "#202532",  // alt_row
      "#2E3544",  // border_subtle (clean subtle hairline in dark mode)
      "#475266",  // border_strong (clean medium hairline)
      "#60A5FA",  // focus_ring
      "#F1F5F9",  // text_primary   (14.5:1 on bg_surface)
      "#94A3B8",  // text_muted     (5.9:1 on bg_surface, 6.7:1 on bg_base)
      "#64748B",  // text_disabled
      "#FFFFFF",  // text_on_accent
      "#2563EB",  // accent_primary (button fill with white text = 5.2:1)
      "#3B82F6",  // accent_hover
      "#1E3A8A",  // accent_subtle
      "#34D399",  // status_pass    (8.6:1 on bg_surface)
      "#FBBF24",  // status_warn    (9.8:1 on bg_surface)
      "#F87171",  // status_error   (5.9:1 on bg_surface)
      "#38BDF8",  // status_bc      (7.8:1 on bg_surface)
      "#60A5FA",  // status_info    (6.3:1 on bg_surface)
      QColor(24, 28, 36, 228),
      QColor(54, 62, 78, 230),
      QColor(24, 28, 36, 218),
      QColor(30, 35, 45, 220),
      QColor(30, 41, 59, 240),
      QColor(248, 250, 252),
      QColor(248, 113, 113),
      QColor(74, 222, 128),
      QColor(96, 165, 250),
      QColor(148, 163, 184),
      Rgb{0.141f, 0.220f, 0.361f},  // viewport_bottom (colorful twilight slate-indigo)
      Rgb{0.047f, 0.090f, 0.220f},  // viewport_top (deep cobalt night sky)
      Rgb{0.23f, 0.30f, 0.42f},
      Rgb{0.36f, 0.46f, 0.60f},
      Rgb{0.10f, 0.12f, 0.16f},
  };
  return kDark;
}

const Tokens& tokens_for(ThemeMode mode) {
  return (mode == ThemeMode::Dark) ? dark_tokens() : light_tokens();
}

const Tokens& active_tokens() {
  return tokens_for(g_active_mode);
}

ThemeMode active_theme_mode() {
  return g_active_mode;
}

void set_active_theme_mode(ThemeMode mode) {
  g_active_mode = mode;
}

QColor material_swatch_color(std::size_t index) {
  static const std::array<QColor, 10> kSwatches = {{
      QColor(87, 166, 240),
      QColor(242, 153, 71),
      QColor(92, 204, 140),
      QColor(232, 110, 125),
      QColor(173, 138, 235),
      QColor(237, 204, 87),
      QColor(71, 209, 214),
      QColor(219, 140, 199),
      QColor(143, 199, 97),
      QColor(122, 158, 230),
  }};
  return kSwatches[index % kSwatches.size()];
}

double wcag_contrast_ratio(const QColor& a, const QColor& b) {
  const double la = relative_luminance(a);
  const double lb = relative_luminance(b);
  const double hi = std::max(la, lb);
  const double lo = std::min(la, lb);
  return (hi + 0.05) / (lo + 0.05);
}

const std::vector<ViewportBgPresetInfo>& viewport_bg_presets() {
  static const std::vector<ViewportBgPresetInfo> kPresets = {
      {ViewportBgPreset::ClassicCad, "cad", "Classic CAD Blue",
       Rgb{0.2039f, 0.2039f, 0.4000f}, Rgb{0.710f, 0.710f, 0.784f}},
      {ViewportBgPreset::StudioLight, "studio", "Studio Light",
       Rgb{0.820f, 0.855f, 0.902f}, Rgb{0.973f, 0.980f, 0.988f}},
      {ViewportBgPreset::PureWhite, "white", "Pure White",
       Rgb{1.000f, 1.000f, 1.000f}, Rgb{1.000f, 1.000f, 1.000f}},
      {ViewportBgPreset::SteelSlate, "slate", "Steel Slate",
       Rgb{0.200f, 0.255f, 0.333f}, Rgb{0.392f, 0.455f, 0.545f}},
      {ViewportBgPreset::DeepOcean, "ocean", "Deep Ocean",
       Rgb{0.059f, 0.161f, 0.259f}, Rgb{0.169f, 0.357f, 0.518f}},
      {ViewportBgPreset::TwilightCobalt, "twilight", "Twilight Cobalt",
       Rgb{0.047f, 0.090f, 0.220f}, Rgb{0.141f, 0.220f, 0.361f}},
      {ViewportBgPreset::ObsidianDark, "obsidian", "Obsidian Dark",
       Rgb{0.067f, 0.094f, 0.153f}, Rgb{0.122f, 0.161f, 0.216f}},
      {ViewportBgPreset::CarbonBlack, "carbon", "Carbon Black",
       Rgb{0.035f, 0.035f, 0.043f}, Rgb{0.094f, 0.094f, 0.106f}},
      {ViewportBgPreset::WarmSand, "sand", "Warm Sand",
       Rgb{0.471f, 0.443f, 0.424f}, Rgb{0.906f, 0.898f, 0.894f}},
  };
  return kPresets;
}

ViewportBgPreset viewport_bg_preset_from_id(const QString& id) {
  const QString k = id.trimmed().toLower();
  if (k == "auto" || k.isEmpty()) return ViewportBgPreset::Auto;
  if (k == "custom") return ViewportBgPreset::Custom;
  for (const auto& p : viewport_bg_presets()) {
    if (k == QLatin1String(p.id)) return p.preset;
  }
  return ViewportBgPreset::Auto;
}

const char* viewport_bg_preset_id(ViewportBgPreset preset) {
  if (preset == ViewportBgPreset::Auto) return "auto";
  if (preset == ViewportBgPreset::Custom) return "custom";
  for (const auto& p : viewport_bg_presets()) {
    if (p.preset == preset) return p.id;
  }
  return "auto";
}

std::pair<Rgb, Rgb> resolve_viewport_bg(ViewportBgPreset preset,
                                        ThemeMode mode,
                                        Rgb custom) {
  if (preset == ViewportBgPreset::Auto) {
    const Tokens& t = tokens_for(mode);
    return {t.viewport_top, t.viewport_bottom};
  }
  if (preset == ViewportBgPreset::Custom) {
    auto clamp01 = [](float v) { return std::clamp(v, 0.0f, 1.0f); };
    const Rgb top{clamp01(custom.r * 0.82f), clamp01(custom.g * 0.82f), clamp01(custom.b * 0.82f)};
    const Rgb bot{clamp01(custom.r * 1.10f), clamp01(custom.g * 1.10f), clamp01(custom.b * 1.10f)};
    return {top, bot};
  }
  for (const auto& p : viewport_bg_presets()) {
    if (p.preset == preset) return {p.top, p.bottom};
  }
  const Tokens& t = tokens_for(mode);
  return {t.viewport_top, t.viewport_bottom};
}

}  // namespace meshx::gui
