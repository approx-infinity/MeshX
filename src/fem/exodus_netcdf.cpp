// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/fem/exodus_cdf.hpp"

#include <algorithm>

#ifdef MESHX_HAS_NETCDF
#include <netcdf.h>
#endif

namespace meshx::detail {

ExoTriKey make_exo_tri_key(std::uint32_t i0, std::uint32_t i1, std::uint32_t i2) {
  std::array<std::uint32_t, 3> v{i0, i1, i2};
  std::sort(v.begin(), v.end());
  return {v[0], v[1], v[2]};
}

#ifdef MESHX_HAS_NETCDF
namespace {

nc_type to_nc_type(NcType t) {
  switch (t) {
    case NcType::Char:
      return NC_CHAR;
    case NcType::Int:
      return NC_INT;
    case NcType::Float:
      return NC_FLOAT;
    case NcType::Double:
      return NC_DOUBLE;
  }
  return NC_BYTE;
}

NcType from_nc_type(nc_type t) {
  switch (t) {
    case NC_CHAR:
      return NcType::Char;
    case NC_INT:
      return NcType::Int;
    case NC_FLOAT:
      return NcType::Float;
    case NC_DOUBLE:
      return NcType::Double;
    default:
      return NcType::Char;
  }
}

void write_nc_attrs(int ncid, int varid, const std::vector<NcAttr>& atts) {
  for (const auto& a : atts) {
    if (a.type == NcType::Char) {
      nc_put_att_text(ncid, varid, a.name.c_str(), a.str_val.size(), a.str_val.data());
    } else if (a.type == NcType::Int) {
      nc_put_att_int(ncid, varid, a.name.c_str(), NC_INT, a.int_vals.size(), a.int_vals.data());
    } else if (a.type == NcType::Float) {
      nc_put_att_float(ncid, varid, a.name.c_str(), NC_FLOAT, a.float_vals.size(), a.float_vals.data());
    } else {
      nc_put_att_double(ncid, varid, a.name.c_str(), NC_DOUBLE, a.double_vals.size(), a.double_vals.data());
    }
  }
}

}  // namespace

Status write_exodus_nc_file(std::string_view filepath, const NcFileData& data) {
  int ncid = 0;
  if (nc_create(std::string(filepath).c_str(), NC_64BIT_OFFSET | NC_CLOBBER, &ncid) != NC_NOERR) {
    return Status::err(ErrorCode::IoError, "NetCDF nc_create failed");
  }
  std::vector<int> dimids(data.dims.size(), 0);
  for (std::size_t i = 0; i < data.dims.size(); ++i) {
    const std::size_t dlen = (data.dims[i].length == 0) ? NC_UNLIMITED : data.dims[i].length;
    if (nc_def_dim(ncid, data.dims[i].name.c_str(), dlen, &dimids[i]) != NC_NOERR) {
      nc_close(ncid);
      return Status::err(ErrorCode::IoError, "NetCDF nc_def_dim failed");
    }
  }
  write_nc_attrs(ncid, NC_GLOBAL, data.global_attrs);

  std::vector<int> varids(data.vars.size(), 0);
  for (std::size_t vi = 0; vi < data.vars.size(); ++vi) {
    const auto& v = data.vars[vi];
    std::vector<int> vdims;
    vdims.reserve(v.dim_ids.size());
    for (std::uint32_t d : v.dim_ids) vdims.push_back(dimids[d]);
    if (nc_def_var(ncid, v.name.c_str(), to_nc_type(v.type),
                   static_cast<int>(vdims.size()), vdims.data(), &varids[vi]) != NC_NOERR) {
      nc_close(ncid);
      return Status::err(ErrorCode::IoError, "NetCDF nc_def_var failed");
    }
    write_nc_attrs(ncid, varids[vi], v.attrs);
  }
  nc_enddef(ncid);

  for (std::size_t vi = 0; vi < data.vars.size(); ++vi) {
    const auto& v = data.vars[vi];
    if (nc_var_elem_count(v, data.dims) == 0) continue;
    if (v.type == NcType::Char) nc_put_var_text(ncid, varids[vi], v.char_data.data());
    else if (v.type == NcType::Int) nc_put_var_int(ncid, varids[vi], v.int_data.data());
    else if (v.type == NcType::Float) nc_put_var_float(ncid, varids[vi], v.float_data.data());
    else nc_put_var_double(ncid, varids[vi], v.double_data.data());
  }
  nc_close(ncid);
  return Status::ok();
}

Result<NcFileData> read_exodus_nc_file(std::string_view filepath) {
  int ncid = 0;
  if (nc_open(std::string(filepath).c_str(), NC_NOWRITE, &ncid) != NC_NOERR) {
    return Result<NcFileData>::err(ErrorCode::IoError, "NetCDF nc_open failed");
  }
  int ndims = 0, nvars = 0, ngatts = 0, unlim = -1;
  nc_inq(ncid, &ndims, &nvars, &ngatts, &unlim);

  NcFileData out;
  out.dims.resize(static_cast<std::size_t>(ndims));
  for (int i = 0; i < ndims; ++i) {
    char name[NC_MAX_NAME + 1]{};
    std::size_t len = 0;
    nc_inq_dim(ncid, i, name, &len);
    out.dims[static_cast<std::size_t>(i)] = {name, (i == unlim) ? 0U : static_cast<std::uint32_t>(len)};
  }

  auto read_attrs = [&](int varid, int natts, std::vector<NcAttr>& dst) {
    dst.resize(static_cast<std::size_t>(natts));
    for (int ai = 0; ai < natts; ++ai) {
      char aname[NC_MAX_NAME + 1]{};
      nc_type at = NC_BYTE;
      std::size_t alen = 0;
      nc_inq_attname(ncid, varid, ai, aname);
      nc_inq_att(ncid, varid, aname, &at, &alen);
      NcAttr a;
      a.name = aname;
      a.type = from_nc_type(at);
      if (at == NC_CHAR) {
        a.str_val.resize(alen);
        nc_get_att_text(ncid, varid, aname, a.str_val.data());
      } else if (at == NC_INT) {
        a.int_vals.resize(alen);
        nc_get_att_int(ncid, varid, aname, a.int_vals.data());
      } else if (at == NC_FLOAT) {
        a.float_vals.resize(alen);
        nc_get_att_float(ncid, varid, aname, a.float_vals.data());
      } else if (at == NC_DOUBLE) {
        a.double_vals.resize(alen);
        nc_get_att_double(ncid, varid, aname, a.double_vals.data());
      }
      dst[static_cast<std::size_t>(ai)] = std::move(a);
    }
  };
  read_attrs(NC_GLOBAL, ngatts, out.global_attrs);

  out.vars.resize(static_cast<std::size_t>(nvars));
  for (int vi = 0; vi < nvars; ++vi) {
    char vname[NC_MAX_NAME + 1]{};
    nc_type vt = NC_BYTE;
    int vndims = 0, vnatts = 0;
    int vdimids[NC_MAX_VAR_DIMS]{};
    nc_inq_var(ncid, vi, vname, &vt, &vndims, vdimids, &vnatts);
    auto& v = out.vars[static_cast<std::size_t>(vi)];
    v.name = vname;
    v.type = from_nc_type(vt);
    for (int d = 0; d < vndims; ++d) v.dim_ids.push_back(static_cast<std::uint32_t>(vdimids[d]));
    read_attrs(vi, vnatts, v.attrs);
    const std::size_t expected = nc_var_elem_count(v, out.dims);
    if (expected == 0) continue;
    if (vt == NC_CHAR) { v.char_data.resize(expected); nc_get_var_text(ncid, vi, v.char_data.data()); }
    else if (vt == NC_INT) { v.int_data.resize(expected); nc_get_var_int(ncid, vi, v.int_data.data()); }
    else if (vt == NC_FLOAT) { v.float_data.resize(expected); nc_get_var_float(ncid, vi, v.float_data.data()); }
    else if (vt == NC_DOUBLE) { v.double_data.resize(expected); nc_get_var_double(ncid, vi, v.double_data.data()); }
  }
  nc_close(ncid);
  return Result<NcFileData>::ok(std::move(out));
}
#else
Status write_exodus_nc_file(std::string_view filepath, const NcFileData& data) {
  return write_netcdf_classic(filepath, data);
}

Result<NcFileData> read_exodus_nc_file(std::string_view filepath) {
  return read_netcdf_classic(filepath);
}
#endif

}  // namespace meshx::detail
