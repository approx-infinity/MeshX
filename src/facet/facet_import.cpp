// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/facet/facet_import.hpp"
#include "meshx/facet/gmsh_facet.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <queue>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace meshx {
namespace {

struct QuantKey {
  std::int64_t x, y, z;
  bool operator==(const QuantKey& o) const = default;
};

struct QuantHash {
  std::size_t operator()(const QuantKey& k) const noexcept {
    std::uint64_t h = static_cast<std::uint64_t>(k.x) * 73856093ULL;
    h ^= static_cast<std::uint64_t>(k.y) * 19349663ULL;
    h ^= static_cast<std::uint64_t>(k.z) * 83492791ULL;
    return static_cast<std::size_t>(h);
  }
};

class VertexWelder {
 public:
  VertexWelder(std::vector<Vec3>& nodes, double tol)
      : nodes_(nodes), tol_(std::max(1e-12, tol)), tol2_(tol_ * tol_),
        inv_cell_(0.5 / tol_) {}

  std::uint32_t insert(Vec3 p) {
    const std::int64_t gx = static_cast<std::int64_t>(std::llround(p.x * inv_cell_));
    const std::int64_t gy = static_cast<std::int64_t>(std::llround(p.y * inv_cell_));
    const std::int64_t gz = static_cast<std::int64_t>(std::llround(p.z * inv_cell_));
    for (std::int64_t dx = -1; dx <= 1; ++dx) {
      for (std::int64_t dy = -1; dy <= 1; ++dy) {
        for (std::int64_t dz = -1; dz <= 1; ++dz) {
          auto it = grid_.find(QuantKey{gx + dx, gy + dy, gz + dz});
          if (it == grid_.end()) continue;
          for (std::uint32_t idx : it->second) {
            if (length_sq(nodes_[idx] - p) <= tol2_) return idx;
          }
        }
      }
    }
    const std::uint32_t id = static_cast<std::uint32_t>(nodes_.size());
    nodes_.push_back(p);
    grid_[QuantKey{gx, gy, gz}].push_back(id);
    return id;
  }

