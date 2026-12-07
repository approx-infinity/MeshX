// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/geom/model.hpp"

#include <BRepAdaptor_Surface.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepGProp.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <GeomAbs_SurfaceType.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include <cmath>
#include <unordered_set>

namespace meshx::geom {
namespace {

BBox shape_bbox(const TopoDS_Shape& shape) {
  Bnd_Box bnd;
  BRepBndLib::Add(shape, bnd);
  if (bnd.IsVoid()) {
    return BBox{};
  }
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  bnd.Get(x0, y0, z0, x1, y1, z1);
  BBox out;
  out.expand({x0, y0, z0});
  out.expand({x1, y1, z1});
  return out;
}

SurfaceKind classify_surface_kind(const TopoDS_Face& face) {
  try {
    const BRepAdaptor_Surface surf(face, Standard_False);
    switch (surf.GetType()) {
      case GeomAbs_Plane:          return SurfaceKind::Plane;
      case GeomAbs_Cylinder:       return SurfaceKind::Cylinder;
      case GeomAbs_Cone:           return SurfaceKind::Cone;
      case GeomAbs_Sphere:         return SurfaceKind::Sphere;
      case GeomAbs_Torus:          return SurfaceKind::Torus;
      case GeomAbs_BSplineSurface:
      case GeomAbs_BezierSurface:  return SurfaceKind::BSpline;
      default:                     return SurfaceKind::Other;
    }
  } catch (...) {
    return SurfaceKind::Other;
  }
}

TopoDS_Compound make_compound_of_solids(const TopoDS_Shape& shape) {
  BRep_Builder builder;
  TopoDS_Compound comp;
  builder.MakeCompound(comp);
  for (TopExp_Explorer exp(shape, TopAbs_SOLID); exp.More(); exp.Next()) {
    builder.Add(comp, exp.Current());
  }
  return comp;
}

}  // namespace

Model::Model(LengthUnit working_unit) : working_unit_(working_unit) {}

Status Model::set_shape(const TopoDS_Shape& shape,
                        LengthUnit source_unit,
                        const std::string& source_name) {
  if (shape.IsNull()) {
    return Status::err(ErrorCode::InvalidArgument, "Input OCCT shape is null");
  }

  source_unit_ = source_unit;
  unit_scale_ = unit_scale_factor(source_unit_, working_unit_);

  TopoDS_Shape scaled = shape;
  if (std::abs(unit_scale_ - 1.0) > 1e-15) {
    gp_Trsf trsf;
    trsf.SetScale(gp_Pnt(0.0, 0.0, 0.0), unit_scale_);
    BRepBuilderAPI_Transform xform(shape, trsf, Standard_True);
    if (!xform.IsDone()) {
      return Status::err(ErrorCode::GeometryError, "Failed to scale OCCT shape");
    }
    scaled = xform.Shape();
  }

  compound_ = make_compound_of_solids(scaled);
  next_volume_id_ = 1;

  TopTools_IndexedMapOfShape smap;
  TopExp::MapShapes(compound_, TopAbs_SOLID, smap);
  if (smap.Extent() == 0) {
    return Status::err(ErrorCode::GeometryError, "Shape contains no solids");
  }

  std::vector<VolumeInfo> initial(static_cast<std::size_t>(smap.Extent()));
  for (int i = 1; i <= smap.Extent(); ++i) {
    VolumeInfo& v = initial[static_cast<std::size_t>(i - 1)];
    v.id = VolumeId{next_volume_id_++};
    v.name = "Volume_" + std::to_string(v.id.value);
    v.source = source_name;
  }
  rebuild_tables(initial);
  tolerances_ = auto_tolerances(bbox_.diagonal());
  return Status::ok();
}

Status Model::apply_operation(const TopoDS_Shape& new_shape,
                              const Handle(BRepTools_History)& history) {
  if (new_shape.IsNull()) {
    return Status::err(ErrorCode::InvalidArgument, "Result OCCT shape is null");
  }

  TopoDS_Compound new_comp = make_compound_of_solids(new_shape);
  TopTools_IndexedMapOfShape new_solids;
  TopExp::MapShapes(new_comp, TopAbs_SOLID, new_solids);
  if (new_solids.Extent() == 0) {
    return Status::err(ErrorCode::GeometryError,
                       "Operation produced a shape with no solids");
  }

  std::vector<VolumeInfo> carried(static_cast<std::size_t>(new_solids.Extent()));
  std::vector<bool> assigned(static_cast<std::size_t>(new_solids.Extent()), false);

  // Collect candidate new solid indices for each old solid via BRepTools_History.
  struct Mapping {
    int old_index = 0;
    std::vector<int> targets;
  };
  std::vector<Mapping> mappings;
  mappings.reserve(static_cast<std::size_t>(solid_map_.Extent()));

  for (int old_i = 1; old_i <= solid_map_.Extent(); ++old_i) {
    const TopoDS_Shape& old_solid = solid_map_(old_i);
    if (!history.IsNull() && history->IsRemoved(old_solid)) {
      continue;
    }

    std::vector<int> targets;
    if (!history.IsNull()) {
      const TopTools_ListOfShape& mods = history->Modified(old_solid);
      for (TopTools_ListOfShape::Iterator it(mods); it.More(); it.Next()) {
        const int ni = new_solids.FindIndex(it.Value());
        if (ni > 0) {
          targets.push_back(ni);
        }
      }
    }
    if (targets.empty()) {
      const int ni = new_solids.FindIndex(old_solid);
      if (ni > 0) {
        targets.push_back(ni);
      }
    }
    if (!targets.empty()) {
      mappings.push_back(Mapping{old_i, std::move(targets)});
    }
  }

  // Assign 1-to-1 / fewer-target solids first so an embedded solid claims
  // itself before an enclosing solid that was split around it.
  std::stable_sort(mappings.begin(), mappings.end(),
                   [](const Mapping& a, const Mapping& b) {
                     return a.targets.size() < b.targets.size();
                   });

  for (const Mapping& m : mappings) {
    const VolumeInfo& old_info = volumes_[static_cast<std::size_t>(m.old_index - 1)];
    bool kept_original_id = false;
    int split_part = 1;
    for (int ni : m.targets) {
      const std::size_t idx = static_cast<std::size_t>(ni - 1);
      if (assigned[idx]) {
        continue;
      }
      assigned[idx] = true;
      carried[idx] = old_info;
      if (!kept_original_id) {
        kept_original_id = true;
      } else {
        carried[idx].id = VolumeId{next_volume_id_++};
        carried[idx].name = old_info.name + "_part" + std::to_string(++split_part);
      }
    }
  }

  // Assign fresh IDs to any brand-new solids not traced from an old solid.
  for (int ni = 1; ni <= new_solids.Extent(); ++ni) {
    const std::size_t idx = static_cast<std::size_t>(ni - 1);
    if (!assigned[idx]) {
      carried[idx].id = VolumeId{next_volume_id_++};
      carried[idx].name = "Volume_" + std::to_string(carried[idx].id.value);
    }
  }

  compound_ = new_comp;
  rebuild_tables(carried);
  return Status::ok();
}

void Model::rebuild_tables(const std::vector<VolumeInfo>& carried_volumes) {
  solid_map_.Clear();
  face_map_.Clear();
  edge_map_.Clear();
  vertex_map_.Clear();
  TopExp::MapShapes(compound_, TopAbs_SOLID, solid_map_);
  TopExp::MapShapes(compound_, TopAbs_FACE, face_map_);
  TopExp::MapShapes(compound_, TopAbs_EDGE, edge_map_);
  TopExp::MapShapes(compound_, TopAbs_VERTEX, vertex_map_);

  volumes_.clear();
  surfaces_.clear();
  curves_.clear();
  vertices_.clear();
  vol_index_.clear();
  surf_index_.clear();
  bbox_ = BBox{};

  // Volumes
  volumes_.resize(static_cast<std::size_t>(solid_map_.Extent()));
  for (int i = 1; i <= solid_map_.Extent(); ++i) {
    const std::size_t idx = static_cast<std::size_t>(i - 1);
    VolumeInfo info = carried_volumes[idx];
    const TopoDS_Shape& solid = solid_map_(i);
    GProp_GProps props;
    BRepGProp::VolumeProperties(solid, props);
    info.volume = std::abs(props.Mass());
    info.bbox = shape_bbox(solid);
    bbox_.expand_box(info.bbox);
    vol_index_[info.id] = idx;
    volumes_[idx] = std::move(info);
  }

  // Surfaces + owning volumes (fwd_vol / rev_vol by canonical face orientation)
  surfaces_.resize(static_cast<std::size_t>(face_map_.Extent()));
  for (int fi = 1; fi <= face_map_.Extent(); ++fi) {
    const std::size_t idx = static_cast<std::size_t>(fi - 1);
    const TopoDS_Face face = TopoDS::Face(face_map_(fi));
    SurfaceInfo info;
    info.id = SurfaceId{static_cast<std::uint32_t>(fi)};
    GProp_GProps props;
    BRepGProp::SurfaceProperties(face, props);
    info.area = std::abs(props.Mass());
    info.kind = classify_surface_kind(face);
    info.bbox = shape_bbox(face);
    surf_index_[info.id] = idx;
    surfaces_[idx] = std::move(info);
  }

  for (int si = 1; si <= solid_map_.Extent(); ++si) {
    const VolumeId vid = volumes_[static_cast<std::size_t>(si - 1)].id;
    for (TopExp_Explorer exp(solid_map_(si), TopAbs_FACE); exp.More(); exp.Next()) {
      const TopoDS_Face f_in_solid = TopoDS::Face(exp.Current());
      const int fi = face_map_.FindIndex(f_in_solid);
      if (fi <= 0) {
        continue;
      }
      const TopoDS_Face canon = TopoDS::Face(face_map_(fi));
      SurfaceInfo& sinfo = surfaces_[static_cast<std::size_t>(fi - 1)];
      if (f_in_solid.Orientation() == canon.Orientation()) {
        sinfo.fwd_vol = vid;
      } else {
        sinfo.rev_vol = vid;
      }
    }
  }

  // Curves
  curves_.resize(static_cast<std::size_t>(edge_map_.Extent()));
  for (int ei = 1; ei <= edge_map_.Extent(); ++ei) {
    const TopoDS_Edge edge = TopoDS::Edge(edge_map_(ei));
    CurveInfo info;
    info.id = CurveId{static_cast<std::uint32_t>(ei)};
    if (!BRep_Tool::Degenerated(edge)) {
      GProp_GProps props;
      BRepGProp::LinearProperties(edge, props);
      info.length = std::abs(props.Mass());
    }
    info.bbox = shape_bbox(edge);
    curves_[static_cast<std::size_t>(ei - 1)] = info;
  }

  // Vertices
  vertices_.resize(static_cast<std::size_t>(vertex_map_.Extent()));
  for (int vi = 1; vi <= vertex_map_.Extent(); ++vi) {
    const gp_Pnt p = BRep_Tool::Pnt(TopoDS::Vertex(vertex_map_(vi)));
    vertices_[static_cast<std::size_t>(vi - 1)] =
        VertexInfo{VertexId{static_cast<std::uint32_t>(vi)}, {p.X(), p.Y(), p.Z()}};
  }
}

TopoDS_Solid Model::solid_shape(VolumeId id) const {
  auto it = vol_index_.find(id);
  if (it == vol_index_.end()) {
    return TopoDS_Solid{};
  }
  return TopoDS::Solid(solid_map_(static_cast<int>(it->second + 1)));
}

TopoDS_Face Model::face_shape(SurfaceId id) const {
  auto it = surf_index_.find(id);
  if (it == surf_index_.end()) {
    return TopoDS_Face{};
  }
  return TopoDS::Face(face_map_(static_cast<int>(it->second + 1)));
}

TopoDS_Edge Model::edge_shape(CurveId id) const {
  if (!id.valid() || static_cast<int>(id.value) > edge_map_.Extent()) {
    return TopoDS_Edge{};
  }
  return TopoDS::Edge(edge_map_(static_cast<int>(id.value)));
}

TopoDS_Vertex Model::vertex_shape(VertexId id) const {
  if (!id.valid() || static_cast<int>(id.value) > vertex_map_.Extent()) {
    return TopoDS_Vertex{};
  }
  return TopoDS::Vertex(vertex_map_(static_cast<int>(id.value)));
}

VolumeInfo* Model::find_volume(VolumeId id) {
  auto it = vol_index_.find(id);
  return it != vol_index_.end() ? &volumes_[it->second] : nullptr;
}

const VolumeInfo* Model::find_volume(VolumeId id) const {
  auto it = vol_index_.find(id);
  return it != vol_index_.end() ? &volumes_[it->second] : nullptr;
}

SurfaceInfo* Model::find_surface(SurfaceId id) {
  auto it = surf_index_.find(id);
  return it != surf_index_.end() ? &surfaces_[it->second] : nullptr;
}

const SurfaceInfo* Model::find_surface(SurfaceId id) const {
  auto it = surf_index_.find(id);
  return it != surf_index_.end() ? &surfaces_[it->second] : nullptr;
}

std::size_t Model::remove_volumes(const std::vector<VolumeId>& ids) {
  std::unordered_set<std::uint32_t> drop;
  for (VolumeId id : ids) {
    if (id.valid()) drop.insert(id.value);
  }
  if (drop.empty()) return 0;

  BRep_Builder builder;
  TopoDS_Compound comp;
  builder.MakeCompound(comp);

  std::vector<VolumeInfo> kept;
  kept.reserve(volumes_.size());
  std::size_t removed = 0;
  for (const VolumeInfo& v : volumes_) {
    if (drop.count(v.id.value) != 0) {
      ++removed;
      continue;
    }
    const TopoDS_Shape s = solid_shape(v.id);
    if (!s.IsNull()) {
      builder.Add(comp, s);
      kept.push_back(v);
    }
  }
  if (removed == 0) return 0;

  compound_ = comp;
  rebuild_tables(kept);
  return removed;
}

}  // namespace meshx::geom
