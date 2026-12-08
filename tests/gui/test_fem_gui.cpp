// SPDX-License-Identifier: BSD-3-Clause
#include <QApplication>
#include <QElapsedTimer>
#include <QPushButton>
#include <QScrollArea>
#include <QTableWidget>

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>

#include <cstdlib>
#include <filesystem>
#include <iostream>

#include "meshx/api/project.hpp"
#include "meshx/fem/exodus_io.hpp"
#include "meshx/gui/command_exec.hpp"
#include "meshx/gui/diagnostics_panel.hpp"
#include "meshx/gui/main_window.hpp"
#include "meshx/gui/viewport_overlay.hpp"
#include "meshx/gui/viewport_scene.hpp"

#define FEM_GUI_REQUIRE(cond)                                                  \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": " #cond "\n"; \
      std::exit(1);                                                            \
    }                                                                          \
  } while (0)

using namespace meshx;
using namespace meshx::gui;

namespace {

void wait_idle(MainWindow& win, int timeout_ms = 20000) {
  QElapsedTimer t;
  t.start();
  QApplication::processEvents();
  while ((win.is_busy()) && t.elapsed() < timeout_ms) {
    QApplication::processEvents();
  }
  QApplication::processEvents();
}

void test_workbench_switching_and_fem_slice() {
  namespace fs = std::filesystem;
  const fs::path tmp = fs::temp_directory_path() / "meshx_fem_gui_test";
  fs::remove_all(tmp);
  fs::create_directories(tmp);
  const fs::path brep_p = tmp / "two_boxes.brep";
  {
    BRep_Builder b;
    TopoDS_Compound comp;
    b.MakeCompound(comp);
    b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 4, 4, 4).Shape());
    b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(4, 0, 0), 4, 4, 4).Shape());
    BRepTools::Write(comp, brep_p.string().c_str());
  }

  MainWindow win;
  win.resize(1360, 840); (void)win.grab(); QApplication::processEvents();
  win.workbench_switcher()->setCurrentIndex(1); FEM_GUI_REQUIRE(win.workbench() == WorkbenchMode::Fem);
  win.set_workbench(WorkbenchMode::Dagmc); QApplication::processEvents();
  FEM_GUI_REQUIRE(win.workbench() == WorkbenchMode::Dagmc);
  FEM_GUI_REQUIRE(win.properties_panel()->summary_units_text() == "cm (DAGMC)");
  FEM_GUI_REQUIRE(win.properties_panel()->title_text() == "Inspector — Project Summary" &&
                  win.properties_panel()->findChild<QFrame*>("InspectorCard") != nullptr);
  FEM_GUI_REQUIRE(win.explorer_stack()->currentIndex() == 0);
  FEM_GUI_REQUIRE(win.pipeline_stack()->currentIndex() == 0);
  FEM_GUI_REQUIRE(win.act_run_dagmc()->isVisible());
  FEM_GUI_REQUIRE(!win.act_fem_mesh()->isVisible());

  win.open_cad_file(QString::fromStdString(brep_p.string()));
  wait_idle(win);
  FEM_GUI_REQUIRE(win.snapshot().volumes.size() == 2);
  FEM_GUI_REQUIRE(win.import_unit_label() != nullptr);
  FEM_GUI_REQUIRE(win.import_unit_label()->text().contains("cm"));

  // Changing source unit to mm rescales the loaded geometry by 0.1 -> cm
  const double vol_cm = win.snapshot().volumes.front().volume;
  win.set_import_source_unit("mm");
  wait_idle(win);
  FEM_GUI_REQUIRE(win.snapshot().source_unit_name == "mm");
  FEM_GUI_REQUIRE(win.snapshot().volumes.front().volume < vol_cm * 0.01);
  FEM_GUI_REQUIRE(win.properties_panel()->summary_units_text().contains("from mm"));
  win.set_import_source_unit("cm");
  wait_idle(win);
  FEM_GUI_REQUIRE(win.snapshot().source_unit_name == "cm");

  // Switch to FEM workbench and confirm state + selection + Inspector mode survive
  win.app_state()->select_volumes({1});
  win.set_workbench(WorkbenchMode::Fem);
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.workbench() == WorkbenchMode::Fem);
  FEM_GUI_REQUIRE(win.properties_panel()->summary_units_text() == "cm (FEM)");
  FEM_GUI_REQUIRE(win.explorer_stack()->currentIndex() == 1);
  FEM_GUI_REQUIRE(win.pipeline_stack()->currentIndex() == 1);
  FEM_GUI_REQUIRE(!win.act_run_dagmc()->isVisible());
  FEM_GUI_REQUIRE(win.act_fem_mesh()->isVisible());
  FEM_GUI_REQUIRE(win.act_poor_markers() && win.act_poor_markers()->isChecked() && win.viewport()->show_poor_tet_markers());
  win.act_poor_markers()->setChecked(false); FEM_GUI_REQUIRE(!win.viewport()->show_poor_tet_markers()); win.act_poor_markers()->setChecked(true);
  FEM_GUI_REQUIRE(win.snapshot().volumes.size() == 2);
  FEM_GUI_REQUIRE(win.app_state()->selection().volumes.count(1) == 1);
  FEM_GUI_REQUIRE(win.fem_explorer()->model_tree()->columnCount() == 2);
  FEM_GUI_REQUIRE(win.fem_explorer()->blocks_root() != nullptr);
  FEM_GUI_REQUIRE(win.fem_explorer()->model_tree()->topLevelItem(0) ==
                  win.fem_explorer()->blocks_root());
  FEM_GUI_REQUIRE(win.fem_explorer()->blocks_root()->childCount() == 2);
  FEM_GUI_REQUIRE(win.fem_explorer()->blocks_root()->child(0)->childCount() == 6);

  // Selecting a Surface child item in the FEM Model Tree selects that surface in AppState
  // and automatically switches the bottom editor tabs from Block (0) to Sets (1).
  FEM_GUI_REQUIRE(win.fem_explorer()->editor_tabs()->currentIndex() == 0);
  QTreeWidgetItem* first_face = win.fem_explorer()->blocks_root()->child(0)->child(0);
  win.fem_explorer()->model_tree()->clearSelection();
  first_face->setSelected(true);
  QApplication::processEvents();
  FEM_GUI_REQUIRE(!win.app_state()->selection().surfaces.empty());
  FEM_GUI_REQUIRE(win.fem_explorer()->editor_tabs()->currentIndex() == 1);
  FEM_GUI_REQUIRE(win.properties_panel()->surface_bc_text() == "none");
  emit win.fem_explorer()->sideset_from_surfaces_requested("wall_bc");
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.properties_panel()->surface_bc_text() == "Side Set: wall_bc");
  emit win.fem_explorer()->nodeset_from_surfaces_requested("wall_nodes");
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.fem_explorer()->nodesets_root()->childCount() == 1);
  FEM_GUI_REQUIRE(win.viewport()->highlighted_node_count() > 0);
  FEM_GUI_REQUIRE(win.properties_panel()->surface_bc_text() ==
                  "Side Set: wall_bc / Node Set: wall_nodes");

  win.app_state()->select_volumes({});
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.properties_panel()->title_text() == "Inspector — FEM Summary");
  win.app_state()->select_volumes({1});
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.fem_explorer()->editor_tabs()->currentIndex() == 0);

  // Exercise FEM Explorer sets/fields, 3D meshing, quality audit, slice, & Exodus export
  if (api::is_gmsh_backend_available()) {
    win.execute_command("imprint 0 error", false);
    wait_idle(win);
    emit win.fem_explorer()->block_assign_requested(11, "fuel");
    emit win.fem_explorer()->sideset_from_plane_requested(0, 0.0, "x0_wall", "Dirichlet");
    emit win.fem_explorer()->sizing_field_requested("Volume", 1, 0.2, 1.8, 5000);
    FEM_GUI_REQUIRE(win.fem_explorer()->sidesets_root()->childCount() >= 1);
    FEM_GUI_REQUIRE(win.fem_explorer()->fields_root()->childCount() == 1);
    FEM_GUI_REQUIRE(win.snapshot().vol_max_elements.at(1) == 5000);
    FEM_GUI_REQUIRE(win.snapshot().pending_local_vols.count(1) == 1);
    emit win.properties_panel()->local_mesh_size_requested({2}, 0.3, 1.5);
    emit win.properties_panel()->surface_mesh_size_requested(1, 0.1, 0.8);
    QApplication::processEvents();
    FEM_GUI_REQUIRE(win.fem_explorer()->fields_root()->childCount() == 3);
    FEM_GUI_REQUIRE(win.snapshot().pending_local_vols.count(2) == 1);
    FEM_GUI_REQUIRE(win.snapshot().pending_local_surfs.count(1) == 1);

    auto* max_elems_sb = win.fem_pipeline()->max_elements_spin();
    FEM_GUI_REQUIRE(max_elems_sb != nullptr);
    max_elems_sb->setValue(125000);
    FEM_GUI_REQUIRE(win.fem_pipeline()->current_refine_spec().max_total_elements == 125000);

    // Local Auto-Refine dedicated controls: target kind/IDs, min/max size, max elements
    FEM_GUI_REQUIRE(win.fem_pipeline()->local_kind_combo() != nullptr);
    FEM_GUI_REQUIRE(win.fem_pipeline()->local_ids_edit() != nullptr);
    win.fem_pipeline()->local_kind_combo()->setCurrentText("Volume");
    win.fem_pipeline()->local_ids_edit()->setText("1, 2");
    win.fem_pipeline()->local_min_size_spin()->setValue(0.25);
    win.fem_pipeline()->local_max_size_spin()->setValue(1.4);
    win.fem_pipeline()->local_max_elements_spin()->setValue(6000);
    const auto loc_in = win.fem_pipeline()->local_target_input();
    FEM_GUI_REQUIRE(loc_in.ids.size() == 2);
    FEM_GUI_REQUIRE(loc_in.ids[0] == 1 && loc_in.ids[1] == 2);
    FEM_GUI_REQUIRE(loc_in.max_elements == 6000);
    emit win.fem_pipeline()->local_target_apply_requested(
        loc_in.kind, loc_in.ids, loc_in.min_size, loc_in.max_size, loc_in.max_elements);
    QApplication::processEvents();
    FEM_GUI_REQUIRE(win.snapshot().vol_max_elements.at(2) == 6000);

    auto* order_cb = win.fem_pipeline()->findChild<QComboBox*>("femOrderCombo");
    FEM_GUI_REQUIRE(order_cb != nullptr);
    FEM_GUI_REQUIRE(order_cb->count() == 3);
    order_cb->setCurrentIndex(1);
    FEM_GUI_REQUIRE(win.fem_pipeline()->current_mesh_spec().element_order == 2);
    FEM_GUI_REQUIRE(!win.fem_pipeline()->current_mesh_spec().fast_order2);
    order_cb->setCurrentIndex(2);
    FEM_GUI_REQUIRE(win.fem_pipeline()->current_mesh_spec().element_order == 2);
    FEM_GUI_REQUIRE(win.fem_pipeline()->current_mesh_spec().fast_order2);
    order_cb->setCurrentIndex(0);
    auto* pipe_scroll = win.fem_pipeline()->findChild<QScrollArea*>();
    FEM_GUI_REQUIRE(pipe_scroll != nullptr);
    FEM_GUI_REQUIRE(pipe_scroll->widget()->minimumSizeHint().width() <= 280);

    emit win.fem_pipeline()->gmsh_algorithm_2d_changed(6);
    emit win.fem_pipeline()->gmsh_algorithm_3d_changed(1);
    emit win.fem_pipeline()->gmsh_threads_changed(4);
    QApplication::processEvents();
    const auto mspec = win.fem_pipeline()->current_mesh_spec();
    FEM_GUI_REQUIRE(mspec.gmsh_algorithm_2d == 6);
    FEM_GUI_REQUIRE(mspec.gmsh_algorithm_3d == 1);
    FEM_GUI_REQUIRE(mspec.gmsh_threads == 4);
    emit win.fem_pipeline()->gmsh_algorithm_2d_changed(5);
    emit win.fem_pipeline()->gmsh_algorithm_3d_changed(10);
    QApplication::processEvents();

    emit win.fem_pipeline()->mesh_requested();
    wait_idle(win);
    FEM_GUI_REQUIRE(win.snapshot().tet_count > 10);
    FEM_GUI_REQUIRE(win.snapshot().fem_blocks.size() == 2);
    FEM_GUI_REQUIRE(win.fem_pipeline()->current_elements_label() != nullptr);
    FEM_GUI_REQUIRE(win.fem_pipeline()->current_elements_label()->text().contains("tets"));
    FEM_GUI_REQUIRE(win.fem_pipeline()->local_current_elements_label() != nullptr);
    FEM_GUI_REQUIRE(win.fem_pipeline()->local_current_elements_label()->text().contains("tets"));
    win.fem_pipeline()->local_kind_combo()->setCurrentText("Surface");
    win.fem_pipeline()->local_ids_edit()->setText("1");
    QApplication::processEvents();
    FEM_GUI_REQUIRE(win.fem_pipeline()->local_current_elements_label()->text().contains("tris"));
    win.fem_pipeline()->local_kind_combo()->setCurrentText("Volume");
    win.fem_pipeline()->local_ids_edit()->setText("1, 2");
    QApplication::processEvents();
    FEM_GUI_REQUIRE(win.fem_pipeline()->local_current_elements_label()->text().contains("2 vols"));

    // Partial RefinementRegion UI: visual mouse selection + Scope toggle + live preview count
    win.fem_pipeline()->local_target_mode_combo()->setCurrentIndex(1);
    auto* rw = win.fem_pipeline()->local_region_widget();
    FEM_GUI_REQUIRE(rw != nullptr && !rw->paint_button()->icon().isNull() && !rw->lasso_button()->icon().isNull() &&
                    !rw->zone_button()->icon().isNull() && !rw->erase_button()->icon().isNull());
    api::RefinementRegionInfo drawn;
    drawn.shape = 1;  // Box drawn visually with mouse
    drawn.center = {2.0, 2.0, 2.0};
    drawn.size = {2.0, 2.0, 2.0};
    drawn.radius = 1.0;
    const auto before_colors = win.viewport()->color_update_count();
    emit win.viewport()->zone_region_updated(drawn, {1}, {1});
    win.viewport()->set_preview_region(drawn, true);
    QApplication::processEvents();
    FEM_GUI_REQUIRE(win.viewport()->color_update_count() > before_colors);
    FEM_GUI_REQUIRE(rw->scope_volumes_edit()->text() == "1");
    FEM_GUI_REQUIRE(rw->current_elements_label()->text().contains("elems"));
    rw->scope_mode_combo()->setCurrentIndex(1);  // Scoped
    rw->max_size_spin()->setValue(0.6);
    rw->max_elements_spin()->setValue(500);
    emit rw->region_upsert_requested(rw->current_region());
    QApplication::processEvents();
    FEM_GUI_REQUIRE(win.snapshot().refinement_regions.size() == 1);
    FEM_GUI_REQUIRE(rw->current_elements_label()->text().contains("elems"));
    FEM_GUI_REQUIRE(rw->scope_mode_combo()->minimumSizeHint().width() >= 50);
    // Verify Partial Region fits inside the 295px right dock and Whole mode collapses blank space
    auto* card7 = qobject_cast<CollapsibleCard*>(rw->parentWidget()->parentWidget());
    FEM_GUI_REQUIRE(card7 != nullptr);
    card7->set_expanded(true);
    QApplication::processEvents();
    FEM_GUI_REQUIRE(rw->minimumSizeHint().width() <= 280);
    FEM_GUI_REQUIRE(rw->zone_button()->y() == rw->erase_button()->y());
    FEM_GUI_REQUIRE(rw->erase_button()->x() > rw->zone_button()->x());
    const int partial_card_h = card7->body_widget()->layout()->sizeHint().height();
    win.fem_pipeline()->local_target_mode_combo()->setCurrentIndex(0);
    QApplication::processEvents();
    const int whole_card_h = card7->body_widget()->layout()->sizeHint().height();
    FEM_GUI_REQUIRE(whole_card_h < partial_card_h - 60);
    win.fem_pipeline()->local_target_mode_combo()->setCurrentIndex(1);
    QApplication::processEvents();
    win.viewport()->set_pick_mode(PickMode::PaintRegion);
    win.viewport()->set_pick_mode(PickMode::LassoRegion);
    win.viewport()->set_pick_mode(PickMode::PlaceZone);
    win.viewport()->set_pick_mode(PickMode::Volume);

    // Verify toggle-off, Zone shape persistence across clicks, and multi-zone accumulation
    rw->shape_combo()->setCurrentIndex(1);  // Box
    rw->zone_button()->click();
    QApplication::processEvents();
    FEM_GUI_REQUIRE(rw->zone_button()->isChecked());
    FEM_GUI_REQUIRE(win.viewport()->active_zone_shape() == 1);
    emit win.viewport()->zone_commit_requested(drawn);
    QApplication::processEvents();
    FEM_GUI_REQUIRE(win.snapshot().refinement_regions.size() == 2);
    // Selecting a saved region triggers distinct highlight recolor cleanly
    const auto before_sel = win.viewport()->color_update_count();
    emit rw->active_region_changed(win.snapshot().refinement_regions.front().id);
    QApplication::processEvents();
    FEM_GUI_REQUIRE(win.viewport()->color_update_count() > before_sel);
    emit rw->active_region_changed(0);
    QApplication::processEvents();
    FEM_GUI_REQUIRE(rw->shape_combo()->currentIndex() == 1);
    rw->zone_button()->click();  // Second click toggles selection mode OFF
    QApplication::processEvents();
    FEM_GUI_REQUIRE(!rw->zone_button()->isChecked());
    rw->lasso_button()->click();
    QApplication::processEvents();
    FEM_GUI_REQUIRE(rw->lasso_button()->isChecked());
    rw->lasso_button()->click();  // Re-click toggles Lasso OFF
    QApplication::processEvents();
    FEM_GUI_REQUIRE(!rw->lasso_button()->isChecked());
    win.viewport()->set_pick_mode(PickMode::PlaceZone);
    emit win.viewport()->pick_mode_changed(5);
    QApplication::processEvents();
    FEM_GUI_REQUIRE(rw->zone_button()->isChecked());
    win.viewport()->set_pick_mode(PickMode::Volume);
    emit win.viewport()->pick_mode_changed(0);
    QApplication::processEvents();
    FEM_GUI_REQUIRE(!rw->zone_button()->isChecked());

    // Small-radius paint stroke on zoomed view / large triangles must not miss triangles
    win.viewport()->clear_painted_selection();
    win.viewport()->set_brush_radius(0.02);
    win.viewport()->set_pick_mode(PickMode::PaintRegion);
    QPoint p0(win.viewport()->width() / 2 - 20, win.viewport()->height() / 2 - 10);
    QPoint p1(win.viewport()->width() / 2 + 20, win.viewport()->height() / 2 + 10);
    QMouseEvent mp(QEvent::MouseButtonPress, QPointF(p0), QPointF(p0), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent mm(QEvent::MouseMove, QPointF(p1), QPointF(p1), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent mr(QEvent::MouseButtonRelease, QPointF(p1), QPointF(p1), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(win.viewport(), &mp);
    QApplication::sendEvent(win.viewport(), &mm);
    QApplication::sendEvent(win.viewport(), &mr);
    QApplication::processEvents();
    const std::size_t painted_n = win.viewport()->painted_triangle_count();
    FEM_GUI_REQUIRE(painted_n > 0);
    // Saving a painted region must preserve exact painted triangle count without expanding
    api::RefinementRegionInfo pr = rw->current_region();
    pr.id = 0;
    pr.shape = 3;
    pr.points = {{2.0, 2.0, 2.0}};
    emit rw->region_upsert_requested(pr);
    QApplication::processEvents();
    const std::uint32_t saved_pid = win.snapshot().refinement_regions.back().id;
    FEM_GUI_REQUIRE(win.viewport()->saved_region_triangle_count(saved_pid) == painted_n);
    emit rw->region_delete_requested(saved_pid);
    QApplication::processEvents();
    // Repaint then test dedicated Eraser tool removes painted selection cleanly
    QApplication::sendEvent(win.viewport(), &mp);
    QApplication::sendEvent(win.viewport(), &mm);
    QApplication::sendEvent(win.viewport(), &mr);
    QApplication::processEvents();
    FEM_GUI_REQUIRE(win.viewport()->painted_triangle_count() > 0);
    // Dedicated Eraser tool removes painted selection without exiting/broken state
    rw->erase_button()->click();
    QApplication::processEvents();
    FEM_GUI_REQUIRE(rw->erase_button()->isChecked());
    win.viewport()->set_brush_radius(5.0);
    QApplication::sendEvent(win.viewport(), &mp);
    QApplication::sendEvent(win.viewport(), &mm);
    QApplication::sendEvent(win.viewport(), &mr);
    QApplication::processEvents();
    FEM_GUI_REQUIRE(win.viewport()->painted_triangle_count() == 0);
    rw->erase_button()->click();  // Re-click turns Eraser OFF
    QApplication::processEvents();
    FEM_GUI_REQUIRE(!rw->erase_button()->isChecked());
    win.viewport()->set_pick_mode(PickMode::Volume);

    emit win.fem_pipeline()->local_refine_requested();
    wait_idle(win);
    FEM_GUI_REQUIRE(win.snapshot().pending_local_regions.empty());

    win.fem_pipeline()->local_target_mode_combo()->setCurrentIndex(0);
    QApplication::processEvents();
    emit win.fem_pipeline()->local_refine_requested();
    wait_idle(win);
    FEM_GUI_REQUIRE(win.snapshot().pending_local_vols.empty());
    FEM_GUI_REQUIRE(win.snapshot().pending_local_surfs.empty());
    FEM_GUI_REQUIRE(win.snapshot().tet_count > 10);

    emit win.fem_pipeline()->verify_requested();
    wait_idle(win);

    // Trigger clip plane & quality map mode and verify tet slice geometry builds cleanly
    win.viewport()->set_color_by(ColorByMode::ElementBlock);
    win.viewport()->set_color_by(ColorByMode::FemQuality);
    win.viewport()->set_clip_plane(ClipAxis::X, 0.5f);
    QApplication::processEvents();

    // Volume mesh edges toolbar toggle + console command + GL build
    FEM_GUI_REQUIRE(win.act_volume_edges() != nullptr);
    FEM_GUI_REQUIRE(!win.viewport()->show_volume_edges());
    win.act_volume_edges()->trigger();
    (void)win.grab();
    QApplication::processEvents();
    FEM_GUI_REQUIRE(win.viewport()->show_volume_edges());
    FEM_GUI_REQUIRE(win.viewport()->volume_edge_vertex_count() > 0);
    win.execute_command("voledges off", false);
    QApplication::processEvents();
    FEM_GUI_REQUIRE(!win.act_volume_edges()->isChecked());
    FEM_GUI_REQUIRE(!win.viewport()->show_volume_edges());

    win.execute_command("exportmesh " + QString::fromStdString((tmp / "gui_exp.msh").string()), false);
    wait_idle(win);
    FEM_GUI_REQUIRE(fs::exists(tmp / "gui_exp.msh"));

    api::MeshBuffer mbuf;
    mbuf.nodes = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}};
    mbuf.tets = {{0, 1, 2, 3}, {1, 2, 3, 4}};
    mbuf.tet_block_ids = {1, 2};
    mbuf.tet_scaled_jacobians = {1.0, 1.0};
    auto slice = build_tet_slice_buffers(mbuf, {1.0, 0.0, 0.0, -0.25}, true, {});
    FEM_GUI_REQUIRE(!slice.tris.empty());
    FEM_GUI_REQUIRE(!slice.edges.empty());
    // Two face-sharing tets share 3 edges -> 6 + 6 - 3 = 9 unique edges (18 vertices); hiding block 2 -> 6 edges (12 vertices)
    const auto vedges_all = build_tet_wireframe_edges(mbuf, {});
    const auto vedges_vis = build_tet_wireframe_edges(mbuf, {2});
    FEM_GUI_REQUIRE(vedges_all.size() / 9 == 18);
    FEM_GUI_REQUIRE(vedges_vis.size() / 9 == 12);
  }

  // Delete Selected Volume via action + Undo/Redo toolbar actions + console delete
  win.app_state()->select_volumes({1});
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.act_delete() != nullptr && win.act_delete()->isEnabled());
  FEM_GUI_REQUIRE(win.act_undo() != nullptr && !win.act_undo()->icon().isNull());
  FEM_GUI_REQUIRE(win.act_redo() != nullptr && !win.act_redo()->icon().isNull());
  win.act_delete()->trigger();
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.snapshot().volumes.size() == 1);
  FEM_GUI_REQUIRE(win.snapshot().volumes[0].id == 2);
  if (api::is_gmsh_backend_available()) {
    FEM_GUI_REQUIRE(win.snapshot().tet_count > 0);
  }
  FEM_GUI_REQUIRE(win.act_undo()->isEnabled());
  win.act_undo()->trigger();
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.snapshot().volumes.size() == 2);
  FEM_GUI_REQUIRE(win.act_redo()->isEnabled());
  win.act_redo()->trigger();
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.snapshot().volumes.size() == 1);
  win.act_undo()->trigger();
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.snapshot().volumes.size() == 2);

  // Verify switching back to DAGMC preserves project
  win.set_workbench(WorkbenchMode::Dagmc);
  QApplication::processEvents();
  FEM_GUI_REQUIRE(win.explorer_stack()->currentIndex() == 0);
  FEM_GUI_REQUIRE(win.snapshot().volumes.size() == 2);
  FEM_GUI_REQUIRE(win.tree_model()->columnCount() == 3);
  FEM_GUI_REQUIRE(win.tree_model()->headerData(0, Qt::Horizontal, Qt::DisplayRole).toString() == "Name");
  FEM_GUI_REQUIRE(win.tree_model()->headerData(1, Qt::Horizontal, Qt::DisplayRole).toString() == "ID");
  FEM_GUI_REQUIRE(win.tree_model()->headerData(2, Qt::Horizontal, Qt::DisplayRole).toString() == "Material / BC");

  // Front plane = XZ looking from -Y (yaw=-90, pitch=0 -> +X right, +Z up)
  render::OrbitCamera front_cam;
  front_cam.set_standard_view(-90.0f, 0.0f);
  auto vc_front = hit_test_view_cube(QPoint(600 - 56, 62), QSize(600, 400), front_cam.view_matrix());
  FEM_GUI_REQUIRE(vc_front.has_value() && vc_front->name == "FRONT" &&
                  std::abs(vc_front->yaw_deg - (-90.0f)) < 1e-3f &&
                  std::abs(vc_front->pitch_deg) < 1e-3f);
  auto vc_home = hit_test_view_cube(QPoint(600 - 103, 23), QSize(600, 400), front_cam.view_matrix());
  FEM_GUI_REQUIRE(vc_home.has_value() && vc_home->name == "Iso" &&
                  std::abs(vc_home->yaw_deg - (-45.0f)) < 1e-3f);

  // Viewport background presets + custom hex color command
  win.execute_command("bgcolor ocean", false); FEM_GUI_REQUIRE(win.viewport()->bg_preset() == ViewportBgPreset::DeepOcean);
  win.execute_command("bgcolor #2d3748", false);
  FEM_GUI_REQUIRE(win.viewport()->bg_preset() == ViewportBgPreset::Custom && win.viewport()->custom_bg_color() == QColor("#2d3748"));
  win.execute_command("bgcolor auto", false); FEM_GUI_REQUIRE(win.viewport()->bg_preset() == ViewportBgPreset::Auto);

  // Delete all remaining volumes and verify empty viewport cleanup
  win.execute_command("delete 1 2", false); QApplication::processEvents();
  FEM_GUI_REQUIRE(win.snapshot().volumes.empty() && !win.snapshot().has_facets);
  fs::remove_all(tmp);
}

}  // namespace

