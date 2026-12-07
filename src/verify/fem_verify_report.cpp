// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/verify/fem_verify.hpp"

#include <fstream>
#include <iomanip>
#include <sstream>
#include <unordered_map>

namespace meshx::verify {
namespace detail {

void audit_fem_blocks_and_sets(const FacetModel& mesh,
                               const FemVerifyOptions& opts,
                               FemVerifyReport& rep) {
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> block_owners;
  for (const auto& vol : mesh.volumes) {
    if (vol.block_id == 0) {
      rep.issues.push_back(VerifyIssue{
          Severity::Info, "unset_block_id", vol.global_id, Vec3{},
          "Volume " + std::to_string(vol.global_id) +
              " has block_id = 0 (defaulting to global_id)",
          "Assign explicit positive block_id values or run sync_fem_sets_from_mesh"});
    }
    const std::uint32_t eff_block = (vol.block_id != 0) ? vol.block_id : vol.global_id;
    block_owners[eff_block].push_back(vol.global_id);
  }
  rep.total_blocks = block_owners.size();
  for (const auto& [bid, vols] : block_owners) {
    if (vols.size() > 1) {
      rep.issues.push_back(VerifyIssue{
          Severity::Error, "duplicate_block_id", bid, Vec3{},
          "Block ID " + std::to_string(bid) + " is assigned to " +
              std::to_string(vols.size()) + " volumes",
          "Assign a unique FEM Block ID to each volume"});
    }
  }

  if (opts.require_sidesets && mesh.sidesets.empty()) {
    rep.issues.push_back(VerifyIssue{
        Severity::Warning, "missing_sidesets", 0, Vec3{},
        "FEM model defines no Sidesets",
        "Tag boundary surfaces or add Sidesets in the FEM Model Tree"});
  }

  std::unordered_map<std::uint32_t, std::size_t> surf_by_id;
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    surf_by_id[mesh.surfaces[si].global_id] = si;
  }

  for (const auto& ss : mesh.sidesets) {
    if (ss.surface_ids.empty()) {
      rep.issues.push_back(VerifyIssue{
          Severity::Warning, "empty_sideset", ss.id, Vec3{},
          "Sideset " + std::to_string(ss.id) + " ('" + ss.name + "') has no surfaces",
          "Assign at least one boundary surface to the sideset or remove it"});
      continue;
    }
    std::size_t total_tris = 0;
    for (std::uint32_t sid : ss.surface_ids) {
      auto it = surf_by_id.find(sid);
      if (it == surf_by_id.end()) {
        rep.issues.push_back(VerifyIssue{
            Severity::Error, "invalid_sideset_surface", ss.id, Vec3{},
            "Sideset " + std::to_string(ss.id) + " references unknown surface ID " +
                std::to_string(sid),
            "Update sideset surface references after imprinting or remeshing"});
      } else {
        total_tris += mesh.surfaces[it->second].tris.size();
      }
    }
    if (total_tris == 0) {
      rep.issues.push_back(VerifyIssue{
          Severity::Warning, "empty_sideset", ss.id, Vec3{},
          "Sideset " + std::to_string(ss.id) + " covers 0 triangles",
          "Re-facet surfaces assigned to this sideset"});
    }
  }

  for (const auto& ns : mesh.nodesets) {
    if (ns.node_indices.empty()) {
      rep.issues.push_back(VerifyIssue{
          Severity::Warning, "empty_nodeset", ns.id, Vec3{},
          "Nodeset " + std::to_string(ns.id) + " ('" + ns.name + "') contains 0 nodes",
          "Populate nodeset indices from a surface or plane before export"});
      continue;
    }
    for (std::uint32_t ni : ns.node_indices) {
      if (ni >= mesh.nodes.size()) {
        rep.issues.push_back(VerifyIssue{
            Severity::Error, "invalid_nodeset_node", ns.id, Vec3{},
            "Nodeset " + std::to_string(ns.id) + " references out-of-range node index " +
                std::to_string(ni),
            "Rebuild nodeset from current surface/plane geometry"});
        break;
      }
    }
  }
}

}  // namespace detail

namespace {

std::string json_escape(std::string_view s) {
  std::string out;
  out.reserve(s.size() + 8);
  for (char c : s) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        out += c;
        break;
    }
  }
  return out;
}

