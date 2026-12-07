// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/facet/gmsh_facet.hpp"

#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace meshx {
namespace {

constexpr std::uint32_t kInvalidNode = std::numeric_limits<std::uint32_t>::max();
constexpr std::size_t kBinaryReadChunk = 65536;

struct FastNodeLookup {
  bool use_dense = false;
  std::vector<std::uint32_t> dense;
  std::unordered_map<std::uint64_t, std::uint32_t> sparse;

  void init(std::size_t expected_total, std::uint64_t max_tag) {
    if (max_tag > 0 && max_tag <= std::max<std::uint64_t>(20000000ULL, expected_total * 4ULL + 4096ULL)) {
      use_dense = true;
      dense.assign(static_cast<std::size_t>(max_tag) + 1U, kInvalidNode);
    } else {
      sparse.reserve(expected_total);
    }
  }
  void insert(std::uint64_t tag, std::uint32_t idx) {
    if (use_dense && tag < dense.size()) dense[static_cast<std::size_t>(tag)] = idx;
    else sparse[tag] = idx;
  }
  std::uint32_t find(std::uint64_t tag) const {
    if (use_dense) return (tag < dense.size()) ? dense[static_cast<std::size_t>(tag)] : kInvalidNode;
    const auto it = sparse.find(tag);
    return (it != sparse.end()) ? it->second : kInvalidNode;
  }
};

// Nodes per Gmsh element type (1..31) for fast O(1) binary block skipping.
int gmsh_element_node_count(int etype) {
  static constexpr int kTable[] = {
      0, 2, 3, 4, 4, 8, 6, 5, 3, 6, 9, 10, 27, 18, 14, 1,
      8, 20, 15, 13, 9, 10, 12, 15, 15, 21, 4, 5, 6, 20, 35, 56};
  return (etype >= 1 && etype <= 31) ? kTable[etype] : -1;
}

template <typename T>
bool read_pod(std::istream& in, T& v) {
  return static_cast<bool>(in.read(reinterpret_cast<char*>(&v), sizeof(T)));
}

void skip_ints(std::istream& in, std::size_t count) {
  for (std::size_t k = 0; k < count; ++k) {
    int tmp = 0;
    in >> tmp;
  }
}

std::string strip_quotes(std::string s) {
  const std::size_t q0 = s.find('"');
  const std::size_t q1 = s.rfind('"');
  if (q0 != std::string::npos && q1 != std::string::npos && q1 > q0) return s.substr(q0 + 1, q1 - q0 - 1);
  std::istringstream pss(s);
  pss >> s;
  return s;
}

std::size_t ensure_surface_slot(GmshMshData& data, std::unordered_map<int, std::size_t>& map,
                                int tag, int phys = 0) {
  auto [it, ins] = map.emplace(tag, data.surfaces.size());
  if (ins) data.surfaces.push_back(GmshSurfaceEntity{tag, phys, {}, {}, {}});
  return it->second;
}

std::size_t ensure_volume_slot(GmshMshData& data, std::unordered_map<int, std::size_t>& map,
                               int tag, int phys = 0) {
  auto [it, ins] = map.emplace(tag, data.volumes.size());
  if (ins) data.volumes.push_back(GmshVolumeEntity{tag, phys, {}, {}, {}, {}});
  return it->second;
}

template <typename TagT>
void push_gmsh_element(GmshMshData& data, const FastNodeLookup& node_map,
                       std::unordered_map<int, std::size_t>& surf_map,
                       std::unordered_map<int, std::size_t>& vol_map,
                       int dim, int tag, int etype, const TagT* p) {
  if (dim == 2 && (etype == 2 || etype == 9)) {
    auto& se = data.surfaces[ensure_surface_slot(data, surf_map, tag)];
    const std::uint32_t i0 = node_map.find(p[0]), i1 = node_map.find(p[1]), i2 = node_map.find(p[2]);
    if (i0 == kInvalidNode || i1 == kInvalidNode || i2 == kInvalidNode) return;
    se.tris.push_back({i0, i1, i2});
    if (etype == 9) {
      const std::uint32_t i3 = node_map.find(p[3]), i4 = node_map.find(p[4]), i5 = node_map.find(p[5]);
      if (i3 != kInvalidNode && i4 != kInvalidNode && i5 != kInvalidNode) se.tri6.push_back({i0, i1, i2, i3, i4, i5});
    }
  } else if (dim == 3 && (etype == 4 || etype == 11)) {
    auto& ve = data.volumes[ensure_volume_slot(data, vol_map, tag)];
    const std::uint32_t i0 = node_map.find(p[0]), i1 = node_map.find(p[1]), i2 = node_map.find(p[2]), i3 = node_map.find(p[3]);
    if (i0 == kInvalidNode || i1 == kInvalidNode || i2 == kInvalidNode || i3 == kInvalidNode) return;
    ve.tets.push_back({i0, i1, i2, i3});
    if (etype == 11) {
      std::array<std::uint32_t, 10> t10{i0, i1, i2, i3, 0, 0, 0, 0, 0, 0};
      for (int k = 4; k < 10; ++k) {
        t10[static_cast<std::size_t>(k)] = node_map.find(p[k]);
        if (t10[static_cast<std::size_t>(k)] == kInvalidNode) return;
      }
      ve.tet10.push_back(t10);
    }
  }
}

bool parse_physical_names(std::istream& in, GmshMshData& data) {
  std::size_t n = 0;
  if (!(in >> n)) return false;
  for (std::size_t i = 0; i < n; ++i) {
    int dim = 0, ptag = 0;
    std::string nm;
    in >> dim >> ptag;
    std::getline(in, nm);
    nm = strip_quotes(nm);
    if (dim == 2) data.phys_names_2d[ptag] = nm;
    else if (dim == 3) data.phys_names_3d[ptag] = nm;
  }
  return true;
}

Result<std::filesystem::path> convert_msh_via_gmsh_to_ascii_v4(const std::filesystem::path& src) {
  const std::string gmsh_bin = find_gmsh_executable();
  if (gmsh_bin.empty()) {
    return Result<std::filesystem::path>::err(
        ErrorCode::UnsupportedFormat,
        "Binary or legacy Gmsh .msh requires 'gmsh' installed to convert to ASCII v4.1");
  }
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const std::filesystem::path dst =
      std::filesystem::temp_directory_path() /
      ("meshx_conv_" + std::to_string(::getpid()) + "_" + std::to_string(stamp) + ".msh");
  const pid_t pid = ::fork();
  if (pid < 0) return Result<std::filesystem::path>::err(ErrorCode::IoError, "Fork failed for gmsh .msh conversion");
  if (pid == 0) {
    std::string in_s = src.string();
    std::string out_s = dst.string();
    char* const argv[] = {
        const_cast<char*>(gmsh_bin.c_str()), const_cast<char*>(in_s.c_str()),
        const_cast<char*>("-save"),         const_cast<char*>("-format"),
        const_cast<char*>("msh4"),          const_cast<char*>("-string"),
        const_cast<char*>("Mesh.Binary=0;"),const_cast<char*>("-o"),
        const_cast<char*>(out_s.c_str()),   const_cast<char*>("-v"),
        const_cast<char*>("1"),             nullptr};
    ::execvp(gmsh_bin.c_str(), argv);
    _exit(127);
  }
  int status = 0;
  ::waitpid(pid, &status, 0);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || !std::filesystem::exists(dst)) {
    std::error_code ec;
    std::filesystem::remove(dst, ec);
    return Result<std::filesystem::path>::err(ErrorCode::IoError, "Failed to convert binary .msh via gmsh");
  }
  return Result<std::filesystem::path>::ok(dst);
}

