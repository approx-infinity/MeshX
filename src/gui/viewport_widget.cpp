// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/viewport_widget.hpp"

#include <QFileDialog>
#include <QKeyEvent>
#include <QMatrix4x4>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QVector3D>
#include <QVector4D>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#include "meshx/gui/design_tokens.hpp"
#include "meshx/gui/viewport_hud.hpp"
#include "meshx/gui/viewport_overlay.hpp"

namespace meshx::gui {

ViewportWidget::ViewportWidget(QWidget* parent) : QOpenGLWidget(parent) {
  setMinimumSize(200, 180);
  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
  setAutoFillBackground(false);
  hover_timer_.start();

  hud_ = new ViewportHud(this);
  connect(hud_, &ViewportHud::clip_pos_changed, this, [this](float pos) {
    set_clip_plane(clip_axis_, pos);
  });
  connect(hud_, &ViewportHud::clip_flipped, this, &ViewportWidget::flip_clip_plane);
  connect(hud_, &ViewportHud::clip_closed, this, [this] {
    set_clip_plane(ClipAxis::None, clip_pos_);
  });
}

ViewportWidget::~ViewportWidget() {
  if (!gl_ready_ || !context() || !context()->isValid()) return;
  makeCurrent();
  if (bg_vao_) glDeleteVertexArrays(1, &bg_vao_);
  for (GLuint* b : {&tri_vbo_, &feat_edge_vbo_, &edge_vbo_, &grid_vbo_, &graveyard_vbo_, &clip_gizmo_vbo_}) {
    if (*b) glDeleteBuffers(1, b);
  }
  for (GLuint* a : {&tri_vao_, &feat_edge_vao_, &edge_vao_, &grid_vao_, &graveyard_vao_, &clip_gizmo_vao_}) {
    if (*a) glDeleteVertexArrays(1, a);
  }
  destroy_tet_slice_gl(); destroy_region_gl(); destroy_sel_edge_gl();
  doneCurrent();
}

void ViewportWidget::layout_hud() {
  if (hud_) {
    hud_->adjustSize();
    hud_->move(std::max(10, (width() - hud_->width()) / 2), 10);
  }
}

void ViewportWidget::resizeEvent(QResizeEvent* event) {
  QOpenGLWidget::resizeEvent(event);
  layout_hud();
}

void ViewportWidget::set_mesh(const api::MeshBuffer& mesh) {
  cached_mesh_ = mesh;
  mesh_bvh_ = build_mesh_bvh(cached_mesh_);
  rebuild_mesh_vertices();
  layout_hud();
  fit_view();
  update();
}

void ViewportWidget::set_scene(const api::MeshBuffer& mesh,
                               const std::vector<api::VolumeSummary>& volumes,
                               const std::vector<api::SurfaceSummary>& surfaces,
                               bool fit_camera) {
  const bool was_empty = cached_mesh_.triangles.empty();
  cached_mesh_ = mesh;
  mesh_bvh_ = build_mesh_bvh(cached_mesh_);
  vol_materials_.clear();
  vol_names_.clear();
  vol_volumes_.clear();
  for (const auto& v : volumes) {
    vol_materials_[v.id] = v.material;
    vol_names_[v.id] = v.name;
    vol_volumes_[v.id] = v.volume;
  }
  surf_bcs_.clear();
  for (const auto& s : surfaces) {
    if (!s.bc.empty()) surf_bcs_[s.id] = s.bc;
  }
  num_volumes_ = volumes.size();
  num_surfaces_ = surfaces.size();
  rebuild_mesh_vertices();
  layout_hud();
  if (fit_camera || was_empty) fit_view();
  update();
}

void ViewportWidget::update_attributes(const std::vector<api::VolumeSummary>& volumes,
                                       const std::vector<api::SurfaceSummary>& surfaces) {
  vol_materials_.clear();
  vol_names_.clear();
  vol_volumes_.clear();
  for (const auto& v : volumes) {
    vol_materials_[v.id] = v.material;
    vol_names_[v.id] = v.name;
    vol_volumes_[v.id] = v.volume;
  }
  surf_bcs_.clear();
  for (const auto& s : surfaces) {
    if (!s.bc.empty()) surf_bcs_[s.id] = s.bc;
  }
  num_volumes_ = volumes.size();
  num_surfaces_ = surfaces.size();
  recolor_mesh_vertices();
  update();
}

void ViewportWidget::rebuild_mesh_vertices() {
  ++geometry_rebuild_count_;
  // Build full geometry with empty hidden_volumes so visibility/selection/hover/color-by
  // can update in-place via recolor_mesh_vertices() without rebuilding geometry (GUI-4.1 / R1).
  auto bufs = build_scene_buffers(cached_mesh_, color_by_, vol_materials_, surf_bcs_,
                                  selected_volumes_, {}, hovered_volume_,
                                  selected_surface_);
  tri_vertex_data_ = std::move(bufs.triangles);
  tri_id_data_ = std::move(bufs.tri_ids);
  tri_quality_data_ = std::move(bufs.tri_quality);
  feat_edge_vertex_data_ = std::move(bufs.feature_edges);
  edge_vertex_data_ = std::move(bufs.open_edges);
  poor_tet_marker_verts_ = bufs.poor_tet_marker_verts;
  mesh_bbox_ = bufs.bbox;
  if (!hidden_volumes_.empty()) {
    update_scene_colors_in_place(tri_vertex_data_, tri_id_data_, tri_quality_data_,
                                 cached_mesh_.issue_volume_ids, cached_mesh_.overlap_volume_ids,
                                 color_by_, vol_materials_, surf_bcs_, selected_volumes_,
                                 hidden_volumes_, hovered_volume_, selected_surface_);
  }
  buffers_dirty_ = true; colors_dirty_ = false; grid_dirty_ = true;
  saved_region_tris_.clear(); painted_tri_indices_.clear(); saved_unpainted_rgb_.clear();
  graveyard_dirty_ = true; clip_gizmo_dirty_ = true; tet_slice_dirty_ = true; rebuild_tet_wireframe_cpu();
}

void ViewportWidget::recolor_mesh_vertices() {
  if (tri_vertex_data_.empty() || tri_id_data_.empty()) { rebuild_mesh_vertices(); return; }
  ++color_update_count_;
  update_scene_colors_in_place(tri_vertex_data_, tri_id_data_, tri_quality_data_,
                               cached_mesh_.issue_volume_ids, cached_mesh_.overlap_volume_ids,
                               color_by_, vol_materials_, surf_bcs_, selected_volumes_,
                               hidden_volumes_, hovered_volume_, selected_surface_);
  apply_multi_surface_highlight();
  colors_dirty_ = true; tet_slice_dirty_ = true; rebuild_tet_wireframe_cpu();
}

void ViewportWidget::fit_view() { camera_.fit_bbox(mesh_bbox_); update(); }

void ViewportWidget::focus_point(const Vec3& pt) {
  const float r = mesh_bbox_.empty() ? 5.0f : static_cast<float>(mesh_bbox_.diagonal() * 0.2);
  camera_.focus_point(pt, r);
  update();
}

void ViewportWidget::set_render_mode(RenderMode mode) { render_mode_ = mode; update(); emit render_mode_changed(mode); }
void ViewportWidget::set_color_by(ColorByMode mode) { color_by_ = mode; recolor_mesh_vertices(); update(); emit color_by_changed(mode); }

double ViewportWidget::active_clip_world_coord() const {
  if (mesh_bbox_.empty()) return 0.0;
  if (clip_axis_ == ClipAxis::X) return mesh_bbox_.lo.x + clip_pos_ * (mesh_bbox_.hi.x - mesh_bbox_.lo.x);
  if (clip_axis_ == ClipAxis::Y) return mesh_bbox_.lo.y + clip_pos_ * (mesh_bbox_.hi.y - mesh_bbox_.lo.y);
  if (clip_axis_ == ClipAxis::Z) return mesh_bbox_.lo.z + clip_pos_ * (mesh_bbox_.hi.z - mesh_bbox_.lo.z);
  if (clip_axis_ == ClipAxis::View) return (clip_pos_ - 0.5) * mesh_bbox_.diagonal();
  return 0.0;
}

void ViewportWidget::set_clip_plane(ClipAxis axis, float normalized_pos) {
  clip_axis_ = axis;
  clip_pos_ = std::clamp(normalized_pos, 0.0f, 1.0f);
  clip_gizmo_dirty_ = true;
  tet_slice_dirty_ = true;
  hud_->set_clip_state(static_cast<int>(axis), static_cast<int>(std::lround(clip_pos_ * 1000.0f)),
                       active_clip_world_coord());
  layout_hud();
  update();
  emit clip_axis_changed(axis);
}

void ViewportWidget::flip_clip_plane() { clip_flipped_ = !clip_flipped_; tet_slice_dirty_ = true; update(); }
void ViewportWidget::set_show_grid(bool show) { show_grid_ = show; update(); emit grid_toggled(show); }

void ViewportWidget::set_graveyard_preview(bool enabled, double margin_fraction, double thickness) {
  show_graveyard_ = enabled; graveyard_margin_ = margin_fraction; graveyard_thickness_ = thickness;
  graveyard_dirty_ = true; update();
}

void ViewportWidget::set_orthographic(bool ortho) { camera_.set_orthographic(ortho); update(); emit ortho_toggled(ortho); }
void ViewportWidget::set_measure_plane(MeasurePlane plane) {
  measure_plane_ = plane; measure_stage_ = 0; measure_hover_valid_ = false; grid_dirty_ = true;
  if (plane == MeasurePlane::XY) { camera_.fit_bbox(mesh_bbox_); camera_.set_standard_view(-90.0f, 89.9f); set_orthographic(true); }
  else if (plane == MeasurePlane::YZ) { camera_.fit_bbox(mesh_bbox_); camera_.set_standard_view(0.0f, 0.0f); set_orthographic(true); }
  else if (plane == MeasurePlane::XZ) { camera_.fit_bbox(mesh_bbox_); camera_.set_standard_view(-90.0f, 0.0f); set_orthographic(true); }
  else set_orthographic(false);
  update(); emit measure_plane_changed(plane);
}
void ViewportWidget::set_wireframe(bool enabled) { set_render_mode(enabled ? RenderMode::Wireframe : RenderMode::ShadedEdges); }
void ViewportWidget::set_xray(bool enabled) { set_render_mode(enabled ? RenderMode::XRay : RenderMode::ShadedEdges); }
void ViewportWidget::set_show_volume_edges(bool enabled) {
  show_volume_edges_ = enabled;
  rebuild_tet_wireframe_cpu();
  update(); emit volume_edges_toggled(enabled);
}
void ViewportWidget::set_show_poor_tet_markers(bool enabled) {
  show_poor_tet_markers_ = enabled; update(); emit poor_tet_markers_toggled(enabled);
}

void ViewportWidget::set_dark_theme(bool dark) {
  dark_theme_ = dark; grid_dirty_ = true;
  if (hud_) hud_->set_dark_theme(dark);
  if (left_tb_) left_tb_->set_dark_theme(dark);
  update();
}

void ViewportWidget::set_bg_preset(ViewportBgPreset preset) { bg_preset_ = preset; update(); }
void ViewportWidget::set_custom_bg_color(const QColor& col) {
  if (col.isValid()) { custom_bg_color_ = col; bg_preset_ = ViewportBgPreset::Custom; update(); }
}

void ViewportWidget::set_standard_view(float yaw_deg, float pitch_deg) { camera_.set_standard_view(yaw_deg, pitch_deg); update(); }
bool ViewportWidget::save_screenshot(const QString& png_path) { return grab().save(png_path, "PNG"); }

void ViewportWidget::initializeGL() {
  if (!context() || !context()->isValid() || !initializeOpenGLFunctions()) { gl_ready_ = false; return; }
  gl_ready_ = true;
  glGenVertexArrays(1, &bg_vao_);

  bg_shader_ = std::make_unique<QOpenGLShaderProgram>();
  bg_shader_->addShaderFromSourceCode(QOpenGLShader::Vertex, backdrop_vertex_shader());
  bg_shader_->addShaderFromSourceCode(QOpenGLShader::Fragment, backdrop_fragment_shader());
  bg_shader_->link();

  shader_ = std::make_unique<QOpenGLShaderProgram>();
  shader_->addShaderFromSourceCode(QOpenGLShader::Vertex, scene_vertex_shader());
  shader_->addShaderFromSourceCode(QOpenGLShader::Fragment, scene_fragment_shader());
  shader_->link();

  auto setup_vao = [&](GLuint& vao, GLuint& vbo) {
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    const GLsizei stride = 9 * sizeof(float);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(6 * sizeof(float)));
    glBindVertexArray(0);
  };
  setup_vao(tri_vao_, tri_vbo_);
  setup_vao(feat_edge_vao_, feat_edge_vbo_);
  setup_vao(edge_vao_, edge_vbo_);
  setup_vao(grid_vao_, grid_vbo_);
  setup_vao(graveyard_vao_, graveyard_vbo_);
  setup_vao(clip_gizmo_vao_, clip_gizmo_vbo_);
  setup_tet_slice_gl(); setup_region_gl(); setup_sel_edge_gl();
}

