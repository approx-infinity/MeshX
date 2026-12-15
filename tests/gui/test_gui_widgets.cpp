// SPDX-License-Identifier: BSD-3-Clause
#include <QAbstractButton>
#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QTimer>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>

#include "meshx/api/project.hpp"
#include "meshx/gui/app_state.hpp"
#include "meshx/gui/command_dock.hpp"
#include "meshx/gui/command_exec.hpp"
#include "meshx/gui/design_tokens.hpp"
#include "meshx/gui/diagnostics_panel.hpp"
#include "meshx/gui/icons.hpp"
#include "meshx/gui/main_window.hpp"
#include "meshx/gui/materials_panel.hpp"
#include "meshx/gui/pipeline_state.hpp"
#include "meshx/gui/project_tree_model.hpp"
#include "meshx/gui/properties_panel.hpp"
#include "meshx/gui/theme.hpp"
#include "meshx/gui/ui_components.hpp"
#include "meshx/gui/viewport_hud.hpp"
#include "meshx/gui/viewport_scene.hpp"
#include "meshx/render/camera.hpp"

namespace {

// Non-strippable check macro (never compiles out under -DNDEBUG / Release — GUI-0.2).
#define GUI_REQUIRE(cond)                                                  \
  do {                                                                     \
    if (!(cond)) {                                                         \
      std::cerr << "GUI_REQUIRE FAILED at " << __FILE__ << ":" << __LINE__ \
                << ": " << #cond << "\n";                                  \
      std::exit(1);                                                        \
    }                                                                      \
  } while (0)

using namespace meshx;
using namespace meshx::gui;

void test_theme_and_icons() {
  const QString light = build_stylesheet(ThemeMode::Light);
  const QString dark = build_stylesheet(ThemeMode::Dark);
  GUI_REQUIRE(!light.isEmpty());
  GUI_REQUIRE(!dark.isEmpty());
  GUI_REQUIRE(light != dark);
  GUI_REQUIRE(!light.contains('@') && !dark.contains('@'));
  GUI_REQUIRE(!QString(backdrop_vertex_shader()).contains("clamp("));

  // GUI-1.7: WCAG AA contrast check (>= 4.5:1) for all text/surface token pairs
  for (ThemeMode m : {ThemeMode::Light, ThemeMode::Dark}) {
    const Tokens& t = tokens_for(m);
    const QColor surf(t.bg_surface);
    const QColor base(t.bg_base);
    GUI_REQUIRE(wcag_contrast_ratio(QColor(t.text_primary), surf) >= 4.5);
    GUI_REQUIRE(wcag_contrast_ratio(QColor(t.text_primary), base) >= 4.5);
    GUI_REQUIRE(wcag_contrast_ratio(QColor(t.text_muted), surf) >= 4.5);
    GUI_REQUIRE(wcag_contrast_ratio(QColor(t.text_muted), base) >= 4.5);
    GUI_REQUIRE(wcag_contrast_ratio(QColor(t.status_pass), surf) >= 4.5);
    GUI_REQUIRE(wcag_contrast_ratio(QColor(t.status_warn), surf) >= 4.5);
    GUI_REQUIRE(wcag_contrast_ratio(QColor(t.status_error), surf) >= 4.5);
    GUI_REQUIRE(wcag_contrast_ratio(QColor(t.status_bc), surf) >= 4.5);
    GUI_REQUIRE(wcag_contrast_ratio(QColor(t.status_info), surf) >= 4.5);
    GUI_REQUIRE(wcag_contrast_ratio(QColor(t.text_on_accent), QColor(t.accent_primary)) >= 4.5);
  }

  const QColor lc = icon_color_for_theme(ThemeMode::Light);
  const QColor dc = icon_color_for_theme(ThemeMode::Dark);
  GUI_REQUIRE(lc != dc);

  for (IconId id : {IconId::AppLogo, IconId::Import, IconId::Export, IconId::Recipe, IconId::Script,
                    IconId::RunAll, IconId::Heal, IconId::Imprint, IconId::Materials, IconId::Boundary,
                    IconId::Graveyard, IconId::Facet, IconId::Verify, IconId::PickVolume, IconId::PickSurface,
                    IconId::PickEdge, IconId::Measure, IconId::Shaded, IconId::Wireframe, IconId::XRay,
                    IconId::FitView, IconId::ViewIso, IconId::ViewFront, IconId::ViewRight, IconId::ViewTop,
                    IconId::Grid, IconId::Ortho, IconId::ClipPlane, IconId::EyeOn, IconId::EyeOff,
                    IconId::PaintBrush, IconId::Lasso, IconId::ZoneBox, IconId::ThemeToggle, IconId::Cancel,
                    IconId::Trash, IconId::Eraser, IconId::FemMesh, IconId::FemRefine, IconId::PoorMarkers, IconId::ColorBy}) {
    const QIcon icon = make_icon(id, lc, 24);
    GUI_REQUIRE(!icon.isNull());
  }

  Badge badge("Watertight", "pass");
  GUI_REQUIRE(badge.text().contains("Watertight"));
  SegmentedControl seg({"A", "B", "C"});
  seg.set_current_index(2);
  GUI_REQUIRE(seg.current_index() == 2);
}

void test_command_parser() {
  const QStringList toks = split_command_tokens("import \"my model/fuel pin.step\"");
  GUI_REQUIRE(toks.size() == 2);
  GUI_REQUIRE(toks[0] == "import");
  GUI_REQUIRE(toks[1] == "my model/fuel pin.step");
  GUI_REQUIRE(quote_command_arg("a b.step") == "\"a b.step\"");
  GUI_REQUIRE(quote_command_arg("box.step") == "box.step");
  GUI_REQUIRE(command_help_text().contains("meshx>"));
  GUI_REQUIRE(known_command_names().contains("meshsize"));
  GUI_REQUIRE(known_command_names().contains("colorby"));
  GUI_REQUIRE(is_mutating_command("facet"));
  GUI_REQUIRE(!is_mutating_command("fit"));
}

void test_viewport_scene_and_picking() {
  api::MeshBuffer mesh;
  mesh.nodes = {{0, 0, 0}, {10, 0, 0}, {0, 10, 0}};
  mesh.triangles = {{0, 1, 2}};
  mesh.tri_volume_ids = {7};
  mesh.tri_surface_ids = {11};

  const std::map<std::uint32_t, std::string> mats = {{7, "steel"}};
  const std::map<std::uint32_t, std::string> bcs = {{11, "reflecting"}};

  for (ColorByMode mode : {ColorByMode::Volume, ColorByMode::Material,
                           ColorByMode::Status, ColorByMode::BoundaryCondition,
                           ColorByMode::QualityHeatmap}) {
    auto bufs = build_scene_buffers(mesh, mode, mats, bcs);
    GUI_REQUIRE(bufs.triangles.size() == 27);
    GUI_REQUIRE(bufs.tri_quality.size() == 1);
  }
  mesh.open_edges = {{{0, 0, 0}, {10, 0, 0}}};
  mesh.issue_volume_ids = {7};
  mesh.overlap_volume_ids = {7};
  mesh.issue_markers = {{{2, 2, 0}, 2, 7}, {{1, 1, 0}, 1, 7}, {{0, 0, 1}, 3, 7}};
  auto diag_bufs = build_scene_buffers(mesh, ColorByMode::Status, mats, bcs);
  GUI_REQUIRE(diag_bufs.open_edges.size() == (2 + 18) * 9 && diag_bufs.poor_tet_marker_verts == 6);
  GUI_REQUIRE(diag_bufs.triangles[6] > 0.8f);  // Error/issue volume turns red in Status mode
  mesh.open_edges.clear();
  mesh.issue_volume_ids.clear();
  mesh.overlap_volume_ids.clear();
  mesh.issue_markers.clear();
  auto hidden = build_scene_buffers(mesh, ColorByMode::Volume, mats, bcs, {}, {7}, 0);
  GUI_REQUIRE(hidden.triangles.empty());

  auto grid = build_ground_grid(BBox{{0, 0, 0}, {10, 10, 10}}, false);
  GUI_REQUIRE(grid.size() == 102 * 2 * 9);
  auto gy = build_graveyard_wireframe(BBox{{0, 0, 0}, {10, 10, 10}}, 0.2, 5.0);
  GUI_REQUIRE(gy.size() == 24 * 2 * 9);

  // GUI-4.1 / GUI-4.2 / GUI-4.3: feature edges, BVH ray picking, and in-place zero-rebuild recoloring
  auto bufs_edges = build_scene_buffers(mesh, ColorByMode::Volume, mats, bcs);
  GUI_REQUIRE(!bufs_edges.feature_edges.empty());
  GUI_REQUIRE(bufs_edges.tri_ids.size() == 6);
  update_scene_colors_in_place(bufs_edges.triangles, bufs_edges.tri_ids, bufs_edges.tri_quality,
                               {}, {}, ColorByMode::Material, mats, bcs, {7}, {}, 0, 0);
  GUI_REQUIRE(bufs_edges.triangles[6] > 0.0f);
  update_scene_colors_in_place(bufs_edges.triangles, bufs_edges.tri_ids, bufs_edges.tri_quality,
                               {}, {}, ColorByMode::Material, mats, bcs, {}, {7}, 0, 0);
  GUI_REQUIRE(bufs_edges.triangles[6] < -0.5f);  // Hidden volume marker

  const Bvh bvh = build_mesh_bvh(mesh);
  GUI_REQUIRE(!bvh.empty());
  const PickResult hit = pick_mesh_ray(mesh, {2, 2, 5}, {0, 0, -1}, {}, false, {0, 0, 0, 0}, &bvh);
  GUI_REQUIRE(hit.hit);
  GUI_REQUIRE(hit.volume_id == 7);
  GUI_REQUIRE(hit.surface_id == 11);

  const PickResult clipped =
      pick_mesh_ray(mesh, {2, 2, 5}, {0, 0, -1}, {}, true, {-1, 0, 0, 1.0});
  GUI_REQUIRE(!clipped.hit);

  render::OrbitCamera cam;
  cam.fit_bbox(BBox{{0, 0, 0}, {10, 10, 10}});
  const Vec3 before = cam.target();
  const Vec3 anchor{9.0, 8.0, 7.0};
  cam.zoom_towards(2.0f, anchor);
  GUI_REQUIRE(length(cam.target() - anchor) < length(before - anchor));
}

void test_pipeline_state_and_500_vol_tree() {
  // GUI-3.1: headless PipelineState state machine & preview-vs-final facet tests
  PipelineState ps;
  GUI_REQUIRE(can_run(ps, StepId::Import));
  GUI_REQUIRE(!can_run(ps, StepId::Heal));
  GUI_REQUIRE(!can_run(ps, StepId::Verify));

  on_step_started(ps, StepId::Import);
  GUI_REQUIRE(ps[StepId::Import].status == StepStatus::Running);
  on_step_finished(ps, StepId::Import, true, 0.12, "500 volumes");
  GUI_REQUIRE(ps[StepId::Import].status == StepStatus::Done);
  GUI_REQUIRE(can_run(ps, StepId::Heal));
  GUI_REQUIRE(can_run(ps, StepId::Facet));
  GUI_REQUIRE(!can_run(ps, StepId::Verify));

  // Auto-preview facet keeps Facet Ready (labelled "Preview") while unblocking Verify
  on_step_finished(ps, StepId::Facet, true, 0.05, "2000 tris (preview)", false, /*is_preview=*/true);
  GUI_REQUIRE(ps[StepId::Facet].status == StepStatus::Ready);
  GUI_REQUIRE(ps[StepId::Facet].is_preview);
  GUI_REQUIRE(std::string(step_status_label(ps[StepId::Facet].status, true)) == "Preview");
  GUI_REQUIRE(can_run(ps, StepId::Verify));

  // Final facet marks Facet Done; downstream Verify becomes Stale when Facet settings change
  on_step_finished(ps, StepId::Facet, true, 0.25, "8000 triangles", false, /*is_preview=*/false);
  GUI_REQUIRE(ps[StepId::Facet].status == StepStatus::Done);
  on_step_finished(ps, StepId::Verify, true, 0.08, "Watertight: YES");
  GUI_REQUIRE(ps[StepId::Verify].status == StepStatus::Done);
  on_settings_changed(ps, StepId::Facet);
  GUI_REQUIRE(ps[StepId::Facet].status == StepStatus::Stale);
  GUI_REQUIRE(ps[StepId::Verify].status == StepStatus::Stale);

  // GUI-3.3 / Done when: 500-volume synthetic model refresh < 100 ms, selection sync < 16 ms
  ProjectSnapshot snap;
  snap.volumes.reserve(500);
  snap.surfaces.reserve(1000);
  for (std::uint32_t i = 1; i <= 500; ++i) {
    api::VolumeSummary v;
    v.id = i;
    v.name = (i % 2 == 0) ? ("mat:steel_part_" + std::to_string(i))
                          : ("fuel_pin_" + std::to_string(i));
    v.material = (i % 3 == 0) ? "" : "steel";
    v.volume = 12.5 * i;
    snap.volumes.push_back(v);
    snap.surfaces.push_back(api::SurfaceSummary{i * 2 - 1, i, 0, 4.0, ""});
    snap.surfaces.push_back(api::SurfaceSummary{i * 2, i, (i < 500 ? i + 1 : 0), 4.0, "reflecting"});
  }

  ProjectTreeModel model;
  ProjectTreeFilterProxy proxy;
  proxy.setSourceModel(&model);

  QElapsedTimer timer;
  timer.start();
  model.set_snapshot(snap, {2, 4});
  const qint64 refresh_ms = timer.elapsed();
  GUI_REQUIRE(refresh_ms < 100);
  GUI_REQUIRE(model.rowCount() == 500 && proxy.rowCount() == 500);
  GUI_REQUIRE(model.index(0, 0, model.index(0, 0)).data().toString() == "Surface_1" &&
              model.index(1, 0, model.index(0, 0)).data().toString() == "Surface_2 (shared)");

  // Filter pill 1 = Unassigned (every 3rd volume has empty material -> 166 volumes)
  proxy.set_pill_mode(1);
  GUI_REQUIRE(proxy.rowCount() == 166);
  // Filter pill 3 = Hidden ({2, 4} -> 2 volumes)
  proxy.set_pill_mode(3);
  GUI_REQUIRE(proxy.rowCount() == 2);
  proxy.set_pill_mode(0);

  // GUI-3.7: AutoAssignRulesDialog preview & conflict check on 500 volumes
  AutoAssignRulesDialog rules_dlg(snap.volumes);
  GUI_REQUIRE(rules_dlg.proposed_assignments().size() == 500);
}

void test_main_window_smoke() {
  const auto tmp_dir = std::filesystem::temp_directory_path() / "meshx_gui_smoke";
  std::filesystem::create_directories(tmp_dir);
  const auto stl_path = tmp_dir / "tet.stl";
  const auto h5m_path = tmp_dir / "tet.h5m";
  const auto vtk_path = tmp_dir / "tet.vtk";

  {
    FILE* f = std::fopen(stl_path.string().c_str(), "w");
    GUI_REQUIRE(f != nullptr);
    std::fputs("solid tet\nfacet normal 0 0 -1\n outer loop\n  vertex 0 0 0\n  vertex 0 1 0\n  vertex 1 0 0\n endloop\nendfacet\n"
               "facet normal 0 -1 0\n outer loop\n  vertex 0 0 0\n  vertex 1 0 0\n  vertex 0 0 1\n endloop\nendfacet\n"
               "facet normal -1 0 0\n outer loop\n  vertex 0 0 0\n  vertex 0 0 1\n  vertex 0 1 0\n endloop\nendfacet\n"
               "facet normal 1 1 1\n outer loop\n  vertex 1 0 0\n  vertex 0 1 0\n  vertex 0 0 1\n endloop\nendfacet\nendsolid tet\n", f);
    std::fclose(f);
  }

  auto wait_idle = [](MainWindow& win) {
    QElapsedTimer t; t.start();
    while (win.is_busy() && t.elapsed() < 10000) QCoreApplication::processEvents();
    GUI_REQUIRE(!win.is_busy());
  };

  MainWindow win;
  // GUI-1.7: verify offscreen Light and Dark theme rendering via QWidget::grab()
  win.execute_command("theme light", false);
  GUI_REQUIRE(!QApplication::font().bold());
  GUI_REQUIRE(QApplication::font().pointSizeF() <= 8.0);
  if (auto* pd = win.findChild<QDockWidget*>("PipelineDock")) {
    GUI_REQUIRE(pd->width() >= 285 && pd->width() <= 315);
  }
  if (auto* repl = win.findChild<CommandReplEdit*>()) {
    GUI_REQUIRE(repl->font().pointSizeF() <= 8.0 && !repl->font().bold());
  }
  GUI_REQUIRE(win.corner(Qt::BottomLeftCorner) == Qt::LeftDockWidgetArea);
  GUI_REQUIRE(win.corner(Qt::BottomRightCorner) == Qt::RightDockWidgetArea);
  win.resize(1020, 640);
  QCoreApplication::processEvents();
  if (auto* cd = win.findChild<QDockWidget*>("CommandLineDock")) GUI_REQUIRE(cd->width() <= win.viewport()->width() + 4);
  win.resize(1280, 820); QCoreApplication::processEvents();
  const QPixmap grab_light = win.grab();
  if (auto* cd = win.findChild<QDockWidget*>("CommandLineDock")) GUI_REQUIRE(cd->height() >= 270 && std::abs(win.properties_panel()->height() - cd->height()) <= 2);
  GUI_REQUIRE(!grab_light.isNull() && grab_light.width() >= 1100);
  win.execute_command("theme dark", false);
  const QPixmap grab_dark = win.grab();
  GUI_REQUIRE(!grab_dark.isNull() && grab_dark.toImage() != grab_light.toImage());
  win.execute_command("theme light", false);

  win.open_cad_file(QString::fromStdString(stl_path.string()));
  wait_idle(win);
  GUI_REQUIRE(win.snapshot().has_facets);
  GUI_REQUIRE(win.snapshot().volumes.size() == 1);

  // Verify Explorer Material / BC column expands dynamically with material length
  if (auto* tv = win.findChild<QTreeView*>("VolumeTreeView")) {
    const int w_short = tv->columnWidth(2);
    win.execute_command("material * divertor_lower_tungsten", false);
    QCoreApplication::processEvents();
    const int w_long = tv->columnWidth(2);
    GUI_REQUIRE(w_long > w_short);
  }

  // Move camera, assign material, verify camera does NOT reset (GUI-0.5) + Undo/Redo (GUI-6.1)
  win.viewport()->focus_point(Vec3{5.0, 5.0, 5.0});
  const Vec3 cam_before = win.viewport()->camera_target();
  win.execute_command("material * steel", false);
  GUI_REQUIRE(win.snapshot().volumes[0].material == "steel");
  GUI_REQUIRE(length(win.viewport()->camera_target() - cam_before) < 1e-6);
  GUI_REQUIRE(win.undo_stack()->canUndo());
  win.undo_stack()->undo();
  GUI_REQUIRE(win.snapshot().volumes[0].material != "steel");
  win.undo_stack()->redo();
  GUI_REQUIRE(win.snapshot().volumes[0].material == "steel");

  // GUI-6.2: accessibility walk — every non-internal icon-only QToolButton has accessibleName/text/toolTip
  for (auto* btn : win.findChildren<QToolButton*>()) {
    if (btn->objectName().startsWith("qt_")) continue;
    GUI_REQUIRE(!btn->text().isEmpty() || !btn->accessibleName().isEmpty() ||
                !btn->toolTip().isEmpty());
  }

  // Verify + Export .h5m via MainWindow command pipeline
  win.execute_command("verify 100", false);
  wait_idle(win);
  win.execute_command("export " + quote_command_arg(QString::fromStdString(h5m_path.string())),
                      false);
  wait_idle(win);
  GUI_REQUIRE(std::filesystem::exists(h5m_path));

  // GUI-2.1 / GUI-2.2 / GUI-2.7 / GUI-4.1: test AppState selection/visibility + zero vertex rebuilds
  const std::size_t rebuilds_before = win.viewport()->geometry_rebuild_count();
  win.app_state()->select_volumes({1});
  GUI_REQUIRE(win.app_state()->selection().volumes.count(1) == 1 && win.viewport()->selected_volumes().count(1) == 1);
  win.app_state()->set_hidden({1});
  GUI_REQUIRE(win.app_state()->selection().hidden.count(1) == 1 && win.viewport()->hidden_volumes().count(1) == 1);
  win.viewport()->set_color_by(ColorByMode::Material);
  GUI_REQUIRE(win.viewport()->geometry_rebuild_count() == rebuilds_before && win.viewport()->color_update_count() >= 3);
  win.execute_command("colorby quality", false);
  GUI_REQUIRE(win.viewport()->color_update_count() >= 4);

  win.execute_command("meshsize 0.125 2.5", false);
  GUI_REQUIRE(std::abs(win.pipeline_settings().min_size - 0.125) < 1e-9 && std::abs(win.pipeline_settings().max_size - 2.5) < 1e-9);
  win.execute_command("mesher gmsh", false); win.execute_command("volumemesh on", false); win.execute_command("gmshalgo 6 4", false);
  QComboBox* algo2d_cb = nullptr;
  for (auto* cb : win.findChildren<QComboBox*>()) if (cb->toolTip().contains("Mesh.Algorithm)")) algo2d_cb = cb;
  GUI_REQUIRE(algo2d_cb != nullptr && !algo2d_cb->isHidden());
  GUI_REQUIRE(win.pipeline_settings().volume_tets && win.pipeline_settings().mesher == "gmsh" && win.pipeline_settings().gmsh_algo_2d == 6 && win.pipeline_settings().gmsh_algo_3d == 4);
  win.execute_command("volumemesh off", false); win.execute_command("mesher occt", false);
  GUI_REQUIRE(algo2d_cb->isHidden() && !win.pipeline_settings().volume_tets && win.pipeline_settings().mesher == "occt");

  // Verify dynamic clipping & floating section scrubber visibility
  auto* hud = win.viewport()->findChild<ViewportHud*>();
  GUI_REQUIRE(hud != nullptr);
  GUI_REQUIRE(hud->isHidden());
  win.execute_command("clip x 0.425", false);
  GUI_REQUIRE(win.viewport()->clip_axis() == ClipAxis::X && std::abs(win.viewport()->clip_position() - 0.425f) < 1e-4f && !hud->isHidden());
  win.execute_command("clip xy 0.5", false); GUI_REQUIRE(win.viewport()->clip_axis() == ClipAxis::Z);
  win.execute_command("clip yz 0.5", false); GUI_REQUIRE(win.viewport()->clip_axis() == ClipAxis::X);
  win.execute_command("clip zx 0.5", false); GUI_REQUIRE(win.viewport()->clip_axis() == ClipAxis::Y);
  win.execute_command("clip view 0.35", false);
  GUI_REQUIRE(win.viewport()->clip_axis() == ClipAxis::View && std::abs(win.viewport()->clip_position() - 0.35f) < 1e-4f);
  win.execute_command("clip off", false);
  GUI_REQUIRE(hud->isHidden());

  // Verify MainToolBar has Grid (default off), Ortho, Color By, Clip, Edges, Shaded, Wireframe, X-Ray, Edge icons
  QAction *grid_act = nullptr, *ortho_act = nullptr;
  for (QAction* a : win.findChildren<QAction*>()) {
    if (a->text() == "Grid") grid_act = a; else if (a->text() == "Ortho") ortho_act = a;
  }
  QToolButton* edge_btn = nullptr;
  for (auto* b : win.findChildren<QToolButton*>()) if (b->accessibleName() == "Edge") edge_btn = b;
  GUI_REQUIRE(edge_btn != nullptr);
  edge_btn->click(); GUI_REQUIRE(edge_btn->isChecked()); win.app_state()->select_edge(1);
  GUI_REQUIRE(win.properties_panel()->current_page_index() == 4 && win.viewport()->selected_edge() == 1);
  win.execute_command("meshsize curve 1 0.1 0.5", false); GUI_REQUIRE(win.snapshot().curve_mesh_sizes.count(1) == 1);
  win.app_state()->clear_selection(); GUI_REQUIRE(win.properties_panel()->current_page_index() == 0 && win.viewport()->selected_edge() == 0);
  win.execute_command("meshsize clear", false);
  GUI_REQUIRE(grid_act && !grid_act->isChecked());
  win.execute_command("ortho on", false);
  win.execute_command("colorby material", false);
  GUI_REQUIRE(ortho_act && ortho_act->isChecked());
  win.execute_command("grid on", false);
  win.execute_command("ortho off", false);
  GUI_REQUIRE(grid_act->isChecked() && !ortho_act->isChecked());
  win.execute_command("grid off", false);
  GUI_REQUIRE(!grid_act->isChecked());
  win.viewport()->set_measure_plane(MeasurePlane::XY); GUI_REQUIRE(win.viewport()->measure_plane() == MeasurePlane::XY && ortho_act->isChecked());
  win.viewport()->set_measure_plane(MeasurePlane::YZ); GUI_REQUIRE(win.viewport()->measure_plane() == MeasurePlane::YZ && ortho_act->isChecked());
  win.viewport()->set_measure_plane(MeasurePlane::XZ); GUI_REQUIRE(win.viewport()->measure_plane() == MeasurePlane::XZ && ortho_act->isChecked());
  win.viewport()->set_measure_plane(MeasurePlane::Dist3D); GUI_REQUIRE(win.viewport()->measure_plane() == MeasurePlane::Dist3D && !ortho_act->isChecked());
  Vec3 p_snap{2.0, 4.4, 9.0};
  const int sf = snap_measure_plane_point(BBox{{0, 0, 0}, {10, 10, 10}}, 1, 1.0, false, {}, false, p_snap);
  GUI_REQUIRE(sf == 1 && std::abs(p_snap.y - 5.0) < 1e-9 && std::abs(p_snap.z - 5.0) < 1e-9);
  const QImage win_img = win.grab().toImage();
  for (auto* b : win.findChildren<QToolButton*>()) {
    if (b->accessibleName() != "Measure" || b->width() <= 8) continue;
    GUI_REQUIRE(b->parentWidget() && b->parentWidget()->height() <= 38 && b->y() >= 0 && b->y() + b->height() <= b->parentWidget()->height());
    for (int dx = 2; dx <= 12; dx += 2) {
      for (int y = 4; y < b->height() - 4; y += 3) {
        const QRgb px = win_img.pixel(b->mapTo(&win, QPoint(b->width() - dx, y)));
        GUI_REQUIRE(qRed(px) > 15 || qGreen(px) > 15 || qBlue(px) > 15);
      }
    }
  }

  const auto proj_dir = tmp_dir / "saved_proj.meshx"; std::filesystem::create_directories(proj_dir);
  win.save_project_dir(QString::fromStdString(proj_dir.string())); GUI_REQUIRE(std::filesystem::exists(proj_dir / "gui_state.ini"));

  const auto orig_cwd = std::filesystem::current_path();
  GUI_REQUIRE(win.cwd_button() && !win.cwd_button()->text().isEmpty() && known_command_names().contains("pwd"));
  win.execute_command("cd " + quote_command_arg(QString::fromStdString(tmp_dir.string())), false);
  GUI_REQUIRE(std::filesystem::equivalent(std::filesystem::current_path(), tmp_dir));
  std::filesystem::current_path(orig_cwd); win.update_cwd_indicator(); MainWindow win2;
  win2.open_project_dir(QString::fromStdString(proj_dir.string()));
  wait_idle(win2);
  GUI_REQUIRE(std::abs(win2.pipeline_settings().min_size - 0.125) < 1e-9);
  GUI_REQUIRE(std::abs(win2.pipeline_settings().max_size - 2.5) < 1e-9);
  GUI_REQUIRE(win2.app_state()->selection().hidden.count(1) == 1);

  // Verify H5M and VTK round-trip via Project API
  api::Project h5m_reader;
  GUI_REQUIRE(h5m_reader.import_cad(h5m_path.string()).is_ok());
  GUI_REQUIRE(h5m_reader.volumes().size() == 1);
  GUI_REQUIRE(h5m_reader.volumes()[0].material == "steel");
  GUI_REQUIRE(h5m_reader.export_dagmc(h5m_path.string(), vtk_path.string()).is_ok());

  // GUI-5.7: Recipe save -> load -> run_recipe round-trip test
  const auto recipe_path = tmp_dir / "roundtrip_recipe.yaml";
  const auto recipe_h5m = tmp_dir / "recipe_out.h5m";
  api::Recipe rec;
  rec.units = "cm"; rec.input_file = stl_path.string();
  rec.do_heal = false; rec.do_imprint = false;
  rec.material_globs = {{"*", "steel"}}; rec.output_h5m = recipe_h5m.string();
  GUI_REQUIRE(api::save_recipe_file(rec, recipe_path.string()).is_ok());
  auto loaded_rec = api::load_recipe_file(recipe_path.string());
  GUI_REQUIRE(loaded_rec.is_ok() && loaded_rec.value().material_globs.size() == 1);
  auto run_res = api::run_recipe(loaded_rec.value());
  GUI_REQUIRE(run_res.is_ok() && run_res.value().watertight);
  GUI_REQUIRE(std::filesystem::exists(recipe_h5m));
}

void test_compact_dialogs() {
  QWidget host;
  host.setStyleSheet(build_stylesheet(ThemeMode::Light));
  host.resize(1200, 760);

  int w = 0, h = 0;
  bool non_native = false, detail_view = false;
  QTimer::singleShot(30, [&] {
    if (auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
      w = dlg->width(); h = dlg->height();
      non_native = dlg->testOption(QFileDialog::DontUseNativeDialog);
      detail_view = (dlg->viewMode() == QFileDialog::Detail);
      GUI_REQUIRE(!dlg->grab().isNull()); dlg->reject();
    }
  });
  const QStringList res = open_files_dialog(&host, "Import CAD, Mesh, or DAGMC File(s)",
                                          "All Supported (*.step *.stp);;All Files (*)");
  GUI_REQUIRE(res.isEmpty() && non_native && detail_view);
  GUI_REQUIRE(w > 400 && w <= 640 && h > 300 && h <= 420);

  auto unsaved_dlg = create_unsaved_changes_dialog(&host);
  unsaved_dlg->show();
  QApplication::processEvents();
  GUI_REQUIRE(unsaved_dlg->buttons().size() == 3);
  int sum_btn_w = 0;
  for (QAbstractButton* btn : unsaved_dlg->buttons()) {
    const int icon_w = btn->icon().isNull() ? 0 : btn->iconSize().width() + 6;
    const int needed = btn->fontMetrics().horizontalAdvance(btn->text()) + icon_w + 16;
    GUI_REQUIRE(btn->width() >= needed);
    sum_btn_w += btn->width();
  }
  GUI_REQUIRE(unsaved_dlg->width() >= sum_btn_w + 16);
  GUI_REQUIRE(unsaved_dlg->width() <= sum_btn_w + 160);
  GUI_REQUIRE(unsaved_dlg->width() <= 520);
  unsaved_dlg->close();
}

}  // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  test_theme_and_icons();
  test_command_parser();
  test_viewport_scene_and_picking();
  test_pipeline_state_and_500_vol_tree();
  test_main_window_smoke();
  test_compact_dialogs();
  std::cout << "test_gui_widgets: all checks passed\n";
  return 0;
}