 private:
  std::vector<Vec3>& nodes_;
  double tol_;
  double tol2_;
  double inv_cell_;
  std::unordered_map<QuantKey, std::vector<std::uint32_t>, QuantHash> grid_;
};

struct RawMesh {
  std::vector<Vec3> verts;
  std::vector<std::array<std::uint32_t, 3>> tris;
};

bool parse_stl_binary(const std::string& path, RawMesh& out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  in.seekg(0, std::ios::end);
  const std::streamoff size = in.tellg();
  if (size < 84) return false;
  in.seekg(80, std::ios::beg);

  std::uint32_t n_tris = 0;
  in.read(reinterpret_cast<char*>(&n_tris), 4);
  if (static_cast<std::streamoff>(84ULL + n_tris * 50ULL) != size) {
    return false;
  }

  out.verts.reserve(n_tris * 3);
  out.tris.reserve(n_tris);
  for (std::uint32_t i = 0; i < n_tris; ++i) {
    float buf[12];
    std::uint16_t attr = 0;
    in.read(reinterpret_cast<char*>(buf), 48);
    in.read(reinterpret_cast<char*>(&attr), 2);
    const std::uint32_t base = static_cast<std::uint32_t>(out.verts.size());
    out.verts.push_back({buf[3], buf[4], buf[5]});
    out.verts.push_back({buf[6], buf[7], buf[8]});
    out.verts.push_back({buf[9], buf[10], buf[11]});
    out.tris.push_back({base, base + 1, base + 2});
  }
  return true;
}

bool parse_stl_ascii(const std::string& path, RawMesh& out) {
  std::ifstream in(path);
  if (!in) return false;
  std::string line;
  std::array<Vec3, 3> v{};
  int vi = 0;
  while (std::getline(in, line)) {
    std::istringstream iss(line);
    std::string tok;
    iss >> tok;
    if (tok == "vertex") {
      double x = 0, y = 0, z = 0;
      if (iss >> x >> y >> z) {
        v[vi++] = {x, y, z};
        if (vi == 3) {
          const std::uint32_t base = static_cast<std::uint32_t>(out.verts.size());
          out.verts.push_back(v[0]);
          out.verts.push_back(v[1]);
          out.verts.push_back(v[2]);
          out.tris.push_back({base, base + 1, base + 2});
          vi = 0;
        }
      }
    }
  }
  return !out.tris.empty();
}

bool parse_obj(const std::string& path, RawMesh& out) {
  std::ifstream in(path);
  if (!in) return false;
  std::string line;
  while (std::getline(in, line)) {
    std::istringstream iss(line);
    std::string tok;
    iss >> tok;
    if (tok == "v") {
      double x = 0, y = 0, z = 0;
      if (iss >> x >> y >> z) out.verts.push_back({x, y, z});
    } else if (tok == "f") {
      std::vector<std::uint32_t> face;
      std::string vstr;
      while (iss >> vstr) {
        const std::size_t slash = vstr.find('/');
        const int idx = std::stoi(vstr.substr(0, slash));
        const int resolved = (idx > 0) ? (idx - 1) : (static_cast<int>(out.verts.size()) + idx);
        if (resolved >= 0 && static_cast<std::size_t>(resolved) < out.verts.size()) {
          face.push_back(static_cast<std::uint32_t>(resolved));
        }
      }
      for (std::size_t i = 1; i + 1 < face.size(); ++i) {
        out.tris.push_back({face[0], face[i], face[i + 1]});
      }
    }
  }
  return !out.tris.empty();
}

bool parse_off(const std::string& path, RawMesh& out) {
  std::ifstream in(path);
  if (!in) return false;
  std::string header;
  in >> header;
  if (header != "OFF") return false;
  std::size_t nv = 0, nf = 0, ne = 0;
  if (!(in >> nv >> nf >> ne)) return false;
  out.verts.resize(nv);
  for (std::size_t i = 0; i < nv; ++i) {
    in >> out.verts[i].x >> out.verts[i].y >> out.verts[i].z;
  }
  for (std::size_t i = 0; i < nf; ++i) {
    std::size_t k = 0;
    in >> k;
    std::vector<std::uint32_t> face(k);
    for (std::size_t j = 0; j < k; ++j) in >> face[j];
    for (std::size_t j = 1; j + 1 < k; ++j) {
      out.tris.push_back({face[0], face[j], face[j + 1]});
    }
  }
  return !out.tris.empty();
}

bool parse_ply_ascii(const std::string& path, RawMesh& out) {
  std::ifstream in(path);
  if (!in) return false;
  std::string line;
  std::size_t nv = 0, nf = 0;
  while (std::getline(in, line)) {
    std::istringstream iss(line);
    std::string a, b;
    iss >> a;
    if (a == "element") {
      iss >> b;
      if (b == "vertex") iss >> nv;
      if (b == "face") iss >> nf;
    } else if (a == "end_header") {
      break;
    }
  }
  out.verts.resize(nv);
  for (std::size_t i = 0; i < nv; ++i) {
    if (!std::getline(in, line)) return false;
    std::istringstream iss(line);
    iss >> out.verts[i].x >> out.verts[i].y >> out.verts[i].z;
  }
  for (std::size_t i = 0; i < nf; ++i) {
    if (!std::getline(in, line)) return false;
    std::istringstream iss(line);
    std::size_t k = 0;
    iss >> k;
    std::vector<std::uint32_t> face(k);
    for (std::size_t j = 0; j < k; ++j) iss >> face[j];
    for (std::size_t j = 1; j + 1 < k; ++j) {
      out.tris.push_back({face[0], face[j], face[j + 1]});
    }
  }
  return !out.tris.empty();
}

bool parse_vtk_ascii(const std::string& path, RawMesh& out) {
  std::ifstream in(path);
  if (!in) return false;
  std::string tok;
  while (in >> tok) {
    if (tok == "POINTS") {
      std::size_t n_pts = 0;
      std::string dtype;
      if (!(in >> n_pts >> dtype)) return false;
      out.verts.resize(n_pts);
      for (std::size_t i = 0; i < n_pts; ++i) {
        if (!(in >> out.verts[i].x >> out.verts[i].y >> out.verts[i].z)) return false;
      }
    } else if (tok == "POLYGONS" || tok == "CELLS") {
      std::size_t n_cells = 0, total_ints = 0;
      if (!(in >> n_cells >> total_ints)) return false;
      for (std::size_t i = 0; i < n_cells; ++i) {
        std::size_t k = 0;
        if (!(in >> k)) return false;
        std::vector<std::uint32_t> cell(k);
        for (std::size_t j = 0; j < k; ++j) in >> cell[j];
        if (k >= 3) {
          for (std::size_t j = 1; j + 1 < k; ++j) {
            if (cell[0] < out.verts.size() && cell[j] < out.verts.size() &&
                cell[j + 1] < out.verts.size()) {
              out.tris.push_back({cell[0], cell[j], cell[j + 1]});
            }
          }
        }
      }
    }
  }
  return !out.tris.empty();
}

std::string lower_ext(std::string_view path) {
  std::string ext = std::filesystem::path(path).extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}

}  // namespace

