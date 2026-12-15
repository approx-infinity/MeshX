// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QElapsedTimer>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>
#include <QPoint>
#include <QRect>
#include <QString>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "meshx/api/project.hpp"
#include "meshx/core/bvh.hpp"
#include "meshx/gui/design_tokens.hpp"
#include "meshx/gui/viewport_scene.hpp"
#include "meshx/render/camera.hpp"

namespace meshx::gui {

class ViewportHud;
class ViewportLeftToolbar;

enum class RenderMode {
  ShadedEdges = 0,
  Shaded = 1,
  Wireframe = 2,
  XRay = 3,
};

enum class ClipAxis {
  None = 0,
  X = 1,
  Y = 2,
  Z = 3,
  View = 4,
};

enum class PickMode {
  Volume = 0,
  Surface = 1,
  Measure = 2,
  PaintRegion = 3,
  LassoRegion = 4,
  PlaceZone = 5,
  EraseRegion = 6,
  Edge = 7,
};

inline bool is_region_pick_mode(PickMode m) {
  return m == PickMode::PaintRegion || m == PickMode::LassoRegion ||
         m == PickMode::PlaceZone || m == PickMode::EraseRegion;
}

enum class MeasurePlane {
  Dist3D = 0,
  XY = 1,
  YZ = 2,
  XZ = 3,
};

class ViewportWidget : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
  Q_OBJECT
 public:
  explicit ViewportWidget(QWidget* parent = nullptr);
  ~ViewportWidget() override;

  void set_mesh(const api::MeshBuffer& mesh);
  void set_scene(const api::MeshBuffer& mesh,
                 const std::vector<api::VolumeSummary>& volumes,
                 const std::vector<api::SurfaceSummary>& surfaces,
                 bool fit_camera = false);
  void update_attributes(const std::vector<api::VolumeSummary>& volumes,
                         const std::vector<api::SurfaceSummary>& surfaces);
  Vec3 camera_target() const { return camera_.target(); }
  float camera_distance() const { return camera_.distance(); }
  std::size_t geometry_rebuild_count() const { return geometry_rebuild_count_; }
  std::size_t color_update_count() const { return color_update_count_; }

  void fit_view();
  void focus_point(const Vec3& pt);
  void set_render_mode(RenderMode mode);
  void set_color_by(ColorByMode mode);
  void set_clip_plane(ClipAxis axis, float normalized_pos);
  void flip_clip_plane();
  ClipAxis clip_axis() const { return clip_axis_; }
  float clip_position() const { return clip_pos_; }
  void set_show_grid(bool show);
  void set_graveyard_preview(bool enabled, double margin_fraction = 0.20, double thickness = 5.0);
  void set_orthographic(bool ortho);
  void set_wireframe(bool enabled);
  void set_xray(bool enabled);
  void set_show_volume_edges(bool enabled);
  bool show_volume_edges() const { return show_volume_edges_; }
  void set_show_poor_tet_markers(bool enabled);
  bool show_poor_tet_markers() const { return show_poor_tet_markers_; }
  std::size_t poor_tet_marker_vertex_count() const { return poor_tet_marker_verts_; }
  std::size_t volume_edge_vertex_count() const { return tet_wire_data_.size() / 9; }
  void set_dark_theme(bool dark);
  void set_bg_preset(ViewportBgPreset preset);
  ViewportBgPreset bg_preset() const { return bg_preset_; }
  void set_custom_bg_color(const QColor& col);
  QColor custom_bg_color() const { return custom_bg_color_; }
  void set_standard_view(float yaw_deg, float pitch_deg);
  bool save_screenshot(const QString& png_path);

  void set_selected_volumes(const std::set<std::uint32_t>& vols);
  void set_selected_surface(std::uint32_t surf_id);
  void set_selected_surfaces(const std::set<std::uint32_t>& surf_ids);
  void set_selected_edge(std::uint32_t edge_id);
  std::uint32_t selected_edge() const { return selected_edge_; }
  void set_highlighted_nodeset(const std::vector<std::uint32_t>& node_indices,
                               const std::set<std::uint32_t>& surface_ids = {});
  const std::set<std::uint32_t>& selected_surfaces() const { return selected_surfaces_; }
  std::size_t highlighted_node_count() const { return highlighted_node_points_.size(); }
  void set_hidden_volumes(const std::set<std::uint32_t>& vols);
  void set_pick_mode(PickMode mode);
  void set_measure_plane(MeasurePlane plane);
  MeasurePlane measure_plane() const { return measure_plane_; }
  void clear_measurement();
  const std::set<std::uint32_t>& selected_volumes() const { return selected_volumes_; }
  const std::set<std::uint32_t>& hidden_volumes() const { return hidden_volumes_; }
  void hide_selected();
  void isolate_selected();
  void show_all_volumes();
  void zoom_to_selection();
  void set_refinement_regions(const std::vector<api::RefinementRegionInfo>& regions,
                              std::uint32_t active_region_id = 0);
  void set_preview_region(const api::RefinementRegionInfo& region, bool enabled);
  void set_active_zone_shape(int shape);
  int active_zone_shape() const { return active_zone_shape_; }
  void set_brush_radius(double radius);
  double brush_radius() const { return brush_radius_; }
  std::size_t painted_triangle_count() const { return painted_tri_indices_.size(); }
  std::size_t saved_region_triangle_count(std::uint32_t region_id) const;
  void clear_painted_selection();
  void clear_live_brush_cache();
  void commit_painted_tris_for_region(std::uint32_t region_id);
  void forget_saved_region_tris(std::uint32_t region_id);

