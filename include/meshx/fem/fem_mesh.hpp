// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "meshx/core/result.hpp"
#include "meshx/facet/faceted_model.hpp"
#include "meshx/facet/faceting.hpp"
#include "meshx/geom/model.hpp"

namespace meshx {

struct AutoRefineOptions {
  int max_iters = 4;
  double min_scaled_jacobian = 0.10;
  double max_rel_volume_error = 0.01;
  double refine_factor = 0.5;
  double min_size_floor = 0.0;              // 0 = auto (diag * 1e-4)
  std::size_t max_total_elements = 2000000; // Global element budget (0 = unlimited)
  bool local_mode = false;                  // True = refine ONLY target_volumes / target_surfaces
  std::vector<VolumeId> target_volumes;
  std::vector<SurfaceId> target_surfaces;
  std::vector<std::uint32_t> target_regions;
  std::map<VolumeId, std::size_t> max_elements_per_volume;
  std::map<SurfaceId, std::size_t> max_elements_per_surface;
  const FacetModel* initial_mesh = nullptr;  // Optional existing mesh to rescue/seed without redoing iter 0
};

struct AutoRefineResult {
  FacetingResult faceting;
  FacetingSpec applied_spec;
  int iterations_run = 0;
  bool converged = false;
  double min_scaled_jacobian = 1.0;
  std::size_t total_open_edges = 0;
  std::size_t inverted_tets = 0;
  std::vector<VolumeId> refined_volumes;
  std::vector<SurfaceId> refined_surfaces;
};

// Compute CAD bounding-diagonal to wall-thickness aspect ratio for each volume.
std::vector<double> compute_cad_aspect_ratios(const geom::Model& model);

// Unified TET4 quality score (knupp SJ + aspect ratio + dihedral bounds); optionally flags poor tets.
double fem_tet_quality_score(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d,
                             double min_sj = 0.15, bool* out_poor = nullptr);

// Compute minimum Knupp scaled Jacobian in [-1, 1] and inverted count for a volume's TET4 mesh.
std::pair<double, std::size_t> volume_tet4_scaled_jacobian(const FacetModel& mesh,
                                                           std::uint32_t vol_idx);

// Boundary-preserving 3D tet quality pass (3-2/4-4/2-3 flips + interior smoothing)
// skipping ultra-thin sheets (D/t > 500) to recover quality without stalling.
std::size_t optimize_fem_blocks(FacetModel& mesh,
                                const geom::Model* cad = nullptr,
                                double quality_threshold = 0.20,
                                const std::set<std::size_t>* active_vols = nullptr,
                                bool smooth_cad_boundary = false);

// Guarded linear star-cavity & interior-edge repair for surviving poor boundary/corner tets.
std::size_t repair_poor_tets_cavity(FacetModel& mesh,
                                    const geom::Model* cad = nullptr,
                                    double min_scaled_jacobian = 0.15,
                                    const std::set<std::size_t>* active_vols = nullptr);

// Localized CAD-projected conformal longest-edge tet/tri refinement on target volumes.
std::size_t adaptive_conformal_refine_fem(FacetModel& mesh,
                                          const geom::Model* cad,
                                          const std::set<std::size_t>& target_vols,
                                          const AutoRefineOptions& opts);

// Promote linear TRI3/TET4 conformal mesh to straight-edged quadratic TRI6/TET10 in Gmsh node order.
void promote_fem_mesh_to_order2(FacetModel& mesh);

// Generate 3D FEM volume mesh (surface + tet faceting followed by per-block tet optimization).
Result<FacetingResult> generate_fem_volume_mesh(const geom::Model& model,
                                                const FacetingSpec& spec = {},
                                                const std::set<std::size_t>* optimize_vols = nullptr);

// Verification-driven conformal auto-refinement loop (Step F1.3 / Step 8.8).
Result<AutoRefineResult> auto_refine_geom_model(const geom::Model& model,
                                                const FacetingSpec& base_spec = {},
                                                const AutoRefineOptions& opts = {});

}  // namespace meshx