void ViewportWidget::upload_buffers() {
  if (buffers_dirty_) {
    buffers_dirty_ = false; colors_dirty_ = false; dirty_paint_tris_.clear();
    glBindBuffer(GL_ARRAY_BUFFER, tri_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(tri_vertex_data_.size() * sizeof(float)),
                 tri_vertex_data_.data(), GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, feat_edge_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(feat_edge_vertex_data_.size() * sizeof(float)),
                 feat_edge_vertex_data_.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, edge_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(edge_vertex_data_.size() * sizeof(float)),
                 edge_vertex_data_.data(), GL_STATIC_DRAW);
  } else if (colors_dirty_) {
    colors_dirty_ = false; dirty_paint_tris_.clear();
    glBindBuffer(GL_ARRAY_BUFFER, tri_vbo_);
    glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(tri_vertex_data_.size() * sizeof(float)),
                    tri_vertex_data_.data());
  } else {
    flush_dirty_paint_vbos();
  }
  if (grid_dirty_) {
    grid_dirty_ = false;
    const int grid_plane = (pick_mode_ == PickMode::Measure) ? static_cast<int>(measure_plane_) : 0;
    grid_vertex_data_ = build_ground_grid(mesh_bbox_, dark_theme_, grid_plane);
    glBindBuffer(GL_ARRAY_BUFFER, grid_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(grid_vertex_data_.size() * sizeof(float)),
                 grid_vertex_data_.data(), GL_STATIC_DRAW);
  }
  if (graveyard_dirty_) {
    graveyard_dirty_ = false;
    graveyard_vertex_data_ = build_graveyard_wireframe(mesh_bbox_, graveyard_margin_, graveyard_thickness_);
    glBindBuffer(GL_ARRAY_BUFFER, graveyard_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(graveyard_vertex_data_.size() * sizeof(float)),
                 graveyard_vertex_data_.data(), GL_STATIC_DRAW);
  }
  if (clip_gizmo_dirty_) {
    clip_gizmo_dirty_ = false;
    clip_gizmo_vertex_data_ = build_clip_gizmo_quad(mesh_bbox_, static_cast<int>(clip_axis_), clip_pos_);
    glBindBuffer(GL_ARRAY_BUFFER, clip_gizmo_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(clip_gizmo_vertex_data_.size() * sizeof(float)),
                 clip_gizmo_vertex_data_.data(), GL_STATIC_DRAW);
  }
  rebuild_and_upload_tet_slice();
  rebuild_and_upload_regions();
}

