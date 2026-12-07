// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/main_window.hpp"

#include "meshx/gui/command_dock.hpp"
#include "meshx/gui/fem_local_region_widget.hpp"
#include "meshx/gui/fem_pipeline_panel.hpp"
#include "meshx/gui/viewport_widget.hpp"

namespace meshx::gui {
namespace {

bool regions_equal(const api::RefinementRegionInfo& a, const api::RefinementRegionInfo& b) {
  auto eq_v = [](Vec3 u, Vec3 v) { return u.x == v.x && u.y == v.y && u.z == v.z; };
  return a.shape == b.shape && eq_v(a.center, b.center) && eq_v(a.size, b.size) &&
         eq_v(a.axis, b.axis) && a.radius == b.radius && a.thickness == b.thickness &&
         a.min_mesh_size == b.min_mesh_size && a.max_mesh_size == b.max_mesh_size &&
         a.max_elements == b.max_elements && a.scoped_only == b.scoped_only &&
         a.scope_volumes == b.scope_volumes && a.scope_surfaces == b.scope_surfaces &&
         a.points.size() == b.points.size();
}

}  // namespace

void MainWindow::sync_fem_region_snapshot() {
  snapshot_.refinement_regions = project_.refinement_regions();
  const auto pr = project_.pending_local_refine_regions();
  snapshot_.pending_local_regions = {pr.begin(), pr.end()};
  snapshot_.region_elem_counts =
      snapshot_.has_facets ? project_.region_element_counts() : std::map<std::uint32_t, std::size_t>{};
  if (viewport_) {
    const std::uint32_t aid = (fem_pipeline_ && fem_pipeline_->local_region_widget())
                                  ? fem_pipeline_->local_region_widget()->selected_region_id()
                                  : 0;
    viewport_->set_refinement_regions(snapshot_.refinement_regions, aid);
  }
}

void MainWindow::wire_fem_region_controls() {
  if (!fem_pipeline_ || !fem_pipeline_->local_region_widget()) return;
  auto* rw = fem_pipeline_->local_region_widget();

  connect(rw, &FemLocalRegionWidget::pick_zone_tool_requested, this, [this](int zshape) {
    if (viewport_) {
      viewport_->set_active_zone_shape(zshape);
      viewport_->set_pick_mode(PickMode::PlaceZone);
    }
  });
  connect(rw, &FemLocalRegionWidget::paint_tool_requested, this, [this, rw] {
    if (viewport_) {
      viewport_->set_brush_radius(rw->current_region().radius);
      viewport_->set_pick_mode(PickMode::PaintRegion);
    }
  });
  connect(rw, &FemLocalRegionWidget::erase_tool_requested, this, [this, rw] {
    if (viewport_) {
      viewport_->set_brush_radius(rw->current_region().radius);
      viewport_->set_pick_mode(PickMode::EraseRegion);
    }
  });
  connect(rw, &FemLocalRegionWidget::lasso_tool_requested, this, [this] {
    if (viewport_) viewport_->set_pick_mode(PickMode::LassoRegion);
  });
  connect(rw, &FemLocalRegionWidget::pick_mode_off_requested, this, [this] {
    if (viewport_) {
      viewport_->set_pick_mode(PickMode::Volume);
      emit viewport_->pick_mode_changed(0);
    }
  });
  connect(rw, &FemLocalRegionWidget::paint_clear_requested, this, [this] {
    if (viewport_) viewport_->clear_painted_selection();
  });
  connect(rw, &FemLocalRegionWidget::brush_radius_changed, this, [this](double r) {
    if (viewport_) viewport_->set_brush_radius(r);
  });
  connect(rw, &FemLocalRegionWidget::region_preview_changed, this,
          [this, rw](const api::RefinementRegionInfo& preview) {
            if (viewport_) {
              if (preview.shape < 3) viewport_->set_active_zone_shape(preview.shape);
              viewport_->set_preview_region(preview, preview.shape < 3);
            }
            if (snapshot_.has_facets) rw->set_live_element_count(project_.count_region_elements(preview));
          });

  connect(rw, &FemLocalRegionWidget::region_upsert_requested, this,
          [this, rw](const api::RefinementRegionInfo& r) {
            if (worker_) return;
            if (r.shape == 3 && r.points.empty()) {
              command_dock_->log_error("Paint or lasso a surface patch in the 3D view first.");
              return;
            }
            const std::uint32_t saved_id =
                (r.id != 0 && project_.update_refinement_region(r.id, r))
                    ? r.id
                    : project_.add_refinement_region(r);
            if (viewport_) {
              viewport_->set_preview_region(r, false);
              if (r.shape == 3) viewport_->commit_painted_tris_for_region(saved_id);
            }
            mark_dirty(); refresh_snapshot(); refresh_volume_tree();
            if (viewport_) viewport_->set_refinement_regions(snapshot_.refinement_regions, rw->selected_region_id());
          });
  connect(rw, &FemLocalRegionWidget::region_delete_requested, this, [this](std::uint32_t rid) {
    if (worker_) return;
    if (project_.remove_refinement_region(rid)) {
      if (viewport_) viewport_->forget_saved_region_tris(rid);
      mark_dirty(); refresh_snapshot(); refresh_volume_tree();
    }
  });
  connect(rw, &FemLocalRegionWidget::regions_clear_requested, this, [this] {
    if (worker_) return;
    project_.clear_refinement_regions();
    if (viewport_) {
      viewport_->forget_saved_region_tris(0);
      viewport_->clear_painted_selection();
    }
    mark_dirty(); refresh_snapshot(); refresh_volume_tree();
  });
  connect(rw, &FemLocalRegionWidget::active_region_changed, this, [this](std::uint32_t aid) {
    if (viewport_) {
      viewport_->set_preview_region({}, false);
      if (aid == 0) viewport_->clear_live_brush_cache();
      viewport_->set_refinement_regions(snapshot_.refinement_regions, aid);
    }
  });

  if (viewport_) {
    connect(viewport_, &ViewportWidget::pick_mode_changed, rw,
            [this, rw](int mode) {
              rw->set_active_pick_mode(mode);
              if (mode == 5 && rw->shape_combo()->currentIndex() < 3) {
                viewport_->set_active_zone_shape(rw->shape_combo()->currentIndex());
              }
            });
    connect(viewport_, &ViewportWidget::zone_commit_requested, this,
            [this, rw](const api::RefinementRegionInfo& prev) {
              if (worker_ || prev.shape >= 3) return;
              auto r = rw->current_region();
              r.id = 0;
              r.shape = prev.shape;
              r.center = prev.center;
              r.size = prev.size;
              r.axis = prev.axis;
              r.radius = prev.radius;
              project_.add_refinement_region(r);
              mark_dirty(); refresh_snapshot(); refresh_volume_tree();
              rw->reset_for_next_region();
              viewport_->set_refinement_regions(snapshot_.refinement_regions, 0);
            });
    connect(viewport_, &ViewportWidget::zone_region_updated, this,
            [this, rw](const api::RefinementRegionInfo& draft,
                       const std::set<std::uint32_t>& vols,
                       const std::set<std::uint32_t>& surfs) {
              rw->set_drawn_zone(draft, vols, surfs);
              if (snapshot_.has_facets) {
                rw->set_live_element_count(project_.count_region_elements(rw->current_region()));
              }
              if (fem_pipeline_->local_target_mode_combo()) {
                fem_pipeline_->local_target_mode_combo()->setCurrentIndex(1);
              }
            });
    connect(viewport_, &ViewportWidget::brush_size_wheel_changed, rw,
            &FemLocalRegionWidget::set_size_radius);
    connect(viewport_, &ViewportWidget::painted_region_updated, this,
            [this, rw](const std::vector<Vec3>& pts,
                       const std::set<std::uint32_t>& vols,
                       const std::set<std::uint32_t>& surfs) {
              rw->set_painted_points(pts, vols, surfs);
              if (snapshot_.has_facets && !pts.empty()) {
                rw->set_live_element_count(project_.count_region_elements(rw->current_region()));
              }
              if (!pts.empty() && fem_pipeline_->local_target_mode_combo()) {
                fem_pipeline_->local_target_mode_combo()->setCurrentIndex(1);
              }
            });
    connect(viewport_, &ViewportWidget::erase_stroke_finished, this,
            [this](const std::vector<Vec3>& epts, double eradius) {
              if (worker_ || epts.empty()) return;
              const double r2 = eradius * eradius;
              bool changed = false;
              const auto regs = snapshot_.refinement_regions;
              for (const auto& reg : regs) {
                if (reg.shape != 3 || reg.points.empty()) continue;
                std::vector<Vec3> kept;
                kept.reserve(reg.points.size());
                for (const Vec3& sp : reg.points) {
                  bool hit = false;
                  for (const Vec3& ep : epts) {
                    if (length_sq(sp - ep) <= r2) { hit = true; break; }
                  }
                  if (!hit) kept.push_back(sp);
                }
                if (kept.size() == reg.points.size()) continue;
                changed = true;
                if (kept.empty()) project_.remove_refinement_region(reg.id);
                else {
                  auto upd = reg; upd.points = std::move(kept);
                  project_.update_refinement_region(reg.id, upd);
                }
              }
              if (changed) { mark_dirty(); refresh_snapshot(); refresh_volume_tree(); }
            });
  }
}

void MainWindow::run_fem_local_refine_regions() {
  if (!fem_pipeline_ || !fem_pipeline_->local_region_widget()) return;
  auto* rw = fem_pipeline_->local_region_widget();
  const auto cur = rw->current_region();
  bool updated = false;
  if (cur.id == 0) {
    if (cur.shape != 3 || !cur.points.empty()) { project_.add_refinement_region(cur); updated = true; }
  } else {
    for (const auto& ex : snapshot_.refinement_regions) {
      if (ex.id == cur.id && !regions_equal(ex, cur)) {
        project_.update_refinement_region(cur.id, cur);
        updated = true;
        break;
      }
    }
  }
  if (updated) {
    if (viewport_) viewport_->set_preview_region({}, false);
    mark_dirty(); refresh_snapshot(); refresh_volume_tree();
  }

  std::vector<std::uint32_t> target_regs;
  if (snapshot_.pending_local_regions.empty() && cur.id != 0) target_regs.push_back(cur.id);
  if (snapshot_.pending_local_regions.empty() && target_regs.empty()) {
    command_dock_->log_error("Select a partial area in the 3D view with Paint, Lasso, or 3D Zone first.");
    return;
  }
  const api::FemAutoRefineSpec spec = fem_pipeline_->current_refine_spec();
  run_async_task("Local auto-refining partial region...",
                 [this, spec, target_regs](ProgressSink p, CancelToken c) {
                   return project_.local_auto_refine_fem(spec, {}, {}, std::move(p), std::move(c), target_regs);
                 },
                 [this](bool ok, const QString& err) {
                   if (!ok) { command_dock_->log_error("Local region refine failed: " + err); return; }
                   mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport(false);
                   command_dock_->log_info(
                       QString("FEM partial region refine completed (%1 tets).").arg(snapshot_.tet_count));
                   on_fem_verify();
                 },
                 true, true);
}

}  // namespace meshx::gui
