// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <map>
#include <vector>

#include "meshx/core/entity_id.hpp"
#include "meshx/core/progress.hpp"
#include "meshx/core/result.hpp"
#include "meshx/facet/faceted_model.hpp"
#include "meshx/geom/model.hpp"

namespace meshx {

enum class FacetPreset {
  Coarse,
  Medium,
  Fine,
};

enum class MesherBackend {
  Occt,
  Gmsh,
};

struct FacetingOverride {
  double deflection = 0.0;       // <= 0 inherits global
  double angular_deg = 0.0;      // <= 0 inherits global
  double min_mesh_size = 0.0;    // <= 0 inherits global
  double max_mesh_size = 0.0;    // <= 0 inherits global
};

struct LocalMeshHotspot {
  Vec3 center;
  double radius = 0.0;
  double mesh_size = 0.0;
};

enum class RefinementRegionShape {
  Sphere = 0,
  Box = 1,
  Cylinder = 2,
  Painted = 3,
};

struct RefinementRegion {
  std::uint32_t id = 0;
  std::string name;
  RefinementRegionShape shape = RefinementRegionShape::Sphere;
  Vec3 center{};
  Vec3 size{1.0, 1.0, 1.0};
  Vec3 axis{0.0, 0.0, 1.0};
  double radius = 1.0;
  double thickness = 0.0;
  double min_mesh_size = 0.0;
  double max_mesh_size = 0.0;
  std::size_t max_elements = 0;
  bool scoped_only = false;
  std::vector<std::uint32_t> scope_volumes;
  std::vector<std::uint32_t> scope_surfaces;
  std::vector<Vec3> points;
};

BBox refinement_region_bbox(const RefinementRegion& region);
bool refinement_region_contains_point(const RefinementRegion& region, const Vec3& pt);
bool refinement_region_overlaps_bbox(const RefinementRegion& region, const BBox& bbox);

struct FacetingSpec {
  MesherBackend backend = MesherBackend::Occt;
  int gmsh_algorithm_2d = 5;     // Mesh.Algorithm: 1=MeshAdapt, 2=Automatic, 5=Delaunay, 6=Frontal-Delaunay, 7=BAMG
  int gmsh_algorithm_3d = 10;    // Mesh.Algorithm3D: 1=Delaunay, 4=Frontal, 7=MMG3D, 9=R-tree, 10=HXT
  int gmsh_threads = 4;          // Gmsh 3D meshing thread count (1..64)
  bool generate_volume_tets = false;  // Gmsh Mesh 3 (conformal surface + volume tets)
  int element_order = 1;         // 1 = linear (TRI3/TET4), 2 = quadratic (TRI6/TET10)
  bool fast_order2 = false;      // True = straight-edged TET10/TRI6 (skip slow NURBS curving)
  bool curvature_sizing = true;  // Enable Gmsh MeshSizeFromCurvature
  double size_gradation = 1.0;   // Gmsh MeshSizeExtendFromBoundary (0=strictly local, 1=extend)
  bool optimize_mesh = true;     // Run Gmsh mesh optimization pass
  double deflection = 0.0;       // <= 0 uses model.tolerances().deflection
  double angular_deg = 15.0;
  double min_mesh_size = 0.0;    // <= 0 no minimum edge clamp
  double max_mesh_size = 0.0;    // <= 0 no maximum edge cap
  bool relative = false;
  bool parallel = true;
  bool auto_seal_fallback = true;
  double seal_tol = 0.0;         // <= 0 uses model.tolerances().seal
  std::map<VolumeId, FacetingOverride> per_volume;
  std::map<SurfaceId, FacetingOverride> per_surface;
  std::map<CurveId, FacetingOverride> per_curve;
  std::vector<LocalMeshHotspot> hotspots;
  std::vector<RefinementRegion> regions;
  ProgressSink progress;
  CancelToken cancel;
};

// Build a FacetingSpec from a preset and model diagonal.
FacetingSpec make_faceting_spec(FacetPreset preset, double model_diagonal);

struct FacetingQuality {
  std::size_t total_triangles = 0;
  std::size_t total_tetrahedra = 0;
  std::size_t degenerate_triangles = 0;
  double min_edge_length = 0.0;
  double max_edge_length = 0.0;
  double min_area = 0.0;
  double min_angle_deg = 0.0;
};

struct VolumeAccuracy {
  VolumeId id;
  double cad_volume = 0.0;
  double faceted_volume = 0.0;
  double rel_volume_error = 0.0;
};

struct AccuracyReport {
  std::vector<VolumeAccuracy> volumes;
  double max_rel_volume_error = 0.0;
};

struct FacetingResult {
  FacetModel model;
  std::size_t edge_mismatches = 0;
  std::size_t sealed_tjunctions = 0;
  std::size_t flipped_volumes = 0;
  FacetingQuality quality;
  AccuracyReport accuracy;
};

// Primary Phase 6 entry point: facets a geom::Model using shared-edge
// watertight tessellation, carrying over names, materials, and BCs.
Result<FacetingResult> facet_geom_model(const geom::Model& model,
                                        const FacetingSpec& spec = {});

// Geometric fallback (Step 6.3): seal open-edge T-junctions in one volume.
std::size_t seal_volume_tjunctions(FacetModel& mesh,
                                   std::uint32_t vol_idx,
                                   double edge_tol,
                                   int max_passes = 4);

// Orientation fix (Step 6.4): ensure every volume has positive signed volume.
std::size_t orient_volumes_outward(FacetModel& mesh);

// Mesh quality statistics (Step 6.5).
FacetingQuality compute_facet_quality(const FacetModel& mesh);

// Faceted-vs-CAD volume accuracy audit (Step 6.6).
AccuracyReport audit_faceting_accuracy(const geom::Model& geom_model,
                                       const FacetModel& facet_model);

}  // namespace meshx