Result<GmshMshData> parse_gmsh_msh2_stream(std::ifstream& in) {
  GmshMshData data;
  std::unordered_map<std::uint64_t, std::uint32_t> node_map;
  std::unordered_map<int, std::size_t> surf_idx_by_tag, vol_idx_by_tag;
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    if (line.back() == '\r') line.pop_back();
    if (line == "$PhysicalNames") {
      if (!parse_physical_names(in, data)) break;
    } else if (line == "$Nodes") {
      std::size_t n = 0; in >> n; data.nodes.reserve(n);
      for (std::size_t i = 0; i < n; ++i) {
        std::uint64_t id = 0; Vec3 pt{}; in >> id >> pt.x >> pt.y >> pt.z;
        node_map[id] = static_cast<std::uint32_t>(data.nodes.size());
        data.nodes.push_back(pt);
      }
    } else if (line == "$Elements") {
      std::size_t n = 0; in >> n; std::getline(in, line);
      for (std::size_t i = 0; i < n; ++i) {
        std::getline(in, line);
        std::istringstream ess(line);
        std::uint64_t eid = 0; int etype = 0, ntags = 0;
        if (!(ess >> eid >> etype >> ntags)) continue;
        int phys = 0, ent = 0;
        for (int t = 0; t < ntags; ++t) {
          int tv = 0; ess >> tv;
          if (t == 0) phys = tv; else if (t == 1) ent = tv;
        }
        if (etype == 2) {
          std::uint64_t n0 = 0, n1 = 0, n2 = 0;
          if (ess >> n0 >> n1 >> n2) {
            const std::size_t si = ensure_surface_slot(data, surf_idx_by_tag, (ent != 0) ? ent : (phys != 0 ? phys : 1), phys);
            auto i0 = node_map.find(n0), i1 = node_map.find(n1), i2 = node_map.find(n2);
            if (i0 != node_map.end() && i1 != node_map.end() && i2 != node_map.end()) {
              data.surfaces[si].tris.push_back({i0->second, i1->second, i2->second});
            }
          }
        } else if (etype == 4) {
          std::uint64_t n0 = 0, n1 = 0, n2 = 0, n3 = 0;
          if (ess >> n0 >> n1 >> n2 >> n3) {
            const std::size_t vi = ensure_volume_slot(data, vol_idx_by_tag, (ent != 0) ? ent : (phys != 0 ? phys : 1), phys);
            auto i0 = node_map.find(n0), i1 = node_map.find(n1), i2 = node_map.find(n2), i3 = node_map.find(n3);
            if (i0 != node_map.end() && i1 != node_map.end() && i2 != node_map.end() && i3 != node_map.end()) {
              data.volumes[vi].tets.push_back({i0->second, i1->second, i2->second, i3->second});
            }
          }
        }
      }
    }
  }
  bool has_elems = false;
  for (const auto& s : data.surfaces) if (!s.tris.empty()) has_elems = true;
  for (const auto& v : data.volumes) if (!v.tets.empty()) has_elems = true;
  if (data.nodes.empty() || !has_elems) {
    return Result<GmshMshData>::err(ErrorCode::FacetingError, "Gmsh v2 .msh contains no triangles or tets");
  }
  return Result<GmshMshData>::ok(std::move(data));
}
Result<bool> parse_gmsh_msh4_binary_stream(
    std::ifstream& in, GmshMshData& data, FastNodeLookup& node_map,
    std::unordered_map<int, std::size_t>& surf_idx_by_tag,
    std::unordered_map<int, std::size_t>& vol_idx_by_tag) {
  std::int32_t endian_one = 0;
  if (!read_pod(in, endian_one) || endian_one != 1) return Result<bool>::ok(false);
  std::string line;
  std::getline(in, line);

  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;

    if (line == "$PhysicalNames") {
      if (!parse_physical_names(in, data)) return Result<bool>::err(ErrorCode::IoError, "Malformed $PhysicalNames");
      std::getline(in, line);
    } else if (line == "$Entities") {
      std::size_t np = 0, nc = 0, ns = 0, nv = 0;
      if (!read_pod(in, np) || !read_pod(in, nc) || !read_pod(in, ns) || !read_pod(in, nv))
        return Result<bool>::err(ErrorCode::IoError, "Malformed binary $Entities");
      auto skip_pod_ints = [&](std::size_t cnt) {
        in.seekg(static_cast<std::streamoff>(cnt * sizeof(int)), std::ios::cur);
      };
      for (std::size_t i = 0; i < np; ++i) {
        int tag = 0; double xyz[3]{}; std::size_t nphys = 0;
        read_pod(in, tag); in.read(reinterpret_cast<char*>(xyz), sizeof(xyz));
        read_pod(in, nphys); skip_pod_ints(nphys);
      }
      for (std::size_t i = 0; i < nc; ++i) {
        int tag = 0; double bb[6]{}; std::size_t nphys = 0, nb = 0;
        read_pod(in, tag); in.read(reinterpret_cast<char*>(bb), sizeof(bb));
        read_pod(in, nphys); skip_pod_ints(nphys);
        read_pod(in, nb); skip_pod_ints(nb);
      }
      for (std::size_t i = 0; i < ns; ++i) {
        GmshSurfaceEntity s; double bb[6]{}; std::size_t nphys = 0, nb = 0;
        read_pod(in, s.tag); in.read(reinterpret_cast<char*>(bb), sizeof(bb));
        s.bbox = {{bb[0], bb[1], bb[2]}, {bb[3], bb[4], bb[5]}};
        read_pod(in, nphys);
        if (nphys > 0) { read_pod(in, s.phys_tag); skip_pod_ints(nphys - 1); }
        read_pod(in, nb); skip_pod_ints(nb);
        surf_idx_by_tag[s.tag] = data.surfaces.size();
        data.surfaces.push_back(std::move(s));
      }
      for (std::size_t i = 0; i < nv; ++i) {
        GmshVolumeEntity v; double bb[6]{}; std::size_t nphys = 0, nb = 0;
        read_pod(in, v.tag); in.read(reinterpret_cast<char*>(bb), sizeof(bb));
        v.bbox = {{bb[0], bb[1], bb[2]}, {bb[3], bb[4], bb[5]}};
        read_pod(in, nphys);
        if (nphys > 0) { read_pod(in, v.phys_tag); skip_pod_ints(nphys - 1); }
        read_pod(in, nb); v.surface_tags.resize(nb);
        if (nb > 0) in.read(reinterpret_cast<char*>(v.surface_tags.data()), static_cast<std::streamsize>(nb * sizeof(int)));
        for (int& st : v.surface_tags) st = std::abs(st);
        vol_idx_by_tag[v.tag] = data.volumes.size();
        data.volumes.push_back(std::move(v));
      }
      std::getline(in, line);
    } else if (line == "$Nodes") {
      std::size_t nblocks = 0, ntotal = 0, mintag = 0, maxtag = 0;
      if (!read_pod(in, nblocks) || !read_pod(in, ntotal) || !read_pod(in, mintag) || !read_pod(in, maxtag)) {
        return Result<bool>::err(ErrorCode::IoError, "Malformed binary $Nodes");
      }
      data.nodes.reserve(ntotal);
      node_map.init(ntotal, maxtag);
      std::vector<std::size_t> tags;
      std::vector<double> coords;
      for (std::size_t b = 0; b < nblocks; ++b) {
        int dim = 0, tag = 0, param = 0; std::size_t n_in = 0;
        if (!read_pod(in, dim) || !read_pod(in, tag) || !read_pod(in, param) || !read_pod(in, n_in)) {
          return Result<bool>::err(ErrorCode::IoError, "Malformed binary $Nodes block");
        }
        tags.resize(n_in);
        const int stride = 3 + (param ? dim : 0);
        if (n_in > 0) {
          in.read(reinterpret_cast<char*>(tags.data()), static_cast<std::streamsize>(n_in * sizeof(std::size_t)));
        }
        for (std::size_t offset = 0; offset < n_in; offset += kBinaryReadChunk) {
          const std::size_t count = std::min(kBinaryReadChunk, n_in - offset);
          coords.resize(count * static_cast<std::size_t>(stride));
          in.read(reinterpret_cast<char*>(coords.data()),
                  static_cast<std::streamsize>(coords.size() * sizeof(double)));
          for (std::size_t i = 0; i < count; ++i) {
            node_map.insert(tags[offset + i], static_cast<std::uint32_t>(data.nodes.size()));
            const std::size_t off = i * static_cast<std::size_t>(stride);
            data.nodes.push_back(Vec3{coords[off], coords[off + 1], coords[off + 2]});
          }
        }
      }
      std::getline(in, line);
    } else if (line == "$Elements") {
      std::size_t nblocks = 0, ntotal = 0, mintag = 0, maxtag = 0;
      if (!read_pod(in, nblocks) || !read_pod(in, ntotal) || !read_pod(in, mintag) || !read_pod(in, maxtag)) {
        return Result<bool>::err(ErrorCode::IoError, "Malformed binary $Elements");
      }
      std::vector<std::size_t> buf;
      for (std::size_t b = 0; b < nblocks; ++b) {
        int dim = 0, tag = 0, etype = 0; std::size_t n_in = 0;
        if (!read_pod(in, dim) || !read_pod(in, tag) || !read_pod(in, etype) || !read_pod(in, n_in)) {
          return Result<bool>::err(ErrorCode::IoError, "Malformed binary $Elements block");
        }
        if ((dim == 2 && (etype == 2 || etype == 9)) || (dim == 3 && (etype == 4 || etype == 11))) {
          const std::size_t npe = static_cast<std::size_t>(gmsh_element_node_count(etype));
          const std::size_t record_size = 1 + npe;
          for (std::size_t offset = 0; offset < n_in; offset += kBinaryReadChunk) {
            const std::size_t count = std::min(kBinaryReadChunk, n_in - offset);
            buf.resize(count * record_size);
            in.read(reinterpret_cast<char*>(buf.data()),
                    static_cast<std::streamsize>(buf.size() * sizeof(std::size_t)));
            for (std::size_t i = 0; i < count; ++i) {
              push_gmsh_element(data, node_map, surf_idx_by_tag, vol_idx_by_tag,
                                dim, tag, etype, &buf[i * record_size + 1]);
            }
          }
        } else {
          const int nn = gmsh_element_node_count(etype);
          if (nn < 0) return Result<bool>::ok(false);
          in.seekg(static_cast<std::streamoff>(n_in * static_cast<std::size_t>(1 + nn) * sizeof(std::size_t)), std::ios::cur);
        }
      }
      std::getline(in, line);
    }
  }
  return Result<bool>::ok(true);
}
}  // namespace