void ViewportWidget::resizeGL(int w, int h) { if (gl_ready_) glViewport(0, 0, w, h); }

void ViewportWidget::paintGL() {
  const bool can_gl = gl_ready_ && context() && context()->isValid();
  if (can_gl) {
    upload_buffers();
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  }

  const Tokens& tok = tokens_for(dark_theme_ ? ThemeMode::Dark : ThemeMode::Light);
  if (can_gl && bg_shader_ && bg_shader_->isLinked()) {
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    bg_shader_->bind();
    const Rgb cust{static_cast<float>(custom_bg_color_.redF()), static_cast<float>(custom_bg_color_.greenF()),
                   static_cast<float>(custom_bg_color_.blueF())};
    const auto [bg_top, bg_bot] = resolve_viewport_bg(bg_preset_, dark_theme_ ? ThemeMode::Dark : ThemeMode::Light, cust);
    bg_shader_->setUniformValue("u_bottom", QVector3D(bg_bot.r, bg_bot.g, bg_bot.b));
    bg_shader_->setUniformValue("u_top", QVector3D(bg_top.r, bg_top.g, bg_top.b));
    glBindVertexArray(bg_vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    bg_shader_->release();
    glDepthMask(GL_TRUE);
  }

  const float aspect = (height() > 0) ? (static_cast<float>(width()) / height()) : 1.0f;
  const auto proj = camera_.projection_matrix(aspect);
  const auto view = camera_.view_matrix();
  const Vec3 eye = camera_.eye_position();

  QMatrix4x4 m_proj;
  QMatrix4x4 m_view;
  for (int c = 0; c < 4; ++c) {
    for (int r = 0; r < 4; ++r) {
      m_proj(r, c) = proj[c * 4 + r];
      m_view(r, c) = view[c * 4 + r];
    }
  }

  if (can_gl && shader_ && shader_->isLinked()) {
    glEnable(GL_DEPTH_TEST);
    shader_->bind();
    shader_->setUniformValue("u_mvp", m_proj * m_view);
    shader_->setUniformValue("u_eye", QVector3D(static_cast<float>(eye.x), static_cast<float>(eye.y), static_cast<float>(eye.z)));
    const QVector3D cam_r(m_view(0, 0), m_view(0, 1), m_view(0, 2));
    const QVector3D cam_u(m_view(1, 0), m_view(1, 1), m_view(1, 2));
    const QVector3D cam_b(m_view(2, 0), m_view(2, 1), m_view(2, 2));
    shader_->setUniformValue("u_key_dir", (cam_b * 0.78f + cam_r * 0.42f + cam_u * 0.46f).normalized());
    shader_->setUniformValue("u_fill_dir", (cam_b * 0.35f - cam_r * 0.72f - cam_u * 0.30f).normalized());
    shader_->setUniformValue("u_use_override", 0);

    const bool draw_grid_or_plane = show_grid_ || (pick_mode_ == PickMode::Measure && measure_plane_ != MeasurePlane::Dist3D);
    if (draw_grid_or_plane && !grid_vertex_data_.empty()) {
      shader_->setUniformValue("u_clip_enabled", 0);
      shader_->setUniformValue("u_unlit", 1);
      shader_->setUniformValue("u_alpha", 1.0f);
      glLineWidth(1.0f);
      glBindVertexArray(grid_vao_);
      glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(grid_vertex_data_.size() / 9));
      glBindVertexArray(0);
    }

    const bool clip_on = (clip_axis_ != ClipAxis::None && !mesh_bbox_.empty());
    if (clip_on) {
      glEnable(GL_CLIP_DISTANCE0);
      const auto p = active_clip_plane();
      shader_->setUniformValue("u_clip_enabled", 1);
      shader_->setUniformValue("u_clip_plane", QVector4D(static_cast<float>(p[0]), static_cast<float>(p[1]),
                                                         static_cast<float>(p[2]), static_cast<float>(p[3])));
    } else {
      shader_->setUniformValue("u_clip_enabled", 0);
    }

    const bool vol_wire = show_volume_edges_ && !cached_mesh_.tets.empty();
    if (!tri_vertex_data_.empty()) {
      const GLsizei tri_verts = static_cast<GLsizei>(tri_vertex_data_.size() / 9);
      glBindVertexArray(tri_vao_);
      const bool wire = (render_mode_ == RenderMode::Wireframe);
      const bool xray = (render_mode_ == RenderMode::XRay) || (vol_wire && !wire);
      if (xray) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); }
      if (!(wire && vol_wire)) {
        if (render_mode_ == RenderMode::ShadedEdges && !vol_wire) { glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.5f, 1.5f); }
        glPolygonMode(GL_FRONT_AND_BACK, wire ? GL_LINE : GL_FILL);
        shader_->setUniformValue("u_alpha", render_mode_ == RenderMode::XRay ? 0.32f : (vol_wire ? 0.24f : 1.0f));
        shader_->setUniformValue("u_unlit", 0);
        glDrawArrays(GL_TRIANGLES, 0, tri_verts);
        glDisable(GL_POLYGON_OFFSET_FILL);
      }
      if (render_mode_ == RenderMode::ShadedEdges && !vol_wire) {
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
        glLineWidth(1.0f);
        shader_->setUniformValue("u_use_override", 1);
        shader_->setUniformValue("u_override_col", QVector3D(tok.mesh_edge_overlay.r, tok.mesh_edge_overlay.g, tok.mesh_edge_overlay.b));
        shader_->setUniformValue("u_alpha", 0.35f);
        glDrawArrays(GL_TRIANGLES, 0, tri_verts);
        shader_->setUniformValue("u_use_override", 0);
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);
      }
      glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
      if (xray) { glDepthMask(GL_TRUE); glDisable(GL_BLEND); }
      glBindVertexArray(0);

      if ((render_mode_ == RenderMode::ShadedEdges || vol_wire) && !feat_edge_vertex_data_.empty()) {
        glBindVertexArray(feat_edge_vao_);
        glLineWidth(1.4f);
        shader_->setUniformValue("u_use_override", 1);
        shader_->setUniformValue("u_override_col", QVector3D(tok.mesh_edge_overlay.r, tok.mesh_edge_overlay.g, tok.mesh_edge_overlay.b));
        shader_->setUniformValue("u_alpha", 0.90f);
        glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(feat_edge_vertex_data_.size() / 9));
        shader_->setUniformValue("u_use_override", 0);
        glBindVertexArray(0);
      }
    }

    const GLsizei edge_verts = static_cast<GLsizei>(edge_vertex_data_.size() / 9);
    const GLsizei draw_edge_verts = show_poor_tet_markers_
        ? edge_verts
        : std::max<GLsizei>(0, edge_verts - static_cast<GLsizei>(poor_tet_marker_verts_));
    if (draw_edge_verts > 0) {
      glBindVertexArray(edge_vao_);
      glLineWidth(3.0f);
      glDepthFunc(GL_LEQUAL);
      shader_->setUniformValue("u_alpha", 1.0f);
      shader_->setUniformValue("u_unlit", 1);
      glDrawArrays(GL_LINES, 0, draw_edge_verts);
      glDepthFunc(GL_LESS);
      glBindVertexArray(0);
    }

    if (show_graveyard_ && !graveyard_vertex_data_.empty()) {
      glBindVertexArray(graveyard_vao_);
      glLineWidth(1.8f);
      shader_->setUniformValue("u_clip_enabled", 0);
      shader_->setUniformValue("u_alpha", 1.0f);
      shader_->setUniformValue("u_unlit", 1);
      glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(graveyard_vertex_data_.size() / 9));
      glBindVertexArray(0);
    }

    if (clip_on && !clip_gizmo_vertex_data_.empty()) {
      glBindVertexArray(clip_gizmo_vao_);
      glLineWidth(2.0f);
      shader_->setUniformValue("u_clip_enabled", 0);
      shader_->setUniformValue("u_alpha", 0.9f);
      shader_->setUniformValue("u_unlit", 1);
      glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(clip_gizmo_vertex_data_.size() / 9));
      glBindVertexArray(0);
    }

    if (vol_wire) draw_tet_wireframe();
    draw_selected_edge();
    if (clip_on) {
      draw_tet_slice();
      glDisable(GL_CLIP_DISTANCE0);
    }
    draw_regions();
    shader_->release();
    glDisable(GL_DEPTH_TEST);
  }

  OverlayStats stats;
  stats.volumes = num_volumes_; stats.surfaces = num_surfaces_;
  stats.triangles = cached_mesh_.triangles.size(); stats.open_edges = cached_mesh_.open_edges.size();
  stats.orthographic = camera_.is_orthographic(); stats.dark_theme = dark_theme_;
  stats.has_box_select = box_selecting_; stats.box_select_rect = box_select_rect_;
  stats.hover_tooltip = hover_tooltip_; stats.hover_pos = hover_pos_;
  stats.world_units_per_px = (height() > 0) ? (camera_.distance() * 0.9 / height()) : 0.0;
  populate_measure_overlay(stats, proj, view, size(), mesh_bbox_,
                           pick_mode_ == PickMode::Measure,
                           static_cast<int>(measure_plane_), measure_stage_,
                           measure_p1_, measure_p2_,
                           pick_mode_ == PickMode::Measure && measure_hover_valid_,
                           measure_hover_pt_);

  QPainter painter(this);
  draw_highlighted_nodes(painter, proj, view);
  draw_region_2d_overlay(painter);
  paint_viewport_overlays(painter, size(), view, stats);
}

}  // namespace meshx::gui
