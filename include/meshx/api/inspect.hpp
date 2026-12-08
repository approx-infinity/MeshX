// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "meshx/core/math.hpp"
#include "meshx/core/result.hpp"

namespace meshx::api {

struct InspectVolume {
  std::uint32_t id = 0;
  std::string name;
  double volume = 0.0;
  Rgb color;
  std::size_t open_edges = 0;
};

struct InspectSummary {
  std::string filepath;
  std::string format;
  std::string working_unit;
  std::string source_unit;
  double unit_scale = 1.0;
  bool faceted_input = false;
  std::size_t volume_count = 0;
  std::size_t surface_count = 0;
  std::size_t curve_count = 0;
  std::size_t vertex_count = 0;
  BBox bbox;
  std::vector<InspectVolume> volumes;
};

// Facade inspection entry point (no OCCT types cross meshx_api).
Result<InspectSummary> inspect_file(std::string_view filepath);
std::string inspect_to_json(const InspectSummary& summary);

}  // namespace meshx::api
