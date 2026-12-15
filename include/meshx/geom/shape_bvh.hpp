// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <TopoDS_Shape.hxx>

#include <cstddef>
#include <utility>
#include <vector>

#include "meshx/core/math.hpp"

namespace meshx::geom {

class Model;

// Populate a coarse incremental triangulation on any faces of `shape` that do
// not already hold one so surface-proximity BVH queries avoid AABB false alarms
// on curved/annular shells. Uses conservative deflection bounds.
void ensure_coarse_triangulation(const TopoDS_Shape& shape,
                                 double deflection = 0.0);

// Return unique ordered (i < j) pairs of solids from `model` whose surfaces are
// close enough to intersect/overlap OR where one solid lies inside the other.
// Guaranteed conservative (zero false negatives).
std::vector<std::pair<std::size_t, std::size_t>> find_candidate_solid_pairs(
    const Model& model, double proximity_tol, bool check_containment = true);

// Return unique ordered (i < j) pairs of shapes from `shapes` whose triangulated
// surfaces (padded by each face's Poly_Triangulation::Deflection() + tolerance)
// approach within `proximity_tol`. Shapes must be faces or solids.
std::vector<std::pair<std::size_t, std::size_t>> find_candidate_surface_pairs(
    const std::vector<TopoDS_Shape>& shapes, double proximity_tol);

}  // namespace meshx::geom
