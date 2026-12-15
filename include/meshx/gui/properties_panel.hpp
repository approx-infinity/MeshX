// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QWidget>

#include <cstdint>
#include <map>
#include <vector>

#include "meshx/api/project.hpp"
#include "meshx/gui/app_state.hpp"
#include "meshx/gui/project_snapshot.hpp"

namespace meshx::gui {

// Stacked Context Inspector (GUI-3.5 / L4, L8, I7):
// Page 0: Project / FEM Summary (no selection)
// Page 1: Single Volume (editable name, material combo + 27-char DAGMC validation, sizing override)
// Page 2: Multi-Volume (count, total volume, bulk material combo, bulk sizing override)
// Page 3: Surface (ID, area, BC/sideset combo, Fwd/Rev volume jump links, sizing override)
class PropertiesPanel : public QWidget {
  Q_OBJECT
 public:
  explicit PropertiesPanel(QWidget* parent = nullptr);
  QSize sizeHint() const override { return QSize(270, 305); }
  QSize minimumSizeHint() const override { return QSize(215, 140); }

  void set_workbench(WorkbenchMode mode);
  WorkbenchMode workbench() const { return mode_; }
  void set_project_summary(const ProjectSnapshot& snap);
  void set_known_materials(const QStringList& materials);
  void set_selection(const std::vector<api::VolumeSummary>& selected_volumes,
                     std::size_t adjacent_surfaces,
                     const std::map<std::uint32_t, api::MeshSizeOverride>& overrides = {});
  void set_surface_selection(
      const api::SurfaceSummary& surf,
      const std::map<std::uint32_t, api::MeshSizeOverride>& surf_overrides = {});
  void set_edge_selection(
      std::uint32_t edge_id,
      const api::CurveSummary* curve,
      const std::map<std::uint32_t, api::MeshSizeOverride>& curve_overrides = {});

  int current_page_index() const { return stack_ ? stack_->currentIndex() : 0; }
  QString title_text() const { return title_lbl_ ? title_lbl_->text() : QString(); }
  QString summary_units_text() const {
    return sum_units_lbl_ ? sum_units_lbl_->text() : QString();
  }
  QString surface_bc_text() const {
    if (mode_ == WorkbenchMode::Fem) {
      return sf_fem_bc_lbl_ ? sf_fem_bc_lbl_->text() : QString();
    }
    return sf_bc_combo_ ? sf_bc_combo_->currentText() : QString();
  }

 signals:
  void volume_rename_requested(std::uint32_t volume_id, const QString& new_name);
  void material_assign_requested(const std::vector<std::uint32_t>& volume_ids,
                                 const QString& material);
  void surface_bc_assign_requested(std::uint32_t surface_id, const QString& bc);
  void jump_to_volume_requested(std::uint32_t volume_id);
  void local_mesh_size_requested(const std::vector<std::uint32_t>& volume_ids,
                                 double min_size,
                                 double max_size);
  void surface_mesh_size_requested(std::uint32_t surface_id,
                                   double min_size,
                                   double max_size);
  void curve_mesh_size_requested(std::uint32_t curve_id,
                                 double min_size,
                                 double max_size);

 private:
  void setup_edge_page();
  WorkbenchMode mode_ = WorkbenchMode::Dagmc;
  ProjectSnapshot last_snap_;

  QStackedWidget* stack_ = nullptr;
  QLabel* title_lbl_ = nullptr;

  // Page 0: Project / FEM Summary
  QLabel* sum_units_lbl_ = nullptr;
  QLabel* sum_row3_key_ = nullptr;
  QLabel* sum_row4_key_ = nullptr;
  QLabel* sum_row5_key_ = nullptr;
  QLabel* sum_vols_lbl_ = nullptr;
  QLabel* sum_surfs_lbl_ = nullptr;
  QLabel* sum_tris_lbl_ = nullptr;
  QLabel* sum_unassigned_lbl_ = nullptr;
  QLabel* sum_overrides_lbl_ = nullptr;

  // Page 1: Single Volume
  QLabel* v1_dagmc_tag_key_ = nullptr;
  QLabel* v1_mesh_key_ = nullptr;
  QLabel* v1_id_lbl_ = nullptr;
  QLineEdit* v1_name_edit_ = nullptr;
  QComboBox* v1_mat_combo_ = nullptr;
  QLabel* v1_mat_valid_ = nullptr;
  QLabel* v1_vol_lbl_ = nullptr;
  QLabel* v1_bbox_lbl_ = nullptr;
  QLabel* v1_surfs_lbl_ = nullptr;
  QDoubleSpinBox* v1_min_sb_ = nullptr;
  QDoubleSpinBox* v1_max_sb_ = nullptr;

  // Page 2: Multi-Volume
  QLabel* vm_mesh_key_ = nullptr;
  QLabel* vm_count_lbl_ = nullptr;
  QLabel* vm_vol_lbl_ = nullptr;
  QLabel* vm_surfs_lbl_ = nullptr;
  QComboBox* vm_mat_combo_ = nullptr;
  QDoubleSpinBox* vm_min_sb_ = nullptr;
  QDoubleSpinBox* vm_max_sb_ = nullptr;

  // Page 3: Surface
  QLabel* sf_bc_key_ = nullptr;
  QLabel* sf_mesh_key_ = nullptr;
  QLabel* sf_id_lbl_ = nullptr;
  QLabel* sf_area_lbl_ = nullptr;
  QComboBox* sf_bc_combo_ = nullptr;
  QLabel* sf_fem_bc_lbl_ = nullptr;
  QPushButton* sf_fwd_btn_ = nullptr;
  QPushButton* sf_rev_btn_ = nullptr;
  QDoubleSpinBox* sf_min_sb_ = nullptr;
  QDoubleSpinBox* sf_max_sb_ = nullptr;

  // Page 4: Edge / Curve
  QLabel* ed_id_lbl_ = nullptr;
  QLabel* ed_len_lbl_ = nullptr;
  QDoubleSpinBox* ed_min_sb_ = nullptr;
  QDoubleSpinBox* ed_max_sb_ = nullptr;

  std::vector<std::uint32_t> current_ids_;
  std::uint32_t current_surface_id_ = 0;
  std::uint32_t current_edge_id_ = 0;
  std::uint32_t current_fwd_vol_ = 0;
  std::uint32_t current_rev_vol_ = 0;
};

}  // namespace meshx::gui
