// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "meshx/api/project.hpp"

struct meshx_project {
  meshx::api::Project proj;
  std::string last_error;
  std::string json_buf;
  std::vector<std::shared_ptr<const void>> checkpoints;

  explicit meshx_project(meshx::LengthUnit u) : proj(u) {}
};

namespace meshx::c_api_detail {

inline int record_status(meshx_project* p, const meshx::Status& st) {
  if (!p) return 1;
  if (st.is_ok()) {
    p->last_error.clear();
    return 0;
  }
  p->last_error = st.error().message;
  return 1;
}

}  // namespace meshx::c_api_detail
