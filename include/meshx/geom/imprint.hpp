// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "meshx/core/entity_id.hpp"
#include "meshx/core/progress.hpp"
#include "meshx/core/result.hpp"
#include "meshx/geom/model.hpp"

namespace meshx::geom {

enum class OverlapPolicy {
  Error,     // Fail and report overlapping volume pairs (default)
  Ignore,    // Proceed to general fuse without pre-cutting
  Priority,  // Earlier (lower-index) volume wins; cut overlap from later ones
  Split,     // General fuse keeps common region as its own volume
};

enum class InterfaceMode {
  Conformal,     // Merge touching faces into shared 2-volume surfaces (default)
  SplitContact,  // Keep separate paired surfaces at contacts for FEM contact pairs
};

struct OverlapIssue {
  VolumeId vol_a;
  VolumeId vol_b;
  double overlap_volume = 0.0;
};

struct GapIssue {
  SurfaceId surf_a;
  SurfaceId surf_b;
  VolumeId vol_a;
  VolumeId vol_b;
  double distance = 0.0;
};

struct ContactPair {
  SurfaceId surf_a;
  SurfaceId surf_b;
  VolumeId vol_a;
  VolumeId vol_b;
};

struct ImprintOptions {
  double fuzzy = 0.0;  // <= 0 uses model.tolerances().fuzzy
  OverlapPolicy overlaps = OverlapPolicy::Error;
  InterfaceMode interfaces = InterfaceMode::Conformal;
  double gap_tol = 1e-4;  // Flag exterior faces closer than this after fuse
  bool parallel = true;
  ProgressSink progress;
  CancelToken cancel;
};

struct ImprintReport {
  std::size_t volumes_in = 0;
  std::size_t volumes_out = 0;
  std::size_t shared_surfaces = 0;
  std::size_t non_manifold_surfaces = 0;
  double fuzzy_used = 0.0;
  std::vector<OverlapIssue> overlaps;
  std::vector<GapIssue> near_miss_gaps;
  std::vector<ContactPair> contact_pairs;
};

// Independent BVH-pruned overlap detection between all volume pairs.
std::vector<OverlapIssue> detect_overlaps(const Model& model,
                                          double min_overlap_vol = 1e-9);

// Detect exterior faces from distinct volumes within (0, gap_tol] that did not merge.
std::vector<GapIssue> detect_near_miss_gaps(const Model& model,
                                            double gap_tol = 1e-4);

// Imprint & merge all volumes in `model` in place, preserving persistent IDs.
Result<ImprintReport> imprint_and_merge(Model& model,
                                        const ImprintOptions& opts = {});

}  // namespace meshx::geom