void test_fem_diagnostics_quick_fixes() {
  DiagnosticsPanel panel;
  QString last_cmd;
  QObject::connect(&panel, &DiagnosticsPanel::fix_action_requested, [&](const QString& cmd) { last_cmd = cmd; });
  panel.set_issues({{"warning", "poor_tet_quality", 4, {1, 2, 3}, "Block 4 poor"},
                    {"warning", "cad_mesh_volume_error", 8, {4, 5, 6}, "Block 8 vol err"},
                    {"info", "thin_shell_aspect_ratio", 5, {7, 8, 9}, "Thin shell 5"},
                    {"error", "missing_volume_tets", 2, {0, 0, 0}, "Missing tets"}});
  auto* tbl = panel.findChild<QTableWidget*>();
  FEM_GUI_REQUIRE(tbl && tbl->rowCount() == 4);
  auto btn = [&](int r) { return qobject_cast<QPushButton*>(tbl->cellWidget(r, 5)); };
  FEM_GUI_REQUIRE(btn(0)->text() == "Auto-Refine Block" && btn(0)->isEnabled());
  FEM_GUI_REQUIRE(btn(1)->text() == "Refine Block" && btn(1)->isEnabled());
  FEM_GUI_REQUIRE(btn(2)->text() == "Info Only" && !btn(2)->isEnabled());
  FEM_GUI_REQUIRE(btn(3)->text() == "Remesh 3D FEM" && btn(3)->isEnabled());
  btn(0)->click(); FEM_GUI_REQUIRE(last_cmd == "fem_local_refine 4");
  btn(1)->click(); FEM_GUI_REQUIRE(last_cmd == "fem_local_refine 8");
  btn(3)->click(); FEM_GUI_REQUIRE(last_cmd == "fem_mesh");
  FEM_GUI_REQUIRE(known_command_names().contains("fem_local_refine") && known_command_names().contains("fem_refine"));
  QStringList batch_cmds;
  QObject::connect(&panel, &DiagnosticsPanel::fix_all_requested, [&](const QStringList& cmds) { batch_cmds = cmds; });
  for (auto* b : panel.findChildren<QPushButton*>()) {
    if (b->text() == "Fix All (3)") { b->click(); break; }
  }
  FEM_GUI_REQUIRE(batch_cmds == QStringList({"fem_mesh", "fem_local_refine 4 8"}));
}

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  test_workbench_switching_and_fem_slice();
  test_fem_diagnostics_quick_fixes();
  std::cout << "test_fem_gui: all checks passed\n";
  return 0;
}
