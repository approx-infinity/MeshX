// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "meshx/core/result.hpp"

namespace meshx::detail {

enum class NcType : std::uint32_t {
  Char = 2,
  Int = 4,
  Float = 5,
  Double = 6,
};

struct NcDim {
  std::string name;
  std::uint32_t length = 0;  // 0 = UNLIMITED
};

struct NcAttr {
  std::string name;
  NcType type = NcType::Char;
  std::string str_val;
  std::vector<std::int32_t> int_vals;
  std::vector<float> float_vals;
  std::vector<double> double_vals;
};

struct NcVar {
  std::string name;
  std::vector<std::uint32_t> dim_ids;
  std::vector<NcAttr> attrs;
  NcType type = NcType::Double;
  std::vector<char> char_data;
  std::vector<std::int32_t> int_data;
  std::vector<float> float_data;
  std::vector<double> double_data;
};

struct NcFileData {
  std::vector<NcDim> dims;
  std::vector<NcAttr> global_attrs;
  std::vector<NcVar> vars;
};

constexpr std::uint32_t kExoNameLen = 256;

// Sandia Exodus II TETRA4/TETRA10 1-based local face corner indices into [0..3].
inline constexpr std::array<std::array<int, 3>, 4> kExodusTetFaces{{
    {{0, 1, 3}},  // side 1
    {{1, 2, 3}},  // side 2
    {{0, 3, 2}},  // side 3
    {{0, 2, 1}},  // side 4
}};

struct ExoTriKey {
  std::uint32_t a = 0, b = 0, c = 0;
  bool operator==(const ExoTriKey& o) const { return a == o.a && b == o.b && c == o.c; }
};

struct ExoTriKeyHash {
  std::size_t operator()(const ExoTriKey& k) const {
    std::size_t h = static_cast<std::size_t>(k.a) * 0x9e3779b97f4a7c15ULL;
    h ^= static_cast<std::size_t>(k.b) * 0xbf58476d1ce4e5b9ULL + (h << 6) + (h >> 2);
    h ^= static_cast<std::size_t>(k.c) * 0x94d049bb133111ebULL + (h << 6) + (h >> 2);
    return h;
  }
};

ExoTriKey make_exo_tri_key(std::uint32_t i0, std::uint32_t i1, std::uint32_t i2);
std::size_t nc_var_elem_count(const NcVar& v, const std::vector<NcDim>& dims);

// Write/read NetCDF files (uses libnetcdf when MESHX_HAS_NETCDF=1,
// otherwise built-in NetCDF-3 CDF-2 64-bit-offset classic binary codec).
Status write_exodus_nc_file(std::string_view filepath, const NcFileData& data);
Result<NcFileData> read_exodus_nc_file(std::string_view filepath);

// Pure C++ NetCDF-3 Classic (CDF\001 / CDF\002) codec.
Status write_netcdf_classic(std::string_view filepath, const NcFileData& data);
Result<NcFileData> read_netcdf_classic(std::string_view filepath);

}  // namespace meshx::detail
