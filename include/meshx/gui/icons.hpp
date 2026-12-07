// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QColor>
#include <QIcon>

namespace meshx::gui {

// Complete Appendix A icon set (Sprint GUI-1.3).
enum class IconId {
  AppLogo,
  Import,
  Export,
  Open,
  Save,
  Recipe,
  Script,
  RunAll,
  Play,
  Heal,
  Imprint,
  Materials,
  Boundary,
  Graveyard,
  Facet,
  Verify,
  PickVolume,
  PickSurface,
  Measure,
  MouseCursor,
  PaintBrush,
  Lasso,
  ZoneBox,
  ShadedEdges,
  Shaded,
  Wireframe,
  XRay,
  VolumeEdges,
  ColorBy,
  FitView,
  ViewIso,
  ViewFront,
  ViewRight,
  ViewTop,
  Grid,
  Ortho,
  ClipPlane,
  EyeOn,
  EyeOff,
  ThemeToggle,
  Cancel,
  Trash,
  Undo,
  Redo,
  Eraser,
  FemBlocks,
  FemBC,
  FemMaterials,
  FemSideSets,
  FemNodeSets,
  FemSizing,
  FemSurface,
};

// Render and cache a crisp, HiDPI 24x24 vector icon in the requested stroke color.
QIcon make_icon(IconId id, const QColor& color, int size = 20);

}  // namespace meshx::gui
