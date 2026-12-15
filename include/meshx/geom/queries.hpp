// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string_view>
#include <utility>
#include <vector>

#include "meshx/core/entity_id.hpp"
#include "meshx/core/math.hpp"
#include "meshx/geom/model.hpp"

namespace meshx::geom {

struct CurveSegment {
  CurveId curve_id;
  Vec3 a;
  Vec3 b;
};

// Topology adjacency queries
std::vector<SurfaceId> surfaces_of_volume(const Model& model, VolumeId vid);
std::vector<VolumeId> volumes_of_surface(const Model& model, SurfaceId sid);
std::vector<CurveId> curves_of_surface(const Model& model, SurfaceId sid);
std::vector<VertexId> vertices_of_curve(const Model& model, CurveId cid);
std::vector<CurveSegment> discretize_curves(const Model& model,
                                            double deflection = 0.0,
                                            std::size_t max_segments_per_curve = 64);

// Spatial queries (using OCCT BRepClass3d / BRepExtrema)
std::vector<VolumeId> classify_point(const Model& model,
                                     Vec3 point,
                                     double tol = 1e-7);
double min_volume_distance(const Model& model, VolumeId v1, VolumeId v2);
double min_surface_distance(const Model& model, SurfaceId s1, SurfaceId s2);

// Selection helpers
std::vector<VolumeId> select_volumes_by_glob(const Model& model,
                                             std::string_view pattern);
std::vector<VolumeId> select_volumes_by_regex(const Model& model,
                                              std::string_view pattern);
std::vector<VolumeId> select_volumes_in_bbox(const Model& model,
                                             const BBox& box);
std::vector<VolumeId> select_volumes_by_color(const Model& model,
                                              Rgb color,
                                              float tol = 0.05f);

}  // namespace meshx::geom
