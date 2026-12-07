// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "meshx/core/math.hpp"

namespace meshx {

struct SidesetDef {
  std::uint32_t id = 0;
  std::string name;
  std::string bc_type;
  std::vector<std::uint32_t> surface_ids;  // 1-based Surface global_ids
};

struct NodesetDef {
  std::uint32_t id = 0;
  std::string name;
  std::vector<std::uint32_t> node_indices;  // 0-based indices into FacetModel::nodes
};

struct FacetSurface {
  std::uint32_t global_id = 0;
  std::vector<std::array<std::uint32_t, 3>> tris;   // 0-based indices into nodes
  std::int32_t fwd_vol = -1;  // 0-based index into volumes, or -1 (exterior)
  std::int32_t rev_vol = -1;  // 0-based index into volumes, or -1 (exterior)
  std::string bc;             // Optional boundary condition (e.g. "Reflecting")
  std::vector<std::array<std::uint32_t, 6>> tri6;   // Optional quadratic 6-node triangles
};

struct FacetVolume {
  std::uint32_t global_id = 0;
  std::string name;
  std::string material;
  std::vector<std::uint32_t> surf_indices;  // 0-based indices into surfaces
  std::vector<std::array<std::uint32_t, 4>> tets;   // Optional conformal 3D TET4 elements
  std::uint32_t block_id = 0;  // FEM element block ID (0 = fallback to global_id)
  std::vector<std::array<std::uint32_t, 10>> tet10; // Optional conformal 3D TET10 elements
};

struct FacetModel {
  std::vector<Vec3> nodes;
  std::vector<FacetSurface> surfaces;
  std::vector<FacetVolume> volumes;
  double faceting_tol = 1e-3;
  double geometry_resabs = 1e-6;
  int elem_order = 1;  // 1 = linear (TRI3/TET4), 2 = quadratic (TRI6/TET10)
  std::vector<SidesetDef> sidesets;
  std::vector<NodesetDef> nodesets;
};

// Half-edge watertightness check for one volume (0 means watertight).
std::size_t count_volume_open_edges(const FacetModel& model,
                                    std::uint32_t vol_idx);

// Signed enclosed volume (positive when normals point outward).
double volume_signed_volume(const FacetModel& model, std::uint32_t vol_idx);

// Total number of 3D tetrahedral elements across all volumes (TET4 + TET10).
std::size_t total_tetrahedra(const FacetModel& model);
std::size_t total_tri6(const FacetModel& model);
std::size_t total_tet10(const FacetModel& model);

// Extract unique 0-based node indices belonging to a list of surface global_ids.
std::vector<std::uint32_t> collect_surface_node_indices(
    const FacetModel& model, const std::vector<std::uint32_t>& surface_ids);

// Extract unique 0-based node indices lying within `tol` of the plane (point, normal).
std::vector<std::uint32_t> collect_plane_node_indices(
    const FacetModel& model, Vec3 point, Vec3 normal, double tol = 1e-4);

// Populate default volume block IDs and SidesetDef groups from FacetSurface::bc tags.
void sync_fem_sets_from_mesh(FacetModel& model);

// Extract open half-edge coordinate pairs across all volumes.
std::vector<std::pair<Vec3, Vec3>> collect_open_edge_segments(const FacetModel& model);

// Compute Knupp scaled Jacobian in [-1, 1] (regular tet == 1.0) and normalized aspect ratio (>= 1.0).
double tet4_scaled_jacobian(Vec3 a, Vec3 b, Vec3 c, Vec3 d);
double tet4_aspect_ratio(Vec3 a, Vec3 b, Vec3 c, Vec3 d);

// Derive conformal boundary + shared interface FacetSurfaces directly from volume tets.
void skin_tet_volumes_to_surfaces(FacetModel& model);

// Weld coincident vertices strictly along open boundary edges of `vol_idx`.
std::size_t weld_volume_open_vertices(FacetModel& mesh,
                                      std::uint32_t vol_idx,
                                      double edge_tol);

}  // namespace meshx
