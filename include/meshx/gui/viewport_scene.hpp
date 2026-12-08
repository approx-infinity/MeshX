// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "meshx/api/project.hpp"
#include "meshx/core/bvh.hpp"

namespace meshx::gui {

// Extended color-by modes (GUI-4.4 / R4, R5).
enum class ColorByMode {
  Volume = 0,
  Material = 1,
  Status = 2,
  BoundaryCondition = 3,
  CadColor = 4,
  QualityHeatmap = 5,
  ElementBlock = 6,
  FemQuality = 7,
};

struct TetSliceBuffers {
  std::vector<float> tris;   // 9 floats/vert: pos(3) + normal(3) + rgb(3)
  std::vector<float> edges;  // 9 floats/vert: pos(3) + normal(3) + rgb(3)
};

struct ViewportVertexBuffers {
  // Interleaved per-vertex geometry: pos(3) + normal(3) + rgb(3) + ids(vol_id, surf_id) = 11 floats.
  // Also supports legacy 9-float access via triangles (9 floats) for line buffers.
  std::vector<float> triangles;      // 9 floats/vert: pos(3) + normal(3) + rgb(3)
  std::vector<float> tri_ids;        // 2 floats/vert: vol_id, surf_id (for state-table shader)
  std::vector<float> tri_quality;    // 1 float/tri: normalized aspect-ratio heat [0..1]
  std::vector<float> feature_edges;  // 9 floats/vert: surface boundary + sharp dihedral edges (GUI-4.3)
  std::vector<float> open_edges;     // 9 floats/vert: red open edges + diagnostic issue crosshairs
  std::size_t poor_tet_marker_verts = 0;  // trailing vertices in open_edges belonging to kind==3 poor-tet markers
  BBox bbox;
};

struct PickResult {
  std::uint32_t volume_id = 0;
  std::uint32_t surface_id = 0;
  std::uint32_t triangle_index = 0;
  Vec3 hit_point;
  bool hit = false;
};

// GLSL 3.30 Core shader sources for the studio gradient backdrop and 3D scene.
const char* backdrop_vertex_shader();
const char* backdrop_fragment_shader();
const char* scene_vertex_shader();
const char* scene_fragment_shader();

// Builds flat interleaved triangle + feature-edge + open-edge vertex buffers.
// Geometry (triangles, tri_ids, feature_edges, open_edges) only needs to be built
// when the mesh changes (GUI-4.1 / R1).
ViewportVertexBuffers build_scene_buffers(
    const api::MeshBuffer& mesh,
    ColorByMode color_by,
    const std::map<std::uint32_t, std::string>& vol_materials,
    const std::map<std::uint32_t, std::string>& surf_bcs,
    const std::set<std::uint32_t>& selected_volumes = {},
    const std::set<std::uint32_t>& hidden_volumes = {},
    std::uint32_t hovered_volume = 0,
    std::uint32_t selected_surface = 0,
    double dihedral_deg = 30.0);

// Recomputes ONLY per-vertex RGB values in an existing triangle buffer in-place
// without reallocating or touching positions, normals, or feature edges (GUI-4.1 / R1).
void update_scene_colors_in_place(
    std::vector<float>& triangles,
    const std::vector<float>& tri_ids,
    const std::vector<float>& tri_quality,
    const std::set<std::uint32_t>& issue_volumes,
    const std::set<std::uint32_t>& overlap_volumes,
    ColorByMode color_by,
    const std::map<std::uint32_t, std::string>& vol_materials,
    const std::map<std::uint32_t, std::string>& surf_bcs,
    const std::set<std::uint32_t>& selected_volumes,
    const std::set<std::uint32_t>& hidden_volumes,
    std::uint32_t hovered_volume,
    std::uint32_t selected_surface);

// Builds slice triangles + interior tet edges for a tetrahedral mesh intersected by clip_plane.
TetSliceBuffers build_tet_slice_buffers(const api::MeshBuffer& mesh,
                                          const std::array<double, 4>& clip_plane,
                                          bool color_by_quality,
                                          const std::set<std::uint32_t>& hidden_volumes);

// Builds deduplicated 3D tetrahedral mesh edges (9 floats/vert: pos+normal+rgb) for visible volumes.
std::vector<float> build_tet_wireframe_edges(const api::MeshBuffer& mesh,
                                             const std::set<std::uint32_t>& hidden_volumes);

// Builds a subtle reference grid centered on the model (plane_mode: 0=bottom XY, 1=XY, 2=YZ, 3=XZ).
std::vector<float> build_ground_grid(const BBox& bbox, bool dark_theme, int plane_mode = 0);

// Builds inner + outer wireframe boxes previewing the DAGMC graveyard shell.
std::vector<float> build_graveyard_wireframe(const BBox& bbox,
                                             double margin_fraction,
                                             double thickness);

// Builds a translucent quad on the active section/clipping plane (GUI-4.6).
std::vector<float> build_clip_gizmo_quad(const BBox& bbox,
                                         int axis,
                                         float normalized_pos);

// Builds a BVH over all mesh triangles for O(log N) ray picking on 1M+ triangle models (GUI-4.2).
Bvh build_mesh_bvh(const api::MeshBuffer& mesh);

// Exact Möller-Trumbore ray-triangle picking (uses optional prebuilt BVH if provided).
PickResult pick_mesh_ray(const api::MeshBuffer& mesh,
                         const Vec3& ray_origin,
                         const Vec3& ray_dir,
                         const std::set<std::uint32_t>& hidden_volumes,
                         bool clip_enabled,
                         const std::array<double, 4>& clip_plane,
                         const Bvh* bvh = nullptr);

// Projects and snaps a point onto the active 2D working plane (1=XY, 2=YZ, 3=XZ)
// through the model center, snapping to center origin/axes and P1 H/V constraints.
int snap_measure_plane_point(const BBox& bbox,
                             int plane_mode,
                             double world_tol,
                             bool has_p1,
                             const Vec3& p1,
                             bool ortho_lock,
                             Vec3& pt);

}  // namespace meshx::gui
