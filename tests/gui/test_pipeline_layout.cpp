// SPDX-License-Identifier: BSD-3-Clause
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStatusBar>
#include <QToolBar>

#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>

#include "meshx/gui/collapsible_card.hpp"
#include "meshx/gui/fem_pipeline_panel.hpp"
#include "meshx/gui/main_window.hpp"

#define PIPE_REQUIRE(cond)                                                     \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": " #cond "\n"; \
      std::exit(1);                                                            \
    }                                                                          \
  } while (0)

using namespace meshx::gui;

namespace {

void check_card_fits_viewport(CollapsibleCard* card, QScrollArea* scroll,
                              const char* wb, int step_idx) {
  const int vp_w = scroll->viewport()->width();
  const int panel_w = scroll->widget()->width();
  if (panel_w > vp_w || card->x() + card->width() > vp_w ||
      card->minimumSizeHint().width() > vp_w) {
    std::cerr << wb << " step " << (step_idx + 1) << " overflow: vp_w=" << vp_w
              << " panel_w=" << panel_w << " card_w=" << card->width()
              << " card_min_w=" << card->minimumSizeHint().width() << "\n";
    PIPE_REQUIRE(false);
  }

  for (QWidget* w : card->findChildren<QWidget*>()) {
    if (!w->isVisible()) continue;
    const int right_x = w->mapTo(card, QPoint(w->width(), 0)).x();
    if (right_x > card->width() + 1) {
      std::cerr << wb << " step " << (step_idx + 1) << " child clipped: class="
                << w->metaObject()->className() << " right_x=" << right_x
                << " card_w=" << card->width() << "\n";
      PIPE_REQUIRE(false);
    }
    if (auto* btn = qobject_cast<QPushButton*>(w)) {
      if (btn->objectName() != "StepCardToggle" && btn->width() + 2 < btn->sizeHint().width()) {
        std::cerr << wb << " step " << (step_idx + 1) << " button squished: text="
                  << btn->text().toStdString() << " w=" << btn->width()
                  << " hint=" << btn->sizeHint().width() << "\n";
        PIPE_REQUIRE(false);
      }
    }
  }
}

void verify_workbench_pipeline(MainWindow& win,
                               int default_dock_w,
                               const std::array<CollapsibleCard*, 7>& cards,
                               QScrollArea* scroll,
                               const char* wb,
                               const std::function<void(int)>& on_step) {
  for (int i = 0; i < 7; ++i) {
    for (int j = 0; j < 7; ++j) cards[j]->set_expanded(j == i);
    if (on_step) on_step(i);
    QApplication::processEvents();
    if (win.pipeline_dock()->width() != default_dock_w) {
      std::cerr << wb << " step " << (i + 1) << " changed dock width from "
                << default_dock_w << " to " << win.pipeline_dock()->width() << "\n";
      PIPE_REQUIRE(false);
    }
    check_card_fits_viewport(cards[i], scroll, wb, i);
  }

  // Expand all steps simultaneously (forces vertical scrollbar) and verify default width holds.
  for (int j = 0; j < 7; ++j) cards[j]->set_expanded(true);
  QApplication::processEvents();
  PIPE_REQUIRE(win.pipeline_dock()->width() == default_dock_w);
  for (int j = 0; j < 7; ++j) check_card_fits_viewport(cards[j], scroll, wb, j);
}

void test_dagmc_and_fem_pipeline_default_width() {
  namespace fs = std::filesystem;
  const fs::path cfg = fs::temp_directory_path() / "meshx_pipe_layout_cfg";
  fs::remove_all(cfg);
  fs::create_directories(cfg);
  qputenv("XDG_CONFIG_HOME", cfg.string().c_str());

  MainWindow win;
  (void)win.grab();
  QApplication::processEvents();

  const int default_dock_w = win.pipeline_dock()->width();
  PIPE_REQUIRE(default_dock_w >= 285 && default_dock_w <= 300);

  // 1. DAGMC pipeline steps
  win.set_workbench(WorkbenchMode::Dagmc);
  QApplication::processEvents();
  auto* dagmc_scroll = qobject_cast<QScrollArea*>(win.pipeline_stack()->widget(0));
  PIPE_REQUIRE(dagmc_scroll != nullptr);
  verify_workbench_pipeline(
      win, default_dock_w, win.dagmc_step_cards(), dagmc_scroll, "DAGMC",
      [&](int step) {
        if (step == 4) {
          for (auto* cb : win.dagmc_step_cards()[4]->findChildren<QComboBox*>()) {
            if (const int idx = cb->findData("gmsh"); idx >= 0) cb->setCurrentIndex(idx);
          }
        }
      });

  // 2. FEM pipeline steps
  win.set_workbench(WorkbenchMode::Fem);
  (void)win.grab();
  QApplication::processEvents();
  auto* fem_scroll = win.fem_pipeline()->findChild<QScrollArea*>();
  PIPE_REQUIRE(fem_scroll != nullptr);
  verify_workbench_pipeline(
      win, default_dock_w, win.fem_pipeline()->step_cards(), fem_scroll, "FEM",
      [&](int step) {
        if (step == 5) {
          win.fem_pipeline()->local_target_mode_combo()->setCurrentIndex(1);
          QApplication::processEvents();
          PIPE_REQUIRE(win.pipeline_dock()->width() == default_dock_w);
          check_card_fits_viewport(win.fem_pipeline()->step_cards()[5], fem_scroll, "FEM-Region", 5);
          win.fem_pipeline()->local_target_mode_combo()->setCurrentIndex(0);
        }
      });

  // 3. Split / half-screen tiled window layout (e.g. 920x860 and 800x640)
  for (const QSize sz : {QSize(920, 860), QSize(800, 640)}) {
    win.set_workbench(WorkbenchMode::Dagmc);
    for (int j = 0; j < 7; ++j) win.dagmc_step_cards()[j]->set_expanded(j == 0);
    win.resize(sz);
    (void)win.grab();
    QApplication::processEvents();
    (void)win.grab();
    QApplication::processEvents();
    if (win.width() > sz.width() || win.height() > sz.height()) {
      std::cerr << "Split window refused size " << sz.width() << "x" << sz.height()
                << ": got " << win.width() << "x" << win.height()
                << " min=" << win.minimumSize().width() << "x" << win.minimumSize().height()
                << " hint=" << win.minimumSizeHint().width() << "x" << win.minimumSizeHint().height()
                << "\n";
      PIPE_REQUIRE(false);
    }
    PIPE_REQUIRE(win.explorer_dock()->x() >= 0);
    PIPE_REQUIRE(win.pipeline_dock()->x() + win.pipeline_dock()->width() <= win.width());
    PIPE_REQUIRE(win.viewport()->width() >= 200);
    PIPE_REQUIRE(win.main_toolbar()->width() <= win.width());
    PIPE_REQUIRE(win.statusBar()->width() <= win.width());
    check_card_fits_viewport(win.dagmc_step_cards()[0], dagmc_scroll, "Split-DAGMC", 0);
  }

  fs::remove_all(cfg);
}

}  // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  test_dagmc_and_fem_pipeline_default_width();
  std::cout << "test_pipeline_layout: all checks passed\n";
  return 0;
}
