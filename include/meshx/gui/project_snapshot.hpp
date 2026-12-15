// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "meshx/api/project.hpp"

namespace meshx::gui {

// Plain data struct for pipeline parameters (GUI-2.2 / A2).
// Widgets bind to this struct; commands and recipes read/write it directly.
struct PipelineSettings {
  std::string source_unit;  // "" = Auto (from file header), or "cm", "mm", "m", "in", "ft"
  double heal_tol = 1e-6;
  double imprint_fuzzy = 0.0;
  std::string overlaps = "error";
  double deflection = 0.0;
  double angular_deg = 15.0;
  double min_size = 0.0;
  double max_size = 0.0;
  std::string mesher = "occt";
  int gmsh_algo_2d = 6;
  int gmsh_algo_3d = 1;
  int gmsh_threads = 4;
  bool volume_tets = false;
  std::size_t ray_samples = 1000;
  bool graveyard = false;
  double gy_margin = 0.20;
  double gy_thickness = 5.0;
};

// Immutable value copy of Project metadata read by the GUI thread while a
// background PipelineWorker mutates api::Project (fixes GUI-0.3 / I4 race).
struct ProjectSnapshot {
  std::vector<api::VolumeSummary> volumes;
  std::vector<api::SurfaceSummary> surfaces;
  std::map<std::uint32_t, api::MeshSizeOverride> vol_mesh_sizes;
  std::map<std::uint32_t, api::MeshSizeOverride> surf_mesh_sizes;
  std::map<std::uint32_t, api::MeshSizeOverride> curve_mesh_sizes;
  std::vector<api::CurveSummary> curves;
  std::map<std::uint32_t, std::size_t> vol_max_elements;
  std::map<std::uint32_t, std::size_t> surf_max_elements;
  std::map<std::uint32_t, std::size_t> vol_tet_counts;
  std::map<std::uint32_t, std::size_t> surf_tri_counts;
  std::set<std::uint32_t> pending_local_vols;
  std::set<std::uint32_t> pending_local_surfs;
  std::vector<api::RefinementRegionInfo> refinement_regions;
  std::set<std::uint32_t> pending_local_regions;
  std::map<std::uint32_t, std::size_t> region_elem_counts;
  std::vector<api::FemSidesetRule> sidesets;
  std::vector<api::FemNodesetRule> nodesets;
  std::map<std::uint32_t, api::FemBlockInfo> fem_blocks;
  bool has_geometry = false;
  bool has_facets = false;
  std::size_t triangle_count = 0;
  std::size_t tet_count = 0;
  std::string source_unit_name = "cm";
  double unit_scale = 1.0;
  std::uint64_t revision = 0;
};

struct FacetPresetValues {
  double deflection = 0.01;
  double angular_deg = 15.0;
};

// Single source of truth for Facet presets (0=Medium, 1=Coarse, 2=Fine).
inline FacetPresetValues facet_preset_values(int index) {
  if (index == 1) return {0.05, 25.0};
  if (index == 2) return {0.002, 8.0};
  return {0.0, 15.0};
}

}  // namespace meshx::gui
