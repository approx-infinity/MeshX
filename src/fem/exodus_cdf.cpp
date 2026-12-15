// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/fem/exodus_cdf.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>

namespace meshx::detail {
namespace {

constexpr std::uint32_t kNcDimTag = 0x0000000A;
constexpr std::uint32_t kNcVarTag = 0x0000000B;
constexpr std::uint32_t kNcAttTag = 0x0000000C;

std::size_t pad4(std::size_t n) { return (n + 3U) & ~std::size_t(3U); }

std::size_t nc_type_bytes(NcType t) {
  switch (t) {
    case NcType::Char:
      return 1;
    case NcType::Int:
    case NcType::Float:
      return 4;
    case NcType::Double:
      return 8;
  }
  return 1;
}

std::size_t var_elem_count(const NcVar& v, const std::vector<NcDim>& dims) {
  if (v.dim_ids.empty()) return 1;
  std::size_t prod = 1;
  for (std::uint32_t did : v.dim_ids) {
    if (did >= dims.size() || dims[did].length == 0) return 0;
    prod *= dims[did].length;
  }
  return prod;
}

std::uint32_t var_vsize(const NcVar& v, const std::vector<NcDim>& dims) {
  std::size_t prod = 1;
  for (std::uint32_t did : v.dim_ids) {
    if (did >= dims.size() || dims[did].length == 0) continue;
    prod *= dims[did].length;
  }
  return static_cast<std::uint32_t>(pad4(prod * nc_type_bytes(v.type)));
}

class BeWriter {
 public:
  void u32(std::uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) buf_.push_back(static_cast<char>((v >> s) & 0xFFU));
  }
  void u64(std::uint64_t v) {
    for (int s = 56; s >= 0; s -= 8) buf_.push_back(static_cast<char>((v >> s) & 0xFFULL));
  }
  void str(std::string_view s) {
    u32(static_cast<std::uint32_t>(s.size()));
    buf_.insert(buf_.end(), s.begin(), s.end());
    while (buf_.size() % 4 != 0) buf_.push_back('\0');
  }
  void f32(float v) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &v, 4);
    u32(bits);
  }
  void f64(double v) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &v, 8);
    u64(bits);
  }
  void raw_padded(std::string_view s) {
    buf_.insert(buf_.end(), s.begin(), s.end());
    while (buf_.size() % 4 != 0) buf_.push_back('\0');
  }
  void pad_to(std::size_t target) {
    if (buf_.size() < target) buf_.resize(target, '\0');
  }
  std::vector<char>& data() { return buf_; }
  std::size_t size() const { return buf_.size(); }

  void write_attr_list(const std::vector<NcAttr>& atts) {
    if (atts.empty()) {
      u32(0);
      u32(0);
      return;
    }
    u32(kNcAttTag);
    u32(static_cast<std::uint32_t>(atts.size()));
    for (const auto& a : atts) {
      str(a.name);
      u32(static_cast<std::uint32_t>(a.type));
      if (a.type == NcType::Char) {
        u32(static_cast<std::uint32_t>(a.str_val.size()));
        raw_padded(a.str_val);
      } else if (a.type == NcType::Int) {
        u32(static_cast<std::uint32_t>(a.int_vals.size()));
        for (std::int32_t iv : a.int_vals) u32(static_cast<std::uint32_t>(iv));
      } else if (a.type == NcType::Float) {
        u32(static_cast<std::uint32_t>(a.float_vals.size()));
        for (float fv : a.float_vals) f32(fv);
      } else {
        u32(static_cast<std::uint32_t>(a.double_vals.size()));
        for (double dv : a.double_vals) f64(dv);
      }
    }
  }

 private:
  std::vector<char> buf_;
};

class BeReader {
 public:
  explicit BeReader(const std::vector<char>& b) : buf_(b) {}

  bool ok() const { return ok_; }
  std::size_t pos() const { return pos_; }
  void seek(std::size_t p) {
    if (p > buf_.size()) ok_ = false;
    else pos_ = p;
  }