const char* severity_name(Severity s) {
  switch (s) {
    case Severity::Info:
      return "info";
    case Severity::Warning:
      return "warning";
    case Severity::Error:
      return "error";
  }
  return "error";
}

}  // namespace

std::string format_fem_verify_report_text(const FemVerifyReport& r) {
  std::ostringstream out;
  out << "MeshX FEM Audit Report: " << (r.passed ? "PASSED" : "FAILED") << "\n";
  out << "  Order: TET" << (r.elem_order == 2 ? "10" : "4")
      << "  Blocks: " << r.total_blocks
      << "  Tets: " << r.total_tets
      << "  ConformalBoundary: " << (r.conformal_boundary ? "YES" : "NO")
      << "  Mismatches: " << r.boundary_mismatches << "\n";
  out << std::fixed << std::setprecision(4)
      << "  ScaledJacobian min/avg: " << r.min_scaled_jacobian
      << " / " << r.avg_scaled_jacobian
      << "  MaxAspectRatio: " << r.max_aspect_ratio << "\n"
      << "  Dihedral deg min/max: " << std::setprecision(2)
      << r.min_dihedral_deg << " / " << r.max_dihedral_deg
      << "  Inverted: " << r.inverted_tets
      << "  Poor: " << r.poor_tets << "\n";
  for (const auto& iss : r.issues) {
    out << "  [" << severity_name(iss.severity) << "] " << iss.code << ": "
        << iss.message << "\n";
  }
  return out.str();
}

Status write_fem_verify_report_json(const FemVerifyReport& r,
                                    std::string_view filepath) {
  std::ofstream out{std::string(filepath)};
  if (!out) {
    return Status::err(ErrorCode::IoError, "Cannot write FEM verify report JSON");
  }
  out << std::setprecision(12);
  out << "{\n";
  out << "  \"version\": 1,\n";
  out << "  \"passed\": " << (r.passed ? "true" : "false") << ",\n";
  out << "  \"conformal_boundary\": " << (r.conformal_boundary ? "true" : "false") << ",\n";
  out << "  \"elem_order\": " << r.elem_order << ",\n";
  out << "  \"total_volumes\": " << r.total_volumes << ",\n";
  out << "  \"total_blocks\": " << r.total_blocks << ",\n";
  out << "  \"total_tets\": " << r.total_tets << ",\n";
  out << "  \"total_tet10\": " << r.total_tet10 << ",\n";
  out << "  \"inverted_tets\": " << r.inverted_tets << ",\n";
  out << "  \"poor_tets\": " << r.poor_tets << ",\n";
  out << "  \"boundary_mismatches\": " << r.boundary_mismatches << ",\n";
  out << "  \"min_scaled_jacobian\": " << r.min_scaled_jacobian << ",\n";
  out << "  \"avg_scaled_jacobian\": " << r.avg_scaled_jacobian << ",\n";
  out << "  \"max_aspect_ratio\": " << (std::isfinite(r.max_aspect_ratio) ? r.max_aspect_ratio : 1e30) << ",\n";
  out << "  \"min_dihedral_deg\": " << r.min_dihedral_deg << ",\n";
  out << "  \"max_dihedral_deg\": " << r.max_dihedral_deg << ",\n";
  out << "  \"min_edge_length\": " << r.min_edge_length << ",\n";
  out << "  \"max_edge_length\": " << r.max_edge_length << ",\n";
  out << "  \"max_rel_volume_error\": " << r.max_rel_volume_error << ",\n";
  out << "  \"issues\": [\n";
  for (std::size_t i = 0; i < r.issues.size(); ++i) {
    const auto& iss = r.issues[i];
    out << "    {\"severity\": \"" << severity_name(iss.severity)
        << "\", \"code\": \"" << json_escape(iss.code)
        << "\", \"entity_id\": " << iss.entity_id
        << ", \"message\": \"" << json_escape(iss.message) << "\"}";
    if (i + 1 < r.issues.size()) out << ",";
    out << "\n";
  }
  out << "  ]\n";
  out << "}\n";
  return Status::ok();
}

}  // namespace meshx::verify
