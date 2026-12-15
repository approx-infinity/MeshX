// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "meshx/core/math.hpp"
#include "meshx/core/result.hpp"
#include "meshx/facet/faceted_model.hpp"
#include "meshx/facet/faceting.hpp"
#include "meshx/geom/model.hpp"

namespace meshx {

struct GmshSurfaceEntity {
  int tag = 0;
  int phys_tag = 0;
  BBox bbox;
  std::vector<std::array<std::uint32_t, 3>> tris;
  std::vector<std::array<std::uint32_t, 6>> tri6;
};

struct GmshVolumeEntity {
  int tag = 0;
  int phys_tag = 0;
  BBox bbox;
  std::vector<int> surface_tags;  // Unsigned Gmsh surface entity tags
  std::vector<std::array<std::uint32_t, 4>> tets;
  std::vector<std::array<std::uint32_t, 10>> tet10;
};

struct GmshMshData {
  std::vector<Vec3> nodes;
  std::vector<GmshSurfaceEntity> surfaces;
  std::vector<GmshVolumeEntity> volumes;
  std::unordered_map<int, std::string> phys_names_2d;
  std::unordered_map<int, std::string> phys_names_3d;
};

// Locate external Gmsh executable (MESHX_GMSH_BIN, standard paths, PATH).
std::string find_gmsh_executable();
bool is_gmsh_available();

struct GmshSizingPlan {
  double global_min = 0.0;
  double global_max = 0.0;
  bool has_ultra_thin = false;
  bool all_ultra_thin = false;
  std::unordered_map<std::uint32_t, double> thin_volume_max;
};

// Compute effective Gmsh global bounds and thin-shell per-volume caps (shared with auto-refine).
GmshSizingPlan plan_gmsh_sizing(const geom::Model& model, const FacetingSpec& spec);

// Build a deterministic .geo driver for an exported OpenCASCADE .brep file.
std::string build_gmsh_geo_script(const std::string& brep_filename,
                                  const std::string& msh_filename,
                                  const geom::Model& model,
                                  const FacetingSpec& spec,
                                  bool safe_fallback = false,
                                  bool single_thread_2d = false);

// Parse ASCII Gmsh .msh v4.1 ($Entities, $Nodes, $Elements triangles).
Result<GmshMshData> parse_gmsh_msh4(std::string_view msh_path);

// Map parsed Gmsh entities back onto geom::Model persistent volumes/surfaces.
Result<FacetModel> build_facet_model_from_gmsh_msh(const geom::Model& model,
                                                   GmshMshData msh);

// Run Gmsh CLI subprocess on an OpenCASCADE B-Rep compound.
Result<FacetModel> facet_gmsh_subprocess(const geom::Model& model,
                                         const FacetingSpec& spec);

}  // namespace meshx
