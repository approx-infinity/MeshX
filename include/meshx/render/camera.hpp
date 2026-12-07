// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>

#include "meshx/core/math.hpp"

namespace meshx::render {

// Simple 3D orbit camera producing column-major 4x4 float matrices for OpenGL.
class OrbitCamera {
 public:
  void fit_bbox(const BBox& box);
  void focus_point(const Vec3& pt, float radius);
  void orbit(float dx_pixels, float dy_pixels);
  void pan(float dx_pixels, float dy_pixels);
  void zoom(float wheel_steps);
  void zoom_towards(float wheel_steps, const Vec3& anchor);

  void set_standard_view(float yaw_deg, float pitch_deg);
  void set_orthographic(bool ortho) { orthographic_ = ortho; }
  bool is_orthographic() const { return orthographic_; }

  Vec3 eye_position() const;
  Vec3 target() const { return target_; }
  float distance() const { return distance_; }

  std::array<float, 16> view_matrix() const;
  std::array<float, 16> projection_matrix(float aspect) const;

 private:
  Vec3 target_{0.0, 0.0, 0.0};
  float distance_ = 20.0f;
  float yaw_rad_ = -0.785398f;   // -45 deg (Front -Y / Right +X / Top +Z)
  float pitch_rad_ = 0.523599f;  // 30 deg
  float fov_deg_ = 45.0f;
  bool orthographic_ = false;
};

}  // namespace meshx::render
