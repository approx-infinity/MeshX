// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QAction>
#include <QActionGroup>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QProgressBar>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStringList>
#include <QTabWidget>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <QUndoStack>
#include <QVBoxLayout>

#include <array>
#include <functional>
#include <set>

#include "meshx/api/project.hpp"
#include "meshx/gui/app_state.hpp"
#include "meshx/gui/collapsible_card.hpp"
#include "meshx/gui/command_dock.hpp"
#include "meshx/gui/fem_explorer_panel.hpp"
#include "meshx/gui/fem_pipeline_panel.hpp"
#include "meshx/gui/materials_panel.hpp"
#include "meshx/gui/pipeline_state.hpp"
#include "meshx/gui/pipeline_worker.hpp"
#include "meshx/gui/project_snapshot.hpp"
#include "meshx/gui/project_tree_model.hpp"
#include "meshx/gui/properties_panel.hpp"
#include "meshx/gui/theme.hpp"
#include "meshx/gui/ui_components.hpp"
#include "meshx/gui/viewport_widget.hpp"

namespace meshx::gui {

class AgentBridge;

class MainWindow : public QMainWindow {
  Q_OBJECT
 public:
  explicit MainWindow(QWidget* parent = nullptr);
  ~MainWindow() override;

  void open_cad_file(const QString& path, const QString& source_unit = QString());
  void set_import_source_unit(const QString& unit);
  QComboBox* import_unit_combo() const { return import_unit_cb_; }
  QLabel* import_unit_label() const { return import_unit_lbl_; }
  void open_python_cad_file(const QString& path,
                            const QString& target_var = QString(),
                            const QString& source_unit = QString(),
                            bool track_recent = true);
  void run_python_cad_code(const QString& code,
                           const QString& source_unit = QString());
  void open_project_dir(const QString& dir_path);
  void save_project_dir(const QString& dir_path);
  void execute_command(const QString& raw, bool from_console = true);
  void enqueue_commands(const QStringList& commands);
  void run_from_step(StepId start_step);
  void set_workbench(WorkbenchMode mode);
  void open_in_vscode();
  WorkbenchMode workbench() const { return app_state_.workbench(); }
  QComboBox* workbench_switcher() const { return workbench_combo_; }
  QStackedWidget* explorer_stack() const { return explorer_stack_; }
  QStackedWidget* pipeline_stack() const { return pipeline_stack_; }
  QDockWidget* explorer_dock() const { return tree_dock_; }
  QDockWidget* pipeline_dock() const { return pipe_dock_; }
  QToolBar* main_toolbar() const { return main_toolbar_; }
  const std::array<CollapsibleCard*, 7>& dagmc_step_cards() const { return step_cards_; }
  FemExplorerPanel* fem_explorer() const { return fem_explorer_; }
  FemPipelinePanel* fem_pipeline() const { return fem_pipeline_; }
  QAction* act_run_dagmc() const { return act_run_; }
  QAction* act_verify_dagmc() const { return act_verify_; }
  QAction* act_export_dagmc() const { return act_export_; }
  QAction* act_fem_mesh() const { return act_fem_mesh_; }
  QAction* act_fem_verify() const { return act_fem_verify_; }
  QAction* act_fem_export() const { return act_fem_export_; }
  QAction* act_volume_edges() const { return act_vol_edges_; }
  QAction* act_poor_markers() const { return act_poor_markers_; }
  QAction* act_delete() const { return act_delete_; }
  QAction* act_undo() const { return act_undo_; }
  QAction* act_redo() const { return act_redo_; }
  bool is_busy() const { return worker_ != nullptr; }
  bool has_queued_commands() const { return !pending_commands_.isEmpty(); }
  const api::Project& project() const { return project_; }
  CommandDockWidget* command_dock() const { return command_dock_; }
  AgentBridge* agent_bridge() const { return agent_bridge_; }
  int watertight_state() const { return watertight_state_; }
  int problem_errors() const { return problem_errors_; }
  int problem_warnings() const { return problem_warnings_; }
  ViewportWidget* viewport() const { return viewport_; }
  const ProjectSnapshot& snapshot() const { return snapshot_; }
  const PipelineSettings& pipeline_settings() const { return settings_; }
  const PipelineState& pipeline_state() const { return pipeline_state_; }
  AppState* app_state() { return &app_state_; }
  ProjectTreeModel* tree_model() const { return tree_model_; }
  ProjectTreeFilterProxy* tree_proxy() const { return tree_proxy_; }
  PropertiesPanel* properties_panel() const { return props_panel_; }
  QUndoStack* undo_stack() { return &undo_stack_; }
  void push_metadata_undo(const QString& text,
                          std::function<void()> undo_fn,
                          std::function<void()> redo_fn);
  QToolButton* cwd_button() const { return cwd_btn_; }
  void update_cwd_indicator();

 signals:
  void async_task_finished(bool ok, const QString& err);

