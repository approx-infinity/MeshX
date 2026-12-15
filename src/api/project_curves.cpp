// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/api/project.hpp"
#include "meshx/api/project_impl.hpp"

namespace meshx::api {

std::vector<CurveSummary> Project::curves() const {
  std::vector<CurveSummary> out;
  for (const auto& c : impl_->geom_model.curves()) {
    out.push_back(CurveSummary{c.id.value, c.length, c.bbox});
  }
  return out;
}

}  // namespace meshx::api
