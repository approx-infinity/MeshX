// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QWidget>

#include <cstdint>
#include <map>
#include <set>
#include <vector>

#include "meshx/api/project.hpp"
#include "meshx/gui/project_snapshot.hpp"

namespace meshx::gui {

// Visual sub-panel inside Card 7 (Local Auto-Refine) for mouse-driven partial selection
// via Paint Brush, Freeform Lasso, or interactive 3D Drag Zone with Scoped vs All filtering.
class FemLocalRegionWidget : public QWidget {
  Q_OBJECT
 public:
  explicit FemLocalRegionWidget(QWidget* parent = nullptr);

  api::RefinementRegionInfo current_region() const;
  std::uint32_t selected_region_id() const;
  void refresh_regions(const ProjectSnapshot& snap);
  void set_live_element_count(std::size_t count);
  void set_drawn_zone(const api::RefinementRegionInfo& draft,
                      const std::set<std::uint32_t>& hit_vols,
                      const std::set<std::uint32_t>& hit_surfs);
  void set_painted_points(const std::vector<Vec3>& pts,
                          const std::set<std::uint32_t>& hit_vols,
                          const std::set<std::uint32_t>& hit_surfs);
  void set_size_radius(double r);
  void set_active_pick_mode(int mode);
  void reset_for_next_region();
  void refresh_icons(const QColor& color);

  QPushButton* paint_button() const { return btn_paint_; }
  QPushButton* erase_button() const { return btn_erase_; }
  QPushButton* lasso_button() const { return btn_lasso_; }
  QPushButton* zone_button() const { return btn_zone_; }
  QComboBox* shape_combo() const { return zone_shape_cb_; }
  QComboBox* scope_mode_combo() const { return scope_cb_; }
  QLineEdit* scope_volumes_edit() const { return scope_vols_ed_; }
  QLineEdit* scope_surfaces_edit() const { return scope_surfs_ed_; }
  QDoubleSpinBox* max_size_spin() const { return max_sz_sb_; }
  QSpinBox* max_elements_spin() const { return max_elems_sb_; }
  QLabel* current_elements_label() const { return cur_elems_lbl_; }

 signals:
  void region_upsert_requested(const api::RefinementRegionInfo& region);
  void region_delete_requested(std::uint32_t region_id);
  void regions_clear_requested();
  void active_region_changed(std::uint32_t region_id);
  void region_preview_changed(const api::RefinementRegionInfo& preview);
  void pick_zone_tool_requested(int zone_shape);
  void paint_tool_requested();
  void erase_tool_requested();
  void lasso_tool_requested();
  void pick_mode_off_requested();
  void paint_clear_requested();
  void brush_radius_changed(double radius);

 private:
  void load_region_into_form(const api::RefinementRegionInfo& r);
  void update_preview_summary();
  int last_zone_shape_ = 0;

  QComboBox* reg_cb_ = nullptr;
  QPushButton* btn_paint_ = nullptr;
  QPushButton* btn_erase_ = nullptr;
  QPushButton* btn_lasso_ = nullptr;
  QPushButton* btn_zone_ = nullptr;
  QComboBox* zone_shape_cb_ = nullptr;
  QDoubleSpinBox* rad_sb_ = nullptr;
  QSlider* rad_sl_ = nullptr;
  QLabel* sel_info_lbl_ = nullptr;

  QComboBox* scope_cb_ = nullptr;
  QLineEdit* scope_vols_ed_ = nullptr;
  QLineEdit* scope_surfs_ed_ = nullptr;
  QWidget* scope_ids_w_ = nullptr;

  QDoubleSpinBox* min_sz_sb_ = nullptr;
  QDoubleSpinBox* max_sz_sb_ = nullptr;
  QSpinBox* max_elems_sb_ = nullptr;
  QLabel* cur_elems_lbl_ = nullptr;

  api::RefinementRegionInfo draft_;
  std::vector<api::RefinementRegionInfo> cached_regions_;
  std::map<std::uint32_t, std::size_t> cached_counts_;
};

}  // namespace meshx::gui
