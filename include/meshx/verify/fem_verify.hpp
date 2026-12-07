// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "meshx/core/math.hpp"
#include "meshx/core/result.hpp"
#include "meshx/facet/faceted_model.hpp"
#include "meshx/geom/model.hpp"
#include "meshx/verify/verify.hpp"

namespace meshx::verify {

struct FemVerifyOptions {
  double min_scaled_jacobian = 0.10;
  double max_aspect_ratio = 20.0;
  double min_dihedral_deg = 10.0;
  double max_dihedral_deg = 170.0;
  double max_rel_volume_error = 0.02;
  bool require_volume_tets = true;
  bool require_sidesets = false;
  bool ignore_thin_shell_poor_warnings = true;
  double thin_shell_aspect_threshold = 500.0;
  std::size_t max_markers = 64;
};

struct FemBlockSummary {
  std::uint32_t vol_id = 0;
  std::uint32_t block_id = 0;
  std::string name;
  std::string material;
  std::size_t tet_count = 0;
  std::size_t tet10_count = 0;
  double min_scaled_jacobian = 1.0;
  double avg_scaled_jacobian = 1.0;
  double max_aspect_ratio = 1.0;
  double min_dihedral_deg = 70.528779;
  double max_dihedral_deg = 70.528779;
  double min_edge_length = 0.0;
  double max_edge_length = 0.0;
  std::size_t inverted_count = 0;
  std::size_t poor_count = 0;
  double mesh_volume = 0.0;
  double cad_volume = 0.0;
  double cad_vs_mesh_vol_error = 0.0;
};

struct DiagnosticMarker {
  Severity severity = Severity::Warning;
  std::uint32_t vol_id = 0;
  std::uint32_t block_id = 0;
  std::size_t tet_index = 0;
  Vec3 centroid;
  double scaled_jacobian = 0.0;
  double aspect_ratio = 1.0;
  double min_dihedral_deg = 0.0;
  bool inverted = false;
  std::string summary;
};

struct FemVerifyReport {
  bool passed = true;
  bool conformal_boundary = true;
  int elem_order = 1;
  std::size_t total_volumes = 0;
  std::size_t total_blocks = 0;
  std::size_t total_tets = 0;
  std::size_t total_tet10 = 0;
  std::size_t inverted_tets = 0;
  std::size_t poor_tets = 0;
  std::size_t boundary_mismatches = 0;
  double min_scaled_jacobian = 1.0;
  double avg_scaled_jacobian = 1.0;
  double max_aspect_ratio = 1.0;
  double min_dihedral_deg = 70.528779;
  double max_dihedral_deg = 70.528779;
  double min_edge_length = 0.0;
  double max_edge_length = 0.0;
  double max_rel_volume_error = 0.0;
  std::vector<FemBlockSummary> blocks;
  std::vector<std::vector<double>> vol_tet_scaled_jacobians;
  std::vector<double> surf_min_jacobians;
  std::vector<DiagnosticMarker> markers;
  std::vector<VerifyIssue> issues;
};

// Run Knupp element quality, boundary conformity, block/set coverage, and
// CAD-vs-mesh volume audits on a tetrahedral FacetModel.
FemVerifyReport verify_fem_mesh(const FacetModel& mesh,
                                const geom::Model* cad = nullptr,
                                const FemVerifyOptions& opts = {});

// Format a human-readable FEM verification report summary.
std::string format_fem_verify_report_text(const FemVerifyReport& report);

// Write a versioned JSON FEM verification report (schema version 1).
Status write_fem_verify_report_json(const FemVerifyReport& report,
                                    std::string_view filepath);

}  // namespace meshx::verify