Result<FacetModel> import_faceted_file(std::string_view filepath,
                                       const FacetImportOptions& opts) {
  const std::string path_str(filepath);
  if (!std::filesystem::exists(path_str)) {
    return Result<FacetModel>::err(ErrorCode::IoError,
                                   "File does not exist: " + path_str);
  }

  const std::string ext = lower_ext(filepath);
  if (ext == ".msh") {
    auto mres = parse_gmsh_msh4(path_str);
    if (mres.is_err()) {
      return Result<FacetModel>::err(mres.error().code, mres.error().message);
    }
    GmshMshData& msh = mres.value();
    const double scale = unit_scale_factor(opts.source_unit, opts.working_unit);
    FacetModel model;
    VertexWelder welder(model.nodes, opts.weld_tol);
    std::vector<std::uint32_t> nremap(msh.nodes.size());
    for (std::size_t i = 0; i < msh.nodes.size(); ++i) {
      nremap[i] = welder.insert(msh.nodes[i] * scale);
    }
    if (!msh.volumes.empty()) {
      std::unordered_map<int, std::size_t> sidx_by_tag;
      for (const auto& gs : msh.surfaces) {
        if (gs.tris.empty()) continue;
        FacetSurface fs;
        fs.global_id = static_cast<std::uint32_t>(model.surfaces.size() + 1);
        if (auto it = msh.phys_names_2d.find(gs.phys_tag); it != msh.phys_names_2d.end()) {
          const std::string& nm = it->second;
          fs.bc = (nm.rfind("boundary:", 0) == 0) ? nm.substr(9) : nm;
        }
        for (const auto& t : gs.tris) {
          const std::uint32_t a = nremap[t[0]], b = nremap[t[1]], c = nremap[t[2]];
          if (a != b && b != c && c != a) fs.tris.push_back({a, b, c});
        }
        if (!fs.tris.empty()) {
          sidx_by_tag[gs.tag] = model.surfaces.size();
          model.surfaces.push_back(std::move(fs));
        }
      }
      for (const auto& gv : msh.volumes) {
        FacetVolume fv;
        const std::uint32_t vi = static_cast<std::uint32_t>(model.volumes.size());
        fv.global_id = vi + 1;
        fv.name = "Vol_" + std::to_string(fv.global_id);
        if (auto it = msh.phys_names_3d.find(gv.phys_tag); it != msh.phys_names_3d.end() && !it->second.empty()) {
          const std::string& nm = it->second;
          fv.material = (nm.rfind("mat:", 0) == 0) ? nm.substr(4) : nm;
          fv.name = fv.material;
        }
        for (int stag : gv.surface_tags) {
          if (auto sit = sidx_by_tag.find(stag); sit != sidx_by_tag.end()) {
            const std::uint32_t si = static_cast<std::uint32_t>(sit->second);
            fv.surf_indices.push_back(si);
            FacetSurface& surf = model.surfaces[si];
            if (surf.fwd_vol < 0) surf.fwd_vol = static_cast<std::int32_t>(vi);
            else if (surf.rev_vol < 0 && surf.fwd_vol != static_cast<std::int32_t>(vi)) {
              surf.rev_vol = static_cast<std::int32_t>(vi);
            }
          }
        }
        for (const auto& tet : gv.tets) {
          fv.tets.push_back({nremap[tet[0]], nremap[tet[1]], nremap[tet[2]], nremap[tet[3]]});
        }
        if (!fv.surf_indices.empty() || !fv.tets.empty()) {
          model.volumes.push_back(std::move(fv));
          if (!model.volumes.back().surf_indices.empty() && volume_signed_volume(model, vi) < 0.0) {
            for (std::uint32_t si : model.volumes[vi].surf_indices) {
              if (model.surfaces[si].rev_vol < 0) {
                for (auto& t : model.surfaces[si].tris) std::swap(t[1], t[2]);
              }
            }
          }
        }
      }
      bool need_skin = false;
      for (const auto& v : model.volumes) {
        if (v.surf_indices.empty() && !v.tets.empty()) { need_skin = true; break; }
      }
      if (need_skin || (model.surfaces.empty() && total_tetrahedra(model) > 0)) {
        skin_tet_volumes_to_surfaces(model);
      }
      if (!model.volumes.empty()) return Result<FacetModel>::ok(std::move(model));
    }
    RawMesh msh_flat;
    msh_flat.verts = std::move(msh.nodes);
    for (const auto& gs : msh.surfaces) msh_flat.tris.insert(msh_flat.tris.end(), gs.tris.begin(), gs.tris.end());
    if (msh_flat.tris.empty()) {
      return Result<FacetModel>::err(ErrorCode::IoError, "No triangles in .msh file: " + path_str);
    }
    FacetModel flat_out;
    VertexWelder fwelder(flat_out.nodes, opts.weld_tol);
    std::vector<std::uint32_t> fvmap(msh_flat.verts.size());
    for (std::size_t i = 0; i < msh_flat.verts.size(); ++i) fvmap[i] = fwelder.insert(msh_flat.verts[i] * scale);
    FacetSurface s; s.global_id = 1; s.fwd_vol = 0;
    for (const auto& t : msh_flat.tris) {
      const std::uint32_t a = fvmap[t[0]], b = fvmap[t[1]], c = fvmap[t[2]];
      if (a != b && b != c && c != a) s.tris.push_back({a, b, c});
    }
    flat_out.surfaces.push_back(std::move(s));
    flat_out.volumes.push_back(FacetVolume{1, "Gmsh_Shell", "", {0}, {}, 0, {}});
    if (volume_signed_volume(flat_out, 0) < 0.0) {
      for (auto& t : flat_out.surfaces[0].tris) std::swap(t[1], t[2]);
    }
    return Result<FacetModel>::ok(std::move(flat_out));
  }

  RawMesh raw;
  bool ok = false;
  if (ext == ".stl") {
    ok = parse_stl_binary(path_str, raw) || parse_stl_ascii(path_str, raw);
  } else if (ext == ".obj") {
    ok = parse_obj(path_str, raw);
  } else if (ext == ".off") {
    ok = parse_off(path_str, raw);
  } else if (ext == ".ply") {
    ok = parse_ply_ascii(path_str, raw);
  } else if (ext == ".vtk") {
    ok = parse_vtk_ascii(path_str, raw);
  } else {
    return Result<FacetModel>::err(ErrorCode::UnsupportedFormat,
                                   "Unsupported faceted format: " + ext);
  }

  if (!ok || raw.tris.empty()) {
    return Result<FacetModel>::err(ErrorCode::IoError,
                                   "Failed to parse triangles from: " + path_str);
  }

  const double scale = unit_scale_factor(opts.source_unit, opts.working_unit);
  FacetModel model;
  VertexWelder welder(model.nodes, opts.weld_tol);

  std::vector<std::uint32_t> vmap(raw.verts.size());
  for (std::size_t i = 0; i < raw.verts.size(); ++i) {
    vmap[i] = welder.insert(raw.verts[i] * scale);
  }

  std::vector<std::array<std::uint32_t, 3>> welded_tris;
  welded_tris.reserve(raw.tris.size());
  for (const auto& t : raw.tris) {
    const std::uint32_t a = vmap[t[0]];
    const std::uint32_t b = vmap[t[1]];
    const std::uint32_t c = vmap[t[2]];
    if (a != b && b != c && c != a) {
      welded_tris.push_back({a, b, c});
    }
  }

  // Split into connected triangle components (one volume per shell).
  std::vector<std::vector<std::uint32_t>> node_tris(model.nodes.size());
  for (std::uint32_t ti = 0; ti < welded_tris.size(); ++ti) {
    for (int k = 0; k < 3; ++k) {
      node_tris[welded_tris[ti][k]].push_back(ti);
    }
  }

  std::vector<bool> visited(welded_tris.size(), false);
  for (std::uint32_t start = 0; start < welded_tris.size(); ++start) {
    if (visited[start]) continue;
    std::queue<std::uint32_t> q;
    q.push(start);
    visited[start] = true;

    FacetSurface surf;
    surf.global_id = static_cast<std::uint32_t>(model.surfaces.size() + 1);
    surf.fwd_vol = static_cast<std::int32_t>(model.volumes.size());
    while (!q.empty()) {
      const std::uint32_t ti = q.front();
      q.pop();
      surf.tris.push_back(welded_tris[ti]);
      for (int k = 0; k < 3; ++k) {
        for (std::uint32_t nb : node_tris[welded_tris[ti][k]]) {
          if (!visited[nb]) {
            visited[nb] = true;
            q.push(nb);
          }
        }
      }
    }

    const std::uint32_t si = static_cast<std::uint32_t>(model.surfaces.size());
    const std::uint32_t vi = static_cast<std::uint32_t>(model.volumes.size());
    model.surfaces.push_back(std::move(surf));
    FacetVolume vol;
    vol.global_id = vi + 1;
    vol.name = "Shell_" + std::to_string(vi + 1);
    vol.surf_indices.push_back(si);
    model.volumes.push_back(std::move(vol));

    // Ensure outward orientation (positive signed volume).
    if (volume_signed_volume(model, vi) < 0.0) {
      for (auto& t : model.surfaces[si].tris) {
        std::swap(t[1], t[2]);
      }
    }
  }

  return Result<FacetModel>::ok(std::move(model));
}

}  // namespace meshx
