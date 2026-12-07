// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string>
#include <string_view>

#include "meshx/core/result.hpp"
#include "meshx/dagmc/dagmc_model.hpp"
#include "meshx/facet/faceted_model.hpp"

namespace meshx {

struct ExodusWriteOptions {
  std::string title = "MeshX Exodus II Export";
  bool write_tet10_when_available = true;
};

// Write a volumetric/conformal FacetModel (TET4, TET10, or surface TRI3) to an
// Exodus II (.exo / .e) NetCDF file including blocks, sidesets, and nodesets.
Status write_exodus(const FacetModel& mesh,
                    std::string_view filepath,
                    const ExodusWriteOptions& opts = {});

// Convenience overload exporting a DagmcModel's underlying FacetModel.
Status write_exodus(const DagmcModel& model,
                    std::string_view filepath,
                    const ExodusWriteOptions& opts = {});

// Read an Exodus II (.exo / .e) file into a FacetModel (blocks -> volumes,
// skinned conformal boundary surfaces, mapped sidesets, and nodesets).
Result<FacetModel> read_exodus(std::string_view filepath);

// Read an Exodus II (.exo / .e) file wrapped as a DagmcModel.
Result<DagmcModel> read_exodus_as_dagmc(std::string_view filepath);

}  // namespace meshx