  std::uint32_t u32() {
    if (pos_ + 4 > buf_.size()) {
      ok_ = false;
      return 0;
    }
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i) {
      v = (v << 8) | static_cast<unsigned char>(buf_[pos_++]);
    }
    return v;
  }

  std::uint64_t u64() {
    if (pos_ + 8 > buf_.size()) {
      ok_ = false;
      return 0;
    }
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
      v = (v << 8) | static_cast<unsigned char>(buf_[pos_++]);
    }
    return v;
  }

  float f32() {
    const std::uint32_t bits = u32();
    float v = 0.0f;
    std::memcpy(&v, &bits, 4);
    return v;
  }

  double f64() {
    const std::uint64_t bits = u64();
    double v = 0.0;
    std::memcpy(&v, &bits, 8);
    return v;
  }

  std::string str() {
    const std::uint32_t len = u32();
    const std::size_t plen = pad4(len);
    if (!ok_ || pos_ + plen > buf_.size()) {
      ok_ = false;
      return {};
    }
    std::string out(buf_.data() + pos_, len);
    pos_ += plen;
    return out;
  }

  std::vector<char> bytes_padded(std::size_t count) {
    const std::size_t plen = pad4(count);
    if (!ok_ || pos_ + plen > buf_.size()) {
      ok_ = false;
      return {};
    }
    std::vector<char> out(buf_.data() + pos_, buf_.data() + pos_ + count);
    pos_ += plen;
    return out;
  }

  bool read_attr_list(std::vector<NcAttr>& out) {
    const std::uint32_t tag = u32();
    const std::uint32_t cnt = u32();
    if (!ok_) return false;
    if (tag == 0 && cnt == 0) return true;
    if (tag != kNcAttTag) return false;
    out.resize(cnt);
    for (std::uint32_t i = 0; i < cnt; ++i) {
      out[i].name = str();
      out[i].type = static_cast<NcType>(u32());
      const std::uint32_t ne = u32();
      if (!ok_) return false;
      if (out[i].type == NcType::Char) {
        auto b = bytes_padded(ne);
        out[i].str_val.assign(b.begin(), b.end());
      } else if (out[i].type == NcType::Int) {
        out[i].int_vals.resize(ne);
        for (std::uint32_t j = 0; j < ne; ++j) {
          out[i].int_vals[j] = static_cast<std::int32_t>(u32());
        }
      } else if (out[i].type == NcType::Float) {
        out[i].float_vals.resize(ne);
        for (std::uint32_t j = 0; j < ne; ++j) out[i].float_vals[j] = f32();
      } else if (out[i].type == NcType::Double) {
        out[i].double_vals.resize(ne);
        for (std::uint32_t j = 0; j < ne; ++j) out[i].double_vals[j] = f64();
      } else {
        bytes_padded(ne);
      }
    }
    return ok_;
  }

 private:
  const std::vector<char>& buf_;
  std::size_t pos_ = 0;
  bool ok_ = true;
};

}  // namespace

std::size_t nc_var_elem_count(const NcVar& v, const std::vector<NcDim>& dims) {
  return var_elem_count(v, dims);
}

Status write_netcdf_classic(std::string_view filepath, const NcFileData& data) {
  BeWriter hdr;
  hdr.data().push_back('C');
  hdr.data().push_back('D');
  hdr.data().push_back('F');
  hdr.data().push_back('\002');  // 64-bit offset classic format
  hdr.u32(0);                    // numrecs = 0

  if (data.dims.empty()) {
    hdr.u32(0);
    hdr.u32(0);
  } else {
    hdr.u32(kNcDimTag);
    hdr.u32(static_cast<std::uint32_t>(data.dims.size()));
    for (const auto& d : data.dims) {
      hdr.str(d.name);
      hdr.u32(d.length);
    }
  }

  hdr.write_attr_list(data.global_attrs);

  std::vector<std::size_t> begin_patch_pos;
  std::vector<std::uint64_t> var_offsets(data.vars.size(), 0);
  if (data.vars.empty()) {
    hdr.u32(0);
    hdr.u32(0);
  } else {
    hdr.u32(kNcVarTag);
    hdr.u32(static_cast<std::uint32_t>(data.vars.size()));
    for (const auto& v : data.vars) {
      hdr.str(v.name);
      hdr.u32(static_cast<std::uint32_t>(v.dim_ids.size()));
      for (std::uint32_t did : v.dim_ids) hdr.u32(did);
      hdr.write_attr_list(v.attrs);
      hdr.u32(static_cast<std::uint32_t>(v.type));
      hdr.u32(var_vsize(v, data.dims));
      begin_patch_pos.push_back(hdr.size());
      hdr.u64(0);
    }
  }

  // Write variable payloads starting immediately after header.
  std::uint64_t cur_offset = hdr.size();
  BeWriter body;
  for (std::size_t vi = 0; vi < data.vars.size(); ++vi) {
    const auto& v = data.vars[vi];
    var_offsets[vi] = cur_offset + body.size();
    const std::size_t expected = var_elem_count(v, data.dims);
    if (expected == 0) continue;
    if (v.type == NcType::Char) {
      std::string s(v.char_data.begin(), v.char_data.end());
      s.resize(expected, '\0');
      body.raw_padded(s);
    } else if (v.type == NcType::Int) {
      for (std::size_t i = 0; i < expected; ++i) {
        const std::int32_t val = (i < v.int_data.size()) ? v.int_data[i] : 0;
        body.u32(static_cast<std::uint32_t>(val));
      }
    } else if (v.type == NcType::Float) {
      for (std::size_t i = 0; i < expected; ++i) {
        body.f32(i < v.float_data.size() ? v.float_data[i] : 0.0f);
      }
    } else {
      for (std::size_t i = 0; i < expected; ++i) {
        body.f64(i < v.double_data.size() ? v.double_data[i] : 0.0);
      }
    }
  }

  for (std::size_t vi = 0; vi < begin_patch_pos.size(); ++vi) {
    const std::size_t p = begin_patch_pos[vi];
    const std::uint64_t off = var_offsets[vi];
    for (int b = 0; b < 8; ++b) {
      hdr.data()[p + static_cast<std::size_t>(b)] =
          static_cast<char>((off >> (56 - 8 * b)) & 0xFFULL);
    }
  }

  std::ofstream out{std::string(filepath), std::ios::binary};
  if (!out) {
    return Status::err(ErrorCode::IoError, "Cannot create Exodus II NetCDF file");
  }
  out.write(hdr.data().data(), static_cast<std::streamsize>(hdr.data().size()));
  out.write(body.data().data(), static_cast<std::streamsize>(body.data().size()));
  if (!out) {
    return Status::err(ErrorCode::IoError, "Failed while writing Exodus II NetCDF file");
  }
  return Status::ok();
}

