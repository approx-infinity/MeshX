// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "meshx/api/project.hpp"
#include "meshx/dagmc/dagmc_model.hpp"
#include "meshx/dagmc/materials.hpp"
#include "meshx/facet/faceted_model.hpp"
#include "meshx/facet/faceting.hpp"
#include "meshx/geom/model.hpp"
#include "meshx/verify/fem_verify.hpp"
#include "meshx/verify/verify.hpp"

namespace meshx::api {

struct ProjectImplData {
  LengthUnit working_unit = LengthUnit::Centimeter;
  geom::Model geom_model;
  std::optional<DagmcModel> dagmc_model;
  std::optional<verify::VerifyReport> last_verify;
  std::optional<verify::FemVerifyReport> last_fem_verify;
  std::vector<IssueSummary> last_openmc_issues;
  bool want_graveyard = false;
  GraveyardOptions graveyard_opts;
  std::map<std::uint32_t, MeshSizeOverride> vol_mesh_sizes;
  std::map<std::uint32_t, MeshSizeOverride> surf_mesh_sizes;
  std::map<std::uint32_t, MeshSizeOverride> curve_mesh_sizes;
  std::map<std::uint32_t, std::size_t> vol_max_elements;
  std::map<std::uint32_t, std::size_t> surf_max_elements;
  std::set<std::uint32_t> pending_local_vols;
  std::set<std::uint32_t> pending_local_surfs;
  std::map<std::uint32_t, FacetingOverride> refined_vol_sizes;
  std::map<std::uint32_t, FacetingOverride> refined_surf_sizes;
  std::vector<LocalMeshHotspot> refined_hotspots;
  std::vector<RefinementRegionInfo> refinement_regions;
  std::set<std::uint32_t> pending_local_regions;
  std::map<std::uint32_t, double> refined_region_sizes;
  std::uint32_t next_region_id = 1;

  // Persistent FEM assignments carried across remeshes
  std::map<std::uint32_t, std::pair<std::uint32_t, std::string>> vol_block_overrides;
  std::vector<SidesetDef> fem_sidesets;
  std::vector<NodesetDef> fem_nodesets;
  std::vector<FemNodesetRule> fem_nodeset_rules;

  explicit ProjectImplData(LengthUnit u) : working_unit(u), geom_model(u) {}

  void reset_verification() {
    last_verify.reset();
    last_fem_verify.reset();
    last_openmc_issues.clear();
  }
};

struct Project::Impl : ProjectImplData {
  using ProjectImplData::ProjectImplData;
};

inline IssueSummary to_issue_summary(const verify::VerifyIssue& iss) {
  const char* sev = (iss.severity == verify::Severity::Info)
                        ? "info"
                        : (iss.severity == verify::Severity::Warning ? "warning" : "error");
  return IssueSummary{sev, iss.code, iss.entity_id, iss.location, iss.message};
}

namespace detail {
FacetingSpec build_fem_faceting_spec(const ProjectImplData& impl, const FemMeshSpec& spec);
void apply_persistent_fem_sets(const ProjectImplData& impl, FacetModel& mesh);
}  // namespace detail

}  // namespace meshx::api