 signals:
  void selection_changed(const std::set<std::uint32_t>& selected_volumes);
  void surface_selected(std::uint32_t surface_id);
  void edge_selected(std::uint32_t edge_id);
  void visibility_changed(const std::set<std::uint32_t>& hidden_volumes);
  void assign_material_requested(const std::set<std::uint32_t>& volume_ids);
  void delete_selected_requested();
  void zone_region_updated(const api::RefinementRegionInfo& region,
                           const std::set<std::uint32_t>& hit_vols,
                           const std::set<std::uint32_t>& hit_surfs);
  void zone_commit_requested(const api::RefinementRegionInfo& region);
  void brush_size_wheel_changed(double new_radius);
  void painted_region_updated(const std::vector<Vec3>& points,
                              const std::set<std::uint32_t>& hit_vols,
                              const std::set<std::uint32_t>& hit_surfs);
  void erase_stroke_finished(const std::vector<Vec3>& points, double radius);
  void cursor_world_moved(bool valid, Vec3 pos);
  void pick_mode_changed(int mode);
  void render_mode_changed(RenderMode mode);
  void color_by_changed(ColorByMode mode);
  void clip_axis_changed(ClipAxis axis);
  void volume_edges_toggled(bool show);
  void poor_tet_markers_toggled(bool show);
  void grid_toggled(bool show);
  void ortho_toggled(bool ortho);
  void measure_plane_changed(MeasurePlane plane);

 protected:
  void initializeGL() override;
  void resizeGL(int w, int h) override;
  void paintGL() override;
  void resizeEvent(QResizeEvent* event) override;

  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;

 private:
  void rebuild_mesh_vertices();
  void recolor_mesh_vertices();
  void setup_tet_slice_gl();
  void destroy_tet_slice_gl();
  void rebuild_and_upload_tet_slice();
  void draw_tet_slice();
  void setup_sel_edge_gl();
  void destroy_sel_edge_gl();
  void rebuild_sel_edge_buffer();
  void draw_selected_edge();
  std::uint32_t pick_edge_at(const QPoint& pos) const;
  void rebuild_tet_wireframe_cpu();
  void draw_tet_wireframe();
  void setup_region_gl();
  void destroy_region_gl();
  void rebuild_and_upload_regions();
  void flush_dirty_paint_vbos();
  void draw_regions();
  void apply_region_paint_highlight();
  void recolor_surface_only();
  void emit_painted_region_summary();
  void paint_brush_stroke(const QPoint& from_pos, const QPoint& to_pos, bool erase);
  void apply_lasso_polygon(bool erase);
  void update_zone_drag(const QPoint& pos);
  bool handle_region_wheel(QWheelEvent* event);
  bool handle_region_mouse_press(QMouseEvent* event);
  bool handle_region_mouse_move(QMouseEvent* event);
  bool handle_region_mouse_release(QMouseEvent* event);
  void draw_region_2d_overlay(class QPainter& p);
  void apply_multi_surface_highlight();
  void draw_highlighted_nodes(class QPainter& p,
                              const std::array<float, 16>& proj,
                              const std::array<float, 16>& view);
  void upload_buffers();
  void layout_hud();
  bool screen_ray(const QPoint& pos, Vec3& origin, Vec3& dir) const;
  PickResult pick_at(const QPoint& pos) const;
  bool pick_measure_point(const QPoint& pos, bool ortho_lock, Vec3& out_pt) const;
  std::array<double, 4> active_clip_plane() const;
  double active_clip_world_coord() const;
  bool hit_test_clip_gizmo(const QPoint& pos) const;
  void drag_clip_plane(const QPoint& from, const QPoint& to);
  void show_context_menu(const QPoint& global_pos);

  render::OrbitCamera camera_;
  api::MeshBuffer cached_mesh_;
  Bvh mesh_bvh_;
  std::map<std::uint32_t, std::string> vol_materials_;
  std::map<std::uint32_t, std::string> vol_names_;
  std::map<std::uint32_t, double> vol_volumes_;
  std::map<std::uint32_t, std::string> surf_bcs_;
  std::size_t num_volumes_ = 0;
  std::size_t num_surfaces_ = 0;
  BBox mesh_bbox_;