 protected:
  void closeEvent(QCloseEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dropEvent(QDropEvent* event) override;

 private:
  void setup_menus_and_toolbar();
  void setup_docks();
  void setup_import_unit_controls(QVBoxLayout* body);
  void sync_import_unit_ui();
  void setup_fem_docks(QScrollArea* dagmc_pipe_scroll);
  void setup_workbench_toolbar(QToolBar* tb, QMenu* view_menu);
  void sync_workbench_ui(WorkbenchMode mode);
  void refresh_fem_views();
  void sync_fem_snapshot();
  void sync_fem_selection();
  void sync_fem_region_snapshot();
  void wire_fem_region_controls();
  void run_fem_local_refine_regions();
  void setup_status_bar();
  void apply_theme(ThemeMode mode);
  void refresh_icons();
  void refresh_snapshot();
  void refresh_volume_tree();
  void refresh_viewport(bool fit_camera = false);
  void refresh_viewport_colors();
  void refresh_pipeline_cards();
  void rebuild_override_chips();
  void show_status_text(const QString& msg);
  void sync_selection_to_tree(const std::set<std::uint32_t>& selected);
  void sync_visibility_to_tree(const std::set<std::uint32_t>& hidden);
  void update_properties_panel(const std::set<std::uint32_t>& selected);
  void update_surface_properties(std::uint32_t surface_id);
  void update_edge_properties(std::uint32_t edge_id);
  void update_status_badges();
  void apply_tree_filter();
  void sync_widgets_from_settings();
  void mark_dirty(bool dirty = true);
  void add_recent_file(const QString& path);
  void rebuild_recent_menu();
  void reset_workspace_layout();
  void set_busy(bool busy,
                const QString& label = QString(),
                bool cancellable = false,
                bool determinate = false);
  void run_async_task(const QString& label,
                      PipelineWorker::TaskFn task,
                      std::function<void(bool, const QString&)> on_done,
                      bool cancellable = false,
                      bool determinate = false);
  void run_next_queued_command();

  void on_import();
  void on_open_project();
  void on_save_project();
  void on_save_project_as();
  void on_heal();
  void on_imprint();
  void on_facet();
  void on_verify();
  void on_verify_openmc();
  void run_openmc_verify_cmd(std::size_t particles,
                             std::size_t vol_samples,
                             const QString& python_hint,
                             const QString& raw_cmd,
                             bool from_console);
  void on_export_h5m();
  void on_export_volume_mesh();
  void on_save_recipe();
  void on_open_recipe();
  void on_export_python();
  void on_preferences();
  void on_change_working_dir();
  void on_run_all();
  void on_fem_mesh();
  void on_fem_auto_refine();
  void on_fem_local_refine();
  void on_fem_verify();
  bool try_execute_fem_command(const QString& cmd,
                               const QStringList& toks,
                               const QString& raw_cmd,
                               bool from_console);
  void on_export_exodus();
  void on_export_vtu();
  void on_export_msh();
  void on_toggle_theme();
  void wire_edit_actions();
  void on_delete_selected_volumes();
  void delete_volumes_cmd(const QStringList& toks, const QString& raw_cmd, bool from_console);
  void execute_delete_volumes(const std::vector<std::uint32_t>& ids,
                              const QString& raw_cmd,
                              bool from_console);
  void apply_post_delete_ui(const std::set<std::uint32_t>& sel,
                            const std::set<std::uint32_t>& hidden,
                            bool fit_camera);
  void setup_bg_menu(QMenu* view_menu);
  void apply_viewport_bg(ViewportBgPreset preset, const QColor& custom = {});
  void set_bgcolor_cmd(const QStringList& toks, const QString& raw_cmd, bool from_console);

  api::Project project_;
  AppState app_state_;
  QUndoStack undo_stack_;
  PipelineSettings settings_;
  PipelineState pipeline_state_;
  ProjectSnapshot snapshot_;
  std::set<std::uint32_t> issue_entities_;
  bool next_facet_is_preview_ = false;
  QString last_import_path_;
  QString current_project_dir_;
  ThemeMode theme_ = ThemeMode::Light;
  PipelineWorker* worker_ = nullptr;
  QStringList pending_commands_;
  int problem_errors_ = 0;
  int problem_warnings_ = 0;
  int watertight_state_ = -1;  // -1=unknown, 0=no, 1=yes

  ViewportWidget* viewport_ = nullptr;
  QDockWidget* tree_dock_ = nullptr;
  QDockWidget* pipe_dock_ = nullptr;
  QDockWidget* cmd_dock_ = nullptr;
  QStackedWidget* explorer_stack_ = nullptr;
  QStackedWidget* pipeline_stack_ = nullptr;
  QSplitter* right_split_ = nullptr;
  QTabWidget* explorer_tabs_ = nullptr;
  FemExplorerPanel* fem_explorer_ = nullptr;
  FemPipelinePanel* fem_pipeline_ = nullptr;
  QComboBox* workbench_combo_ = nullptr;
  QAction* act_fem_mesh_ = nullptr;
  QAction* act_fem_verify_ = nullptr;
  QAction* act_fem_export_ = nullptr;
  QAction* act_wb_dagmc_ = nullptr;
  QAction* act_wb_fem_ = nullptr;
  QTreeView* volume_tree_ = nullptr;
  ProjectTreeModel* tree_model_ = nullptr;
  ProjectTreeFilterProxy* tree_proxy_ = nullptr;
  QLineEdit* tree_filter_ = nullptr;
  MaterialsPanel* materials_panel_ = nullptr;
  PropertiesPanel* props_panel_ = nullptr;
  CommandDockWidget* command_dock_ = nullptr;
  AgentBridge* agent_bridge_ = nullptr;
  QMenu* recent_menu_ = nullptr;
  QButtonGroup* pick_group_ = nullptr;
  QToolButton* btn_pick_mouse_ = nullptr;
  QToolButton* btn_pick_vol_ = nullptr;
  QToolButton* btn_pick_surf_ = nullptr;
  QToolButton* btn_pick_edge_ = nullptr;
  QToolButton* btn_pick_meas_ = nullptr;
  QToolButton* btn_color_by_ = nullptr;
  QToolButton* btn_clip_ = nullptr;
  QActionGroup* color_by_group_ = nullptr;
  QActionGroup* bg_menu_group_ = nullptr;
  QActionGroup* clip_group_ = nullptr;
  QActionGroup* measure_plane_group_ = nullptr;

  std::array<CollapsibleCard*, 7> step_cards_{};
  SegmentedControl* facet_preset_seg_ = nullptr;
  QWidget* override_chips_box_ = nullptr;
  QVBoxLayout* override_chips_lay_ = nullptr;

  QLabel* status_msg_lbl_ = nullptr;
  QLabel* problems_lbl_ = nullptr;
  QLabel* coords_lbl_ = nullptr;
  QLabel* sel_lbl_ = nullptr;
  QLabel* tris_lbl_ = nullptr;
  Badge* watertight_badge_ = nullptr;
  QLabel* local_override_lbl_ = nullptr;
  Toast* toast_ = nullptr;
  QProgressBar* progress_bar_ = nullptr;
  QToolButton* cancel_btn_ = nullptr;
  QToolButton* cwd_btn_ = nullptr;

  // Shared menu & toolbar actions (GUI-2.4)
  QToolBar* main_toolbar_ = nullptr;
  QAction* act_import_ = nullptr;
  QAction* act_open_proj_ = nullptr;
  QAction* act_save_proj_ = nullptr;
  QAction* act_save_proj_as_ = nullptr;
  QAction* act_undo_ = nullptr;
  QAction* act_redo_ = nullptr;
  QAction* act_delete_ = nullptr;
  QAction* act_run_ = nullptr;
  QAction* act_verify_ = nullptr;
  QAction* act_export_ = nullptr;
  QAction* act_fit_ = nullptr;
  QAction* act_edges_ = nullptr;
  QAction* act_shaded_ = nullptr;
  QAction* act_wire_ = nullptr;
  QAction* act_xray_ = nullptr;
  QAction* act_vol_edges_ = nullptr;
  QAction* act_poor_markers_ = nullptr;
  QAction* act_grid_ = nullptr;
  QAction* act_ortho_ = nullptr;
  QAction* act_theme_ = nullptr;
  QAction* act_cancel_ = nullptr;

  // Pipeline parameter widgets (bound to settings_)
  QComboBox* import_unit_cb_ = nullptr;
  QLabel* import_unit_lbl_ = nullptr;
  QDoubleSpinBox* heal_tol_ = nullptr;
  QDoubleSpinBox* imprint_fuzzy_ = nullptr;
  QComboBox* overlap_policy_ = nullptr;
  QCheckBox* graveyard_cb_ = nullptr;
  QDoubleSpinBox* graveyard_margin_sb_ = nullptr;
  QDoubleSpinBox* graveyard_thick_sb_ = nullptr;
  QDoubleSpinBox* deflection_ = nullptr;
  QDoubleSpinBox* angular_deg_ = nullptr;
  QDoubleSpinBox* min_mesh_size_ = nullptr;
  QDoubleSpinBox* max_mesh_size_ = nullptr;
  QFormLayout* fac_form_ = nullptr;
  QComboBox* mesher_combo_ = nullptr;
  QComboBox* gmsh_algo2d_combo_ = nullptr;
  QComboBox* gmsh_algo3d_combo_ = nullptr;
  QSpinBox* gmsh_threads_sb_ = nullptr;
  QCheckBox* volume_tets_cb_ = nullptr;
  QSpinBox* ray_samples_ = nullptr;
  QSpinBox* openmc_particles_ = nullptr;
};

}  // namespace meshx::gui