Result<GmshMshData> parse_gmsh_msh4(std::string_view msh_path) {
  std::ifstream in{std::string(msh_path), std::ios::binary};
  if (!in) {
    return Result<GmshMshData>::err(ErrorCode::IoError,
                                    "Cannot open Gmsh .msh file: " + std::string(msh_path));
  }

  GmshMshData data;
  FastNodeLookup node_map;
  std::unordered_map<int, std::size_t> surf_idx_by_tag;
  std::unordered_map<int, std::size_t> vol_idx_by_tag;

  std::string line;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    if (line.back() == '\r') line.pop_back();

    if (line == "$MeshFormat") {
      double ver = 0.0;
      int ftype = 0, dsize = 0;
      if (!(in >> ver >> ftype >> dsize)) {
        return Result<GmshMshData>::err(ErrorCode::UnsupportedFormat, "Malformed Gmsh $MeshFormat");
      }
      if (ftype == 0 && ver >= 2.0 && ver < 4.0) {
        std::getline(in, line);
        return parse_gmsh_msh2_stream(in);
      }
      bool need_convert = (ftype != 0 || ver < 4.0);
      if (ftype == 1 && ver >= 4.0 && dsize == static_cast<int>(sizeof(std::size_t))) {
        std::getline(in, line);
        auto bin_res = parse_gmsh_msh4_binary_stream(in, data, node_map, surf_idx_by_tag, vol_idx_by_tag);
        if (bin_res.is_err()) return Result<GmshMshData>::err(bin_res.error().code, bin_res.error().message);
        if (bin_res.value()) break;
        need_convert = true;
      }
      if (need_convert) {
        in.close();
        auto conv = convert_msh_via_gmsh_to_ascii_v4(std::filesystem::path(msh_path));
        if (conv.is_err()) return Result<GmshMshData>::err(conv.error().code, conv.error().message);
        auto res = parse_gmsh_msh4(conv.value().string());
        std::error_code ec;
        std::filesystem::remove(conv.value(), ec);
        return res;
      }
      std::getline(in, line);
    } else if (line == "$PhysicalNames") {
      if (!parse_physical_names(in, data)) return Result<GmshMshData>::err(ErrorCode::IoError, "Malformed $PhysicalNames header");
    } else if (line == "$Entities") {
      std::size_t np = 0, nc = 0, ns = 0, nv = 0;
      if (!(in >> np >> nc >> ns >> nv)) return Result<GmshMshData>::err(ErrorCode::IoError, "Malformed $Entities header");
      for (std::size_t i = 0; i < np; ++i) {
        int tag = 0; double x = 0, y = 0, z = 0; std::size_t nphys = 0;
        in >> tag >> x >> y >> z >> nphys; skip_ints(in, nphys);
      }
      for (std::size_t i = 0; i < nc; ++i) {
        int tag = 0; double bb[6]{}; std::size_t nphys = 0, nb = 0;
        in >> tag >> bb[0] >> bb[1] >> bb[2] >> bb[3] >> bb[4] >> bb[5] >> nphys;
        skip_ints(in, nphys); in >> nb; skip_ints(in, nb);
      }
      for (std::size_t i = 0; i < ns; ++i) {
        GmshSurfaceEntity s; std::size_t nphys = 0, nb = 0;
        in >> s.tag >> s.bbox.lo.x >> s.bbox.lo.y >> s.bbox.lo.z
           >> s.bbox.hi.x >> s.bbox.hi.y >> s.bbox.hi.z >> nphys;
        for (std::size_t k = 0; k < nphys; ++k) { int pt = 0; in >> pt; if (k == 0) s.phys_tag = pt; }
        in >> nb; skip_ints(in, nb);
        surf_idx_by_tag[s.tag] = data.surfaces.size();
        data.surfaces.push_back(std::move(s));
      }
      for (std::size_t i = 0; i < nv; ++i) {
        GmshVolumeEntity v; std::size_t nphys = 0, nb = 0;
        in >> v.tag >> v.bbox.lo.x >> v.bbox.lo.y >> v.bbox.lo.z
           >> v.bbox.hi.x >> v.bbox.hi.y >> v.bbox.hi.z >> nphys;
        for (std::size_t k = 0; k < nphys; ++k) { int pt = 0; in >> pt; if (k == 0) v.phys_tag = pt; }
        in >> nb; v.surface_tags.resize(nb);
        for (std::size_t k = 0; k < nb; ++k) { in >> v.surface_tags[k]; v.surface_tags[k] = std::abs(v.surface_tags[k]); }
        vol_idx_by_tag[v.tag] = data.volumes.size();
        data.volumes.push_back(std::move(v));
      }
      std::getline(in, line);
    } else if (line == "$Nodes") {
      std::size_t nblocks = 0, ntotal = 0;
      std::uint64_t mintag = 0, maxtag = 0;
      if (!(in >> nblocks >> ntotal >> mintag >> maxtag)) {
        return Result<GmshMshData>::err(ErrorCode::IoError, "Malformed $Nodes header");
      }
      data.nodes.reserve(ntotal);
      node_map.init(ntotal, maxtag);
      for (std::size_t b = 0; b < nblocks; ++b) {
        int dim = 0, tag = 0, param = 0;
        std::size_t n_in = 0;
        in >> dim >> tag >> param >> n_in;
        std::vector<std::uint64_t> tags(n_in);
        for (std::size_t i = 0; i < n_in; ++i) in >> tags[i];
        for (std::size_t i = 0; i < n_in; ++i) {
          Vec3 pt{};
          in >> pt.x >> pt.y >> pt.z;
          for (int p = 0; p < (param ? dim : 0); ++p) {
            double uv = 0.0;
            in >> uv;
          }
          node_map.insert(tags[i], static_cast<std::uint32_t>(data.nodes.size()));
          data.nodes.push_back(pt);
        }
      }
      std::getline(in, line);
    } else if (line == "$Elements") {
      std::size_t nblocks = 0, ntotal = 0;
      std::uint64_t mintag = 0, maxtag = 0;
      if (!(in >> nblocks >> ntotal >> mintag >> maxtag)) {
        return Result<GmshMshData>::err(ErrorCode::IoError, "Malformed $Elements header");
      }
      for (std::size_t b = 0; b < nblocks; ++b) {
        int dim = 0, tag = 0, etype = 0;
        std::size_t n_in = 0;
        in >> dim >> tag >> etype >> n_in;
        std::string rest;
        std::getline(in, rest);
        if ((dim == 2 && (etype == 2 || etype == 9)) || (dim == 3 && (etype == 4 || etype == 11))) {
          const int npe = gmsh_element_node_count(etype);
          for (std::size_t i = 0; i < n_in; ++i) {
            std::uint64_t etag = 0, nn[10]{};
            bool ok = static_cast<bool>(in >> etag);
            for (int k = 0; k < npe && ok; ++k) ok = static_cast<bool>(in >> nn[k]);
            if (ok) push_gmsh_element(data, node_map, surf_idx_by_tag, vol_idx_by_tag, dim, tag, etype, nn);
            std::getline(in, rest);
          }
        } else {
          for (std::size_t i = 0; i < n_in; ++i) std::getline(in, rest);
        }
      }
    }
  }

  bool has_tris_or_tets = false;
  for (const auto& s : data.surfaces) if (!s.tris.empty()) has_tris_or_tets = true;
  for (const auto& v : data.volumes) if (!v.tets.empty()) has_tris_or_tets = true;
  if (data.nodes.empty() || !has_tris_or_tets) {
    return Result<GmshMshData>::err(ErrorCode::FacetingError,
                                    "Gmsh .msh contains no surface triangles or tetrahedra");
  }
  return Result<GmshMshData>::ok(std::move(data));
}

}  // namespace meshx
