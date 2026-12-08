// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cmath>
#include <cstdio>
#include <ostream>
#include <sstream>
#include <string>
#include <string_view>

#include "meshx/core/math.hpp"

namespace meshx::core {

inline std::string json_escape(std::string_view s) {
  std::string out;
  out.reserve(s.size() + 8);
  for (unsigned char c : s) {
    switch (c) {
      case '"':  out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b";  break;
      case '\f': out += "\\f";  break;
      case '\n': out += "\\n";  break;
      case '\r': out += "\\r";  break;
      case '\t': out += "\\t";  break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  return out;
}

inline void write_json_str(std::ostream& out, std::string_view s) {
  out << '"' << json_escape(s) << '"';
}

inline void write_json_num(std::ostream& out, double v) {
  if (!std::isfinite(v)) {
    out << "null";
    return;
  }
  std::ostringstream ss;
  ss << v;
  out << ss.str();
}

inline void write_json_vec3(std::ostream& out, Vec3 v) {
  out << '[';
  write_json_num(out, v.x);
  out << ", ";
  write_json_num(out, v.y);
  out << ", ";
  write_json_num(out, v.z);
  out << ']';
}

inline void write_json_bbox(std::ostream& out, const BBox& b) {
  if (b.empty() || !std::isfinite(b.lo.x) || !std::isfinite(b.hi.x)) {
    out << "null";
    return;
  }
  out << "{\"min\": ";
  write_json_vec3(out, b.lo);
  out << ", \"max\": ";
  write_json_vec3(out, b.hi);
  out << '}';
}

}  // namespace meshx::core
