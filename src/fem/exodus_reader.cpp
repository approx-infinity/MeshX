// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/fem/exodus_io.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <set>
#include <unordered_map>
#include <vector>

#include "meshx/fem/exodus_cdf.hpp"

namespace meshx {
namespace {

const detail::NcVar* find_var(const detail::NcFileData& nc, std::string_view name) {
  for (const auto& v : nc.vars) {
    if (v.name == name) return &v;
  }
  return nullptr;
}

std::string find_var_char_attr(const detail::NcVar& v, std::string_view name) {
  for (const auto& a : v.attrs) {
    if (a.name == name && a.type == detail::NcType::Char) return a.str_val;
  }
  return {};
}

double nc_numeric_at(const detail::NcVar& v, std::size_t idx) {
  if (idx < v.double_data.size()) return v.double_data[idx];
  if (idx < v.float_data.size()) return static_cast<double>(v.float_data[idx]);
  if (idx < v.int_data.size()) return static_cast<double>(v.int_data[idx]);
  return 0.0;
}

std::int32_t nc_int_at(const detail::NcVar& v, std::size_t idx) {
  if (idx < v.int_data.size()) return v.int_data[idx];
  if (idx < v.double_data.size()) return static_cast<std::int32_t>(v.double_data[idx]);
  if (idx < v.float_data.size()) return static_cast<std::int32_t>(v.float_data[idx]);
  return 0;
}

std::string upper_ascii(std::string s) {
  for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

std::vector<std::string> unpack_fixed_strings(const detail::NcVar* v,
                                              std::size_t count,
                                              std::size_t stride) {
  std::vector<std::string> out(count);
  if (!v || stride == 0 || v->char_data.empty()) return out;
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t off = i * stride;
    if (off >= v->char_data.size()) break;
    const std::size_t avail = std::min(stride, v->char_data.size() - off);
    const char* p = v->char_data.data() + off;
    std::size_t len = 0;
    while (len < avail && p[len] != '\0') ++len;
    while (len > 0 && p[len - 1] == ' ') --len;
    out[i].assign(p, len);
  }
  return out;
}

}  // namespace

Result<FacetModel> read_exodus(std::string_view filepath) {
  auto ncr = detail::read_exodus_nc_file(filepath);
  if (!ncr.is_ok()) {
    return Result<FacetModel>::err(ncr.error().code, ncr.error().message);
  }
  const detail::NcFileData& nc = ncr.value();

  auto dim_len = [&](std::string_view nm) -> std::size_t {
    for (const auto& d : nc.dims) {
      if (d.name == nm) return d.length;
    }
    return 0;
  };

  const std::size_t nnodes = dim_len("num_nodes");
  if (nnodes == 0) {
    return Result<FacetModel>::err(ErrorCode::InvalidArgument, "Exodus file contains 0 nodes");
  }

  FacetModel mesh;
  mesh.nodes.resize(nnodes);
  const detail::NcVar* vx = find_var(nc, "coordx");
  const detail::NcVar* vy = find_var(nc, "coordy");
  const detail::NcVar* vz = find_var(nc, "coordz");
  if (vx && vy) {
    for (std::size_t i = 0; i < nnodes; ++i) {
      mesh.nodes[i].x = nc_numeric_at(*vx, i);
      mesh.nodes[i].y = nc_numeric_at(*vy, i);
      mesh.nodes[i].z = vz ? nc_numeric_at(*vz, i) : 0.0;
    }
  } else if (const detail::NcVar* vc = find_var(nc, "coord")) {
    const std::size_t nd = std::max<std::size_t>(1, dim_len("num_dim"));
    for (std::size_t i = 0; i < nnodes; ++i) {
      mesh.nodes[i].x = nc_numeric_at(*vc, i);
      mesh.nodes[i].y = (nd >= 2) ? nc_numeric_at(*vc, nnodes + i) : 0.0;
      mesh.nodes[i].z = (nd >= 3) ? nc_numeric_at(*vc, 2 * nnodes + i) : 0.0;
    }
  } else {
    return Result<FacetModel>::err(ErrorCode::IoError, "Exodus file missing nodal coordinates");
  }

  const std::size_t name_stride = std::max<std::size_t>(
      dim_len("len_name"), std::max<std::size_t>(dim_len("len_string"), 33));
  const std::size_t nblks = dim_len("num_el_blk");
  const detail::NcVar* eb_prop1 = find_var(nc, "eb_prop1");
  const std::vector<std::string> eb_names =
      unpack_fixed_strings(find_var(nc, "eb_names"), nblks, name_stride);

  std::vector<std::pair<std::uint32_t, std::size_t>> elem_to_tet;
  bool any_tets = false;
  bool any_tet10 = false;

  for (std::size_t bi = 0; bi < nblks; ++bi) {
    const std::string idx = std::to_string(bi + 1);
    const detail::NcVar* conn = find_var(nc, "connect" + idx);
    if (!conn || conn->dim_ids.size() != 2) continue;
    const std::size_t ne = nc.dims[conn->dim_ids[0]].length;
    const std::size_t npe = nc.dims[conn->dim_ids[1]].length;
    const std::string etype = upper_ascii(find_var_char_attr(*conn, "elem_type"));

    FacetVolume vol;
    const std::uint32_t bid = eb_prop1
                                  ? static_cast<std::uint32_t>(std::max<std::int32_t>(1, nc_int_at(*eb_prop1, bi)))
                                  : static_cast<std::uint32_t>(bi + 1);
    vol.global_id = bid;
    vol.block_id = bid;
    vol.name = (bi < eb_names.size() && !eb_names[bi].empty())
                   ? eb_names[bi]
                   : ("block_" + std::to_string(bid));
    const std::uint32_t vi = static_cast<std::uint32_t>(mesh.volumes.size());

    if (npe == 10 || etype.find("TETRA10") != std::string::npos || etype.find("TET10") != std::string::npos) {
      any_tets = true;
      any_tet10 = true;
      vol.tets.reserve(ne);
      vol.tet10.reserve(ne);
      for (std::size_t e = 0; e < ne; ++e) {
        std::array<std::uint32_t, 10> ex{};
        for (std::size_t k = 0; k < 10; ++k) {
          ex[k] = static_cast<std::uint32_t>(std::max<std::int32_t>(0, nc_int_at(*conn, e * npe + k) - 1));
        }
        vol.tets.push_back({ex[0], ex[1], ex[2], ex[3]});
        vol.tet10.push_back({ex[0], ex[1], ex[2], ex[3], ex[4], ex[5], ex[6], ex[7], ex[9], ex[8]});
        elem_to_tet.emplace_back(vi, e);
      }
    } else if (npe == 4 || etype.find("TET") != std::string::npos) {
      any_tets = true;
      vol.tets.reserve(ne);
      for (std::size_t e = 0; e < ne; ++e) {
        std::array<std::uint32_t, 4> t{};
        for (std::size_t k = 0; k < 4; ++k) {
          t[k] = static_cast<std::uint32_t>(std::max<std::int32_t>(0, nc_int_at(*conn, e * npe + k) - 1));
        }
        vol.tets.push_back(t);
        elem_to_tet.emplace_back(vi, e);
      }
    } else if (npe == 3) {
      FacetSurface surf;
      surf.global_id = static_cast<std::uint32_t>(mesh.surfaces.size() + 1);
      surf.fwd_vol = static_cast<std::int32_t>(vi);
      surf.tris.reserve(ne);
      for (std::size_t e = 0; e < ne; ++e) {
        surf.tris.push_back({
            static_cast<std::uint32_t>(std::max<std::int32_t>(0, nc_int_at(*conn, e * npe + 0) - 1)),
            static_cast<std::uint32_t>(std::max<std::int32_t>(0, nc_int_at(*conn, e * npe + 1) - 1)),
            static_cast<std::uint32_t>(std::max<std::int32_t>(0, nc_int_at(*conn, e * npe + 2) - 1)),
        });
        elem_to_tet.emplace_back(vi, e);
      }
      vol.surf_indices.push_back(static_cast<std::uint32_t>(mesh.surfaces.size()));
      mesh.surfaces.push_back(std::move(surf));
    }
    mesh.volumes.push_back(std::move(vol));
  }

  mesh.elem_order = any_tet10 ? 2 : 1;
  if (any_tets) skin_tet_volumes_to_surfaces(mesh);

  std::unordered_map<detail::ExoTriKey, std::vector<std::uint32_t>, detail::ExoTriKeyHash> tri_to_surf_id;
  for (const auto& s : mesh.surfaces) {
    for (const auto& t : s.tris) {
      tri_to_surf_id[detail::make_exo_tri_key(t[0], t[1], t[2])].push_back(s.global_id);
    }
  }

  const std::size_t nss = dim_len("num_side_sets");
  const detail::NcVar* ss_prop1 = find_var(nc, "ss_prop1");
  const std::vector<std::string> ss_names =
      unpack_fixed_strings(find_var(nc, "ss_names"), nss, name_stride);
  for (std::size_t si = 0; si < nss; ++si) {
    const std::string idx = std::to_string(si + 1);
    const detail::NcVar* v_elem = find_var(nc, "elem_ss" + idx);
    const detail::NcVar* v_side = find_var(nc, "side_ss" + idx);
    if (!v_elem || !v_side) continue;
    SidesetDef ss;
    ss.id = ss_prop1 ? static_cast<std::uint32_t>(std::max<std::int32_t>(1, nc_int_at(*ss_prop1, si)))
                     : static_cast<std::uint32_t>(si + 1);
    ss.name = (si < ss_names.size() && !ss_names[si].empty())
                  ? ss_names[si]
                  : ("sideset_" + std::to_string(ss.id));
    ss.bc_type = ss.name;

    std::set<std::uint32_t> surf_ids;
    const std::size_t count = v_elem->dim_ids.empty() ? 0 : nc.dims[v_elem->dim_ids[0]].length;
    for (std::size_t k = 0; k < count; ++k) {
      const std::size_t eid = static_cast<std::size_t>(std::max<std::int32_t>(0, nc_int_at(*v_elem, k) - 1));
      const int side = nc_int_at(*v_side, k);
      if (eid >= elem_to_tet.size() || side < 1 || side > 4) continue;
      const auto [vi, local_i] = elem_to_tet[eid];
      if (vi >= mesh.volumes.size() || local_i >= mesh.volumes[vi].tets.size()) continue;
      const auto& t = mesh.volumes[vi].tets[local_i];
      const auto& lf = detail::kExodusTetFaces[static_cast<std::size_t>(side - 1)];
      auto it = tri_to_surf_id.find(detail::make_exo_tri_key(t[lf[0]], t[lf[1]], t[lf[2]]));
      if (it != tri_to_surf_id.end()) {
        for (std::uint32_t sid : it->second) surf_ids.insert(sid);
      }
    }
    ss.surface_ids.assign(surf_ids.begin(), surf_ids.end());
    mesh.sidesets.push_back(std::move(ss));
  }

  const std::size_t nns = dim_len("num_node_sets");
  const detail::NcVar* ns_prop1 = find_var(nc, "ns_prop1");
  const std::vector<std::string> ns_names =
      unpack_fixed_strings(find_var(nc, "ns_names"), nns, name_stride);
  for (std::size_t ni = 0; ni < nns; ++ni) {
    const detail::NcVar* v_nod = find_var(nc, "node_ns" + std::to_string(ni + 1));
    if (!v_nod) continue;
    NodesetDef ns;
    ns.id = ns_prop1 ? static_cast<std::uint32_t>(std::max<std::int32_t>(1, nc_int_at(*ns_prop1, ni)))
                     : static_cast<std::uint32_t>(ni + 1);
    ns.name = (ni < ns_names.size() && !ns_names[ni].empty())
                  ? ns_names[ni]
                  : ("nodeset_" + std::to_string(ns.id));
    const std::size_t count = v_nod->dim_ids.empty() ? 0 : nc.dims[v_nod->dim_ids[0]].length;
    ns.node_indices.reserve(count);
    for (std::size_t k = 0; k < count; ++k) {
      const std::int32_t n1 = nc_int_at(*v_nod, k);
      if (n1 > 0 && static_cast<std::size_t>(n1 - 1) < mesh.nodes.size()) {
        ns.node_indices.push_back(static_cast<std::uint32_t>(n1 - 1));
      }
    }
    mesh.nodesets.push_back(std::move(ns));
  }

  return Result<FacetModel>::ok(std::move(mesh));
}

Result<DagmcModel> read_exodus_as_dagmc(std::string_view filepath) {
  auto rm = read_exodus(filepath);
  if (!rm.is_ok()) {
    return Result<DagmcModel>::err(rm.error().code, rm.error().message);
  }
  return Result<DagmcModel>::ok(make_dagmc_model(std::move(rm.value())));
}

}  // namespace meshx