  std::vector<float> tri_vertex_data_;
  std::vector<float> tri_id_data_;
  std::vector<float> tri_quality_data_;
  std::vector<float> feat_edge_vertex_data_;
  std::vector<float> edge_vertex_data_;
  std::vector<float> grid_vertex_data_;
  std::vector<float> graveyard_vertex_data_;
  std::vector<float> clip_gizmo_vertex_data_;
  std::vector<float> tet_slice_tri_data_;
  std::vector<float> tet_slice_edge_data_;
  std::vector<float> tet_wire_data_;
  std::size_t geometry_rebuild_count_ = 0;
  std::size_t color_update_count_ = 0;
  bool buffers_dirty_ = false;
  bool colors_dirty_ = false;
  bool grid_dirty_ = true;
  bool graveyard_dirty_ = false;
  bool clip_gizmo_dirty_ = false;
  bool tet_slice_dirty_ = false;
  bool tet_wire_dirty_ = false;
  bool show_volume_edges_ = false;
  bool show_poor_tet_markers_ = true;
  std::size_t poor_tet_marker_verts_ = 0;
  bool show_graveyard_ = false;
  double graveyard_margin_ = 0.20;
  double graveyard_thickness_ = 5.0;

  RenderMode render_mode_ = RenderMode::ShadedEdges;
  ColorByMode color_by_ = ColorByMode::Volume;
  ClipAxis clip_axis_ = ClipAxis::None;
  float clip_pos_ = 0.5f;
  float clip_drag_start_pos_ = 0.5f;
  bool clip_flipped_ = false;
  bool clip_dragging_ = false;
  bool show_grid_ = false;
  bool dark_theme_ = false;
  bool gl_ready_ = false;
  ViewportBgPreset bg_preset_ = ViewportBgPreset::Auto;
  QColor custom_bg_color_{52, 64, 90};
  QPoint press_mouse_;
  QPoint last_mouse_;
  bool mouse_dragged_ = false;
  bool box_selecting_ = false;
  QRect box_select_rect_;
  QElapsedTimer hover_timer_;
  QString hover_tooltip_;
  QPoint hover_pos_;
  std::set<std::uint32_t> selected_volumes_;
  std::set<std::uint32_t> hidden_volumes_;
  std::uint32_t hovered_volume_ = 0;
  std::uint32_t selected_surface_ = 0;
  std::set<std::uint32_t> selected_surfaces_;
  std::uint32_t selected_edge_ = 0;
  std::vector<Vec3> highlighted_node_points_;
  PickMode pick_mode_ = PickMode::Volume;
  MeasurePlane measure_plane_ = MeasurePlane::Dist3D;
  int measure_stage_ = 0;
  Vec3 measure_p1_;
  Vec3 measure_p2_;
  bool measure_hover_valid_ = false;
  Vec3 measure_hover_pt_;

  ViewportHud* hud_ = nullptr;
  ViewportLeftToolbar* left_tb_ = nullptr;

  GLuint bg_vao_ = 0;
  GLuint tri_vao_ = 0;
  GLuint tri_vbo_ = 0;
  GLuint feat_edge_vao_ = 0;
  GLuint feat_edge_vbo_ = 0;
  GLuint edge_vao_ = 0;
  GLuint edge_vbo_ = 0;
  GLuint grid_vao_ = 0;
  GLuint grid_vbo_ = 0;
  GLuint graveyard_vao_ = 0;
  GLuint graveyard_vbo_ = 0;
  GLuint clip_gizmo_vao_ = 0;
  GLuint clip_gizmo_vbo_ = 0;
  GLuint tet_slice_tri_vao_ = 0;
  GLuint tet_slice_tri_vbo_ = 0;
  GLuint tet_slice_edge_vao_ = 0;
  GLuint tet_slice_edge_vbo_ = 0;
  GLuint tet_wire_vao_ = 0;
  GLuint tet_wire_vbo_ = 0;
  std::vector<float> sel_edge_vertex_data_;
  bool sel_edge_dirty_ = false;
  GLuint sel_edge_vao_ = 0;
  GLuint sel_edge_vbo_ = 0;
  std::vector<api::RefinementRegionInfo> refinement_regions_;
  std::uint32_t active_region_id_ = 0;
  api::RefinementRegionInfo preview_region_;
  bool has_preview_region_ = false;
  int active_zone_shape_ = 0;
  bool zone_dragging_ = false;
  Vec3 zone_anchor_{};
  std::vector<float> region_wire_data_;
  bool region_wire_dirty_ = false;
  GLuint region_wire_vao_ = 0;
  GLuint region_wire_vbo_ = 0;
  double brush_radius_ = 1.5;
  bool paint_dragging_ = false;
  bool brush_hover_valid_ = false;
  Vec3 brush_hover_pt_{};
  QPoint last_paint_pos_;
  bool has_paint_hit_ = false;
  Vec3 last_paint_hit_{};
  bool lasso_dragging_ = false;
  std::vector<QPointF> lasso_points_;
  std::set<std::size_t> painted_tri_indices_;
  std::map<std::uint32_t, std::set<std::size_t>> saved_region_tris_;
  std::vector<std::size_t> dirty_paint_tris_;
  std::vector<std::uint32_t> bvh_scratch_;
  std::vector<Vec3> erase_stroke_pts_;
  std::unordered_map<std::size_t, std::array<float, 9>> saved_unpainted_rgb_;
  std::unique_ptr<QOpenGLShaderProgram> bg_shader_;
  std::unique_ptr<QOpenGLShaderProgram> shader_;
};

}  // namespace meshx::gui