Result<NcFileData> read_netcdf_classic(std::string_view filepath) {
  std::ifstream in{std::string(filepath), std::ios::binary | std::ios::ate};
  if (!in) {
    return Result<NcFileData>::err(ErrorCode::IoError, "Cannot open Exodus II file");
  }
  const std::streamsize fsize = in.tellg();
  if (fsize < 16) {
    return Result<NcFileData>::err(ErrorCode::InvalidArgument, "File too small to be NetCDF Classic");
  }
  in.seekg(0);
  std::vector<char> bytes(static_cast<std::size_t>(fsize));
  if (!in.read(bytes.data(), fsize)) {
    return Result<NcFileData>::err(ErrorCode::IoError, "Failed reading Exodus II file");
  }
  if (bytes[0] != 'C' || bytes[1] != 'D' || bytes[2] != 'F' ||
      (bytes[3] != 1 && bytes[3] != 2)) {
    return Result<NcFileData>::err(ErrorCode::InvalidArgument,
                                   "Not a NetCDF Classic CDF-1/CDF-2 Exodus II file");
  }
  const bool is_64 = (bytes[3] == 2);
  BeReader rd(bytes);
  rd.seek(4);
  (void)rd.u32();  // numrecs

  NcFileData out;
  const std::uint32_t dim_tag = rd.u32();
  const std::uint32_t ndims = rd.u32();
  if (dim_tag == kNcDimTag) {
    out.dims.resize(ndims);
    for (std::uint32_t i = 0; i < ndims; ++i) {
      out.dims[i].name = rd.str();
      out.dims[i].length = rd.u32();
    }
  } else if (dim_tag != 0 || ndims != 0) {
    return Result<NcFileData>::err(ErrorCode::IoError, "Malformed NetCDF dimension table");
  }

  if (!rd.read_attr_list(out.global_attrs)) {
    return Result<NcFileData>::err(ErrorCode::IoError, "Malformed NetCDF global attributes");
  }

  const std::uint32_t var_tag = rd.u32();
  const std::uint32_t nvars = rd.u32();
  std::vector<std::uint64_t> begins;
  if (var_tag == kNcVarTag) {
    out.vars.resize(nvars);
    begins.resize(nvars, 0);
    for (std::uint32_t i = 0; i < nvars; ++i) {
      auto& v = out.vars[i];
      v.name = rd.str();
      const std::uint32_t vdims = rd.u32();
      v.dim_ids.resize(vdims);
      for (std::uint32_t d = 0; d < vdims; ++d) v.dim_ids[d] = rd.u32();
      if (!rd.read_attr_list(v.attrs)) {
        return Result<NcFileData>::err(ErrorCode::IoError, "Malformed NetCDF variable attributes");
      }
      v.type = static_cast<NcType>(rd.u32());
      (void)rd.u32();  // vsize
      begins[i] = is_64 ? rd.u64() : static_cast<std::uint64_t>(rd.u32());
    }
  } else if (var_tag != 0 || nvars != 0) {
    return Result<NcFileData>::err(ErrorCode::IoError, "Malformed NetCDF variable table");
  }

  for (std::size_t vi = 0; vi < out.vars.size(); ++vi) {
    auto& v = out.vars[vi];
    const std::size_t expected = var_elem_count(v, out.dims);
    if (expected == 0) continue;
    rd.seek(static_cast<std::size_t>(begins[vi]));
    if (!rd.ok()) {
      return Result<NcFileData>::err(ErrorCode::IoError, "Out-of-bounds NetCDF variable offset");
    }
    if (v.type == NcType::Char) {
      v.char_data = rd.bytes_padded(expected);
    } else if (v.type == NcType::Int) {
      v.int_data.resize(expected);
      for (std::size_t i = 0; i < expected; ++i) v.int_data[i] = static_cast<std::int32_t>(rd.u32());
    } else if (v.type == NcType::Float) {
      v.float_data.resize(expected);
      for (std::size_t i = 0; i < expected; ++i) v.float_data[i] = rd.f32();
    } else if (v.type == NcType::Double) {
      v.double_data.resize(expected);
      for (std::size_t i = 0; i < expected; ++i) v.double_data[i] = rd.f64();
    }
    if (!rd.ok()) {
      return Result<NcFileData>::err(ErrorCode::IoError, "Truncated NetCDF variable payload");
    }
  }
  return Result<NcFileData>::ok(std::move(out));
}

}  // namespace meshx::detail
