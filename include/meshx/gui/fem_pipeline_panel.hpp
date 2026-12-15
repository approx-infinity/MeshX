// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QWidget>

#include <array>
#include <vector>

#include "meshx/api/project.hpp"
#include "meshx/gui/collapsible_card.hpp"
#include "meshx/gui/fem_local_region_widget.hpp"
#include "meshx/gui/project_snapshot.hpp"

namespace meshx::gui {

// Right Pipeline & Quality Inspector page for WorkbenchMode::Fem (Phase F5.4).
class FemPipelinePanel : public QWidget {
  Q_OBJECT
 public:
  struct LocalTargetInput {
    QString kind = "Volume";
    std::vector<std::uint32_t> ids;
    double min_size = 0.0;
    double max_size = 0.0;
    std::size_t max_elements = 0;
  };

  explicit FemPipelinePanel(QWidget* parent = nullptr);

  api::FemMeshSpec current_mesh_spec() const;
  api::FemAutoRefineSpec current_refine_spec() const;
  LocalTargetInput local_target_input() const;
  void set_local_selection(const std::set<std::uint32_t>& vol_ids,
                           const std::set<std::uint32_t>& surf_ids,
                           const ProjectSnapshot& snap);
  void update_local_status(const ProjectSnapshot& snap);
  QComboBox* local_kind_combo() const { return local_kind_cb_; }
  QLineEdit* local_ids_edit() const { return local_ids_ed_; }
  QDoubleSpinBox* local_min_size_spin() const { return local_min_size_sb_; }
  QDoubleSpinBox* local_max_size_spin() const { return local_max_size_sb_; }
  QSpinBox* local_max_elements_spin() const { return local_max_elems_sb_; }
  QLabel* local_current_elements_label() const { return local_cur_elems_lbl_; }
  QComboBox* local_target_mode_combo() const { return local_mode_cb_; }
  FemLocalRegionWidget* local_region_widget() const { return region_widget_; }
  const std::array<CollapsibleCard*, 7>& step_cards() const { return cards_; }
  void refresh_icons(const QColor& color);
  void set_gmsh_threads(int threads);
  void set_gmsh_algorithm_2d(int algorithm);
  void set_gmsh_algorithm_3d(int algorithm);
  double heal_tolerance() const;
  std::string overlap_policy() const;
  std::string interface_mode() const;
  void set_quality_summary(const api::FemQualitySummary& summary,
                           bool has_worst,
                           Vec3 worst_centroid);
  void set_total_elements(std::size_t total_tets, std::size_t pending_local = 0);
  QLabel* current_elements_label() const { return cur_elems_lbl_; }
  QSpinBox* max_elements_spin() const { return max_elements_sb_; }
  void set_unit_status(const QString& override_unit,
                       const QString& detected_unit,
                       double scale,
                       bool has_loaded);

 signals:
  void import_requested();
  void source_unit_changed(const QString& unit);
  void heal_requested(double tol);
  void imprint_requested(const QString& overlap_policy, const QString& iface_mode);
  void sync_sets_requested();
  void mesh_requested();
  void local_target_apply_requested(const QString& target_kind,
                                    const std::vector<std::uint32_t>& entity_ids,
                                    double min_size,
                                    double max_size,
                                    std::size_t max_elements);
  void local_clear_requested();
  void local_refine_requested();
  void verify_requested();
  void export_exodus_requested();
  void export_vtu_requested();
  void export_msh_requested();
  void zoom_worst_requested(Vec3 point);
  void gmsh_threads_changed(int threads);
  void gmsh_algorithm_2d_changed(int algorithm);
  void gmsh_algorithm_3d_changed(int algorithm);

 private:
  void refresh_local_element_count();
  std::array<CollapsibleCard*, 7> cards_{};
  QComboBox* source_unit_cb_ = nullptr;
  QLabel* file_unit_lbl_ = nullptr;
  QDoubleSpinBox* heal_tol_sb_ = nullptr;
  QComboBox* overlap_cb_ = nullptr;
  QComboBox* interface_cb_ = nullptr;

  QComboBox* order_cb_ = nullptr;
  QComboBox* mesher_cb_ = nullptr;
  QComboBox* gmsh_algorithm_2d_cb_ = nullptr;
  QComboBox* gmsh_algorithm_3d_cb_ = nullptr;
  QSpinBox* gmsh_threads_sb_ = nullptr;
  QDoubleSpinBox* min_size_sb_ = nullptr;
  QDoubleSpinBox* max_size_sb_ = nullptr;
  QCheckBox* curvature_cb_ = nullptr;
  QDoubleSpinBox* gradation_sb_ = nullptr;
  QCheckBox* optimize_cb_ = nullptr;
  QSpinBox* max_elements_sb_ = nullptr;
  QLabel* cur_elems_lbl_ = nullptr;
  QComboBox* local_kind_cb_ = nullptr;
  QLineEdit* local_ids_ed_ = nullptr;
  QDoubleSpinBox* local_min_size_sb_ = nullptr;
  QDoubleSpinBox* local_max_size_sb_ = nullptr;
  QSpinBox* local_max_elems_sb_ = nullptr;
  QLabel* local_cur_elems_lbl_ = nullptr;
  QLabel* local_status_lbl_ = nullptr;
  QComboBox* local_mode_cb_ = nullptr;
  QWidget* local_ent_page_ = nullptr;
  FemLocalRegionWidget* region_widget_ = nullptr;
  QPushButton* btn_local_refine_ = nullptr;
  std::map<std::uint32_t, std::size_t> vol_tet_counts_;
  std::map<std::uint32_t, std::size_t> vol_tri_counts_;
  std::map<std::uint32_t, std::size_t> surf_tri_counts_;
  QLabel* quality_lbl_ = nullptr;
  QPushButton* btn_zoom_worst_ = nullptr;
  bool has_worst_ = false;
  Vec3 worst_pt_{};
};

}  // namespace meshx::gui
