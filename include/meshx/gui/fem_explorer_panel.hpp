// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTreeWidget>
#include <QWidget>

#include <cstdint>
#include <set>

#include "meshx/gui/project_snapshot.hpp"

namespace meshx::gui {

// Left 2-column (Name | Id) Model Tree Explorer for WorkbenchMode::Fem:
//   - Current View combo box (Full Tree, Blocks, Boundary Conditions, Materials, Side Sets, Node Sets, Mesh Sizing)
//   - Top-level branches (Blocks at top): Blocks, Boundary Conditions, Materials, Side Sets, Node Sets, Mesh Sizing
//   - Compact bottom editor drawer (Block, Sets, Sizing)
class FemExplorerPanel : public QWidget {
  Q_OBJECT
 public:
  enum class NodeKind {
    Category = 0,
    Volume = 1,
    Surface = 2,
    Sideset = 3,
    Nodeset = 4,
    Field = 5,
    Material = 6
  };

  explicit FemExplorerPanel(QWidget* parent = nullptr);

  void refresh(const ProjectSnapshot& snap,
               const std::set<std::uint32_t>& hidden_volumes);
  void sync_selection(const std::set<std::uint32_t>& vol_ids, std::uint32_t surf_id);

  QComboBox* view_mode_combo() const { return view_mode_cb_; }
  QTreeWidget* model_tree() const { return model_tree_; }
  QTreeWidgetItem* blocks_root() const { return blocks_root_; }
  QTreeWidgetItem* materials_root() const { return materials_root_; }
  QTreeWidgetItem* sidesets_root() const { return sidesets_root_; }
  QTreeWidgetItem* nodesets_root() const { return nodesets_root_; }
  QTreeWidgetItem* fields_root() const { return fields_root_; }
  QTabWidget* editor_tabs() const { return editor_tabs_; }

 signals:
  void volumes_selected(const std::set<std::uint32_t>& vol_ids);
  void surface_selected(std::uint32_t surf_id);
  void sideset_selected(std::uint32_t sideset_id);
  void nodeset_selected(std::uint32_t nodeset_id);
  void volume_visibility_toggled(std::uint32_t vol_id, bool visible);
  void command_requested(const QString& cmd);
  void block_assign_requested(std::uint32_t block_id, const QString& block_name);
  void sideset_from_surfaces_requested(const QString& name, const QString& bc_type = QString());
  void sideset_from_plane_requested(int axis,
                                    double offset,
                                    const QString& name,
                                    const QString& bc_type = QString());
  void nodeset_from_surfaces_requested(const QString& name);
  void clear_fem_sets_requested();
  void sizing_field_requested(const QString& target_kind,
                              std::uint32_t entity_id,
                              double min_size,
                              double max_size,
                              std::size_t max_elements = 0);
  void local_refine_requested();
  void clear_sizing_fields_requested();

 private:
  void apply_filter();
  void show_context_menu(const QPoint& pos);
  void on_tree_selection_changed();

  QComboBox* view_mode_cb_ = nullptr;
  QLineEdit* filter_ed_ = nullptr;
  QTreeWidget* model_tree_ = nullptr;
  QTreeWidgetItem* blocks_root_ = nullptr;
  QTreeWidgetItem* materials_root_ = nullptr;
  QTreeWidgetItem* sidesets_root_ = nullptr;
  QTreeWidgetItem* nodesets_root_ = nullptr;
  QTreeWidgetItem* fields_root_ = nullptr;

  QTabWidget* editor_tabs_ = nullptr;
  QSpinBox* block_id_sb_ = nullptr;
  QLineEdit* block_name_ed_ = nullptr;

  QLineEdit* ss_name_ed_ = nullptr;
  QComboBox* plane_axis_cb_ = nullptr;
  QDoubleSpinBox* plane_off_sb_ = nullptr;

  QComboBox* field_kind_cb_ = nullptr;
  QSpinBox* field_id_sb_ = nullptr;
  QDoubleSpinBox* field_min_sb_ = nullptr;
  QDoubleSpinBox* field_max_sb_ = nullptr;
  QSpinBox* field_max_elems_sb_ = nullptr;

  bool syncing_ = false;
};

}  // namespace meshx::gui
