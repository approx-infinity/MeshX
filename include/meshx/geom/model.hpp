// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <BRepTools_History.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Vertex.hxx>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "meshx/core/entity_id.hpp"
#include "meshx/core/math.hpp"
#include "meshx/core/result.hpp"
#include "meshx/core/units.hpp"
#include "meshx/geom/tolerance.hpp"

namespace meshx::geom {

enum class SurfaceKind {
  Plane,
  Cylinder,
  Cone,
  Sphere,
  Torus,
  BSpline,
  Other,
};

struct VolumeInfo {
  VolumeId id;
  std::string name;
  std::string material;
  Rgb color;
  double volume = 0.0;
  BBox bbox;
  std::string source;
};

struct SurfaceInfo {
  SurfaceId id;
  VolumeId fwd_vol;
  VolumeId rev_vol;
  double area = 0.0;
  SurfaceKind kind = SurfaceKind::Other;
  BBox bbox;
  std::string bc;
};

struct CurveInfo {
  CurveId id;
  double length = 0.0;
  BBox bbox;
};

struct VertexInfo {
  VertexId id;
  Vec3 point;
};

// OCCT-first geometry model (ADR-1).
// Owns a TopoDS_Compound plus 1-based persistent IDs and metadata tables that
// survive heal/imprint operations via OCCT BRepTools_History.
class Model {
 public:
  explicit Model(LengthUnit working_unit = LengthUnit::Centimeter);

  // Replace the model shape, scaling from source_unit to working_unit if needed.
  Status set_shape(const TopoDS_Shape& shape,
                   LengthUnit source_unit = LengthUnit::Centimeter,
                   const std::string& source_name = "");

  // Update the shape after an OCCT operation (heal, fuse, cut), preserving
  // volume IDs, names, materials, and colors through BRepTools_History.
  Status apply_operation(const TopoDS_Shape& new_shape,
                         const Handle(BRepTools_History)& history);

  // Units & tolerances
  LengthUnit working_unit() const { return working_unit_; }
  LengthUnit source_unit() const { return source_unit_; }
  double unit_scale() const { return unit_scale_; }
  void set_source_unit_info(LengthUnit src) {
    source_unit_ = src;
    unit_scale_ = unit_scale_factor(source_unit_, working_unit_);
  }
  const ToleranceContext& tolerances() const { return tolerances_; }
  void set_tolerances(const ToleranceContext& tol) { tolerances_ = tol; }

  // Underlying OCCT shapes
  const TopoDS_Compound& compound() const { return compound_; }
  const TopTools_IndexedMapOfShape& solid_map() const { return solid_map_; }
  const TopTools_IndexedMapOfShape& face_map() const { return face_map_; }
  const TopTools_IndexedMapOfShape& edge_map() const { return edge_map_; }
  const TopTools_IndexedMapOfShape& vertex_map() const { return vertex_map_; }

  TopoDS_Solid solid_shape(VolumeId id) const;
  TopoDS_Face face_shape(SurfaceId id) const;
  TopoDS_Edge edge_shape(CurveId id) const;
  TopoDS_Vertex vertex_shape(VertexId id) const;

  // Entity metadata tables
  const std::vector<VolumeInfo>& volumes() const { return volumes_; }
  std::vector<VolumeInfo>& volumes_mut() { return volumes_; }
  const std::vector<SurfaceInfo>& surfaces() const { return surfaces_; }
  std::vector<SurfaceInfo>& surfaces_mut() { return surfaces_; }
  const std::vector<CurveInfo>& curves() const { return curves_; }
  const std::vector<VertexInfo>& vertices() const { return vertices_; }

  VolumeInfo* find_volume(VolumeId id);
  const VolumeInfo* find_volume(VolumeId id) const;
  SurfaceInfo* find_surface(SurfaceId id);
  const SurfaceInfo* find_surface(SurfaceId id) const;

  BBox bbox() const { return bbox_; }
  bool empty() const { return volumes_.empty(); }

  // Remove specified volumes, preserving surviving IDs and metadata.
  std::size_t remove_volumes(const std::vector<VolumeId>& ids);

 private:
  void rebuild_tables(const std::vector<VolumeInfo>& carried_volumes);

  LengthUnit working_unit_ = LengthUnit::Centimeter;
  LengthUnit source_unit_ = LengthUnit::Centimeter;
  double unit_scale_ = 1.0;
  ToleranceContext tolerances_;

  TopoDS_Compound compound_;
  TopTools_IndexedMapOfShape solid_map_;
  TopTools_IndexedMapOfShape face_map_;
  TopTools_IndexedMapOfShape edge_map_;
  TopTools_IndexedMapOfShape vertex_map_;

  std::vector<VolumeInfo> volumes_;
  std::vector<SurfaceInfo> surfaces_;
  std::vector<CurveInfo> curves_;
  std::vector<VertexInfo> vertices_;

  std::unordered_map<VolumeId, std::size_t> vol_index_;
  std::unordered_map<SurfaceId, std::size_t> surf_index_;
  std::uint32_t next_volume_id_ = 1;
  BBox bbox_;
};

}  // namespace meshx::geom
