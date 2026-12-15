// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <BRepTools_History.hxx>
#include <TopoDS_Shape.hxx>

#include <vector>

#include "meshx/geom/imprint.hpp"

namespace meshx::geom::detail {

double solid_volume(const TopoDS_Shape& shape);

Status cut_overlaps_on_shapes(const std::vector<TopoDS_Shape>& orig_solids,
                              const std::vector<VolumeId>& ids,
                              const std::vector<OverlapIssue>& overlaps,
                              double fuzzy,
                              std::vector<TopoDS_Shape>& out_solids,
                              const Handle(BRepTools_History)& cut_hist);

Status apply_priority_cuts(Model& model,
                           const std::vector<OverlapIssue>& overlaps,
                           double fuzzy);

Result<ImprintReport> run_split_contact(Model& model,
                                        const ImprintOptions& opts,
                                        double base_fuzzy,
                                        ImprintReport report);

}  // namespace meshx::geom::detail

