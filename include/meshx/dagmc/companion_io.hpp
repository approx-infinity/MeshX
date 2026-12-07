// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <string_view>

#include "meshx/core/result.hpp"
#include "meshx/dagmc/dagmc_model.hpp"

namespace meshx {

// Write a ParaView-compatible ASCII VTK file (PolyData for surface-only,
// UnstructuredGrid with triangles + volume tetrahedra when tets are present,
// including block_id, scaled_jacobian, and aspect_ratio cell arrays).
Status write_vtk(const DagmcModel& model, std::string_view filepath);

// Write a ParaView-compatible XML UnstructuredGrid (.vtu) with TRI3/TRI6 and TET4/TET10
// cells plus surface_id, volume_id, material_id, block_id, scaled_jacobian, and aspect_ratio.
Status write_vtu(const FacetModel& mesh, std::string_view filepath);
Status write_vtu(const DagmcModel& model, std::string_view filepath);

// Write a conformal Gmsh .msh v4.1 ASCII mesh (2D boundary triangles + 3D volume tets)
// sharing boundary node coordinates 1-to-1 with the DAGMC .h5m surface mesh, and aligning
// $PhysicalNames with FEM Block, Sideset, and Nodeset names.
Status write_gmsh_msh(const FacetModel& mesh, std::string_view filepath);
Status write_gmsh_msh(const DagmcModel& model, std::string_view filepath);

// Write a single volume's outward-oriented triangle shell as a binary STL file.
Status write_volume_stl(const FacetModel& mesh,
                        std::uint32_t vol_idx,
                        std::string_view filepath);

}  // namespace meshx
