// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/fem/exodus_io.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "meshx/fem/exodus_cdf.hpp"

namespace meshx {
namespace {

using detail::kExoNameLen;
using detail::kExodusTetFaces;
using TriKey = detail::ExoTriKey;
using TriKeyHash = detail::ExoTriKeyHash;

TriKey make_tri_key(std::uint32_t i0, std::uint32_t i1, std::uint32_t i2) {
  return detail::make_exo_tri_key(i0, i1, i2);
}

std::vector<char> pack_fixed_strings(const std::vector<std::string>& names, std::size_t stride) {
  std::vector<char> buf(names.size() * stride, '\0');
  for (std::size_t i = 0; i < names.size(); ++i) {
    const std::size_t n = std::min(names[i].size(), stride > 0 ? stride - 1 : 0);
    if (n > 0) std::memcpy(buf.data() + i * stride, names[i].data(), n);
  }
  return buf;
}

std::uint32_t add_dim(detail::NcFileData& nc, std::string name, std::uint32_t len) {
  const std::uint32_t id = static_cast<std::uint32_t>(nc.dims.size());
  nc.dims.push_back({std::move(name), len});
  return id;
}

struct FaceOwner {
  std::uint32_t vol_idx = 0;
  std::int32_t elem_id = 0;  // 1-based global element ID
  int side_id = 0;           // 1..4
};

}  // namespace

Status write_exodus(const FacetModel& mesh,
                    std::string_view filepath,
                    const ExodusWriteOptions& opts) {
  if (mesh.nodes.empty() || mesh.volumes.empty()) {
    return Status::err(ErrorCode::InvalidArgument,
                       "Cannot write Exodus II: FacetModel has no nodes or volumes");
  }

  detail::NcFileData nc;
  nc.global_attrs.push_back({"api_version", detail::NcType::Float, {}, {}, {8.0f}, {}});
  nc.global_attrs.push_back({"version", detail::NcType::Float, {}, {}, {8.0f}, {}});
  nc.global_attrs.push_back({"floating_point_word_size", detail::NcType::Int, {}, {8}, {}, {}});
  nc.global_attrs.push_back({"file_size", detail::NcType::Int, {}, {1}, {}, {}});
  nc.global_attrs.push_back({"int64_status", detail::NcType::Int, {}, {0}, {}, {}});
  nc.global_attrs.push_back({"maximum_name_length", detail::NcType::Int, {}, {32}, {}, {}});
  nc.global_attrs.push_back({"title", detail::NcType::Char, opts.title, {}, {}, {}});

  const std::uint32_t d_time = add_dim(nc, "time_step", 0);
  const std::uint32_t d_len_name = add_dim(nc, "len_name", kExoNameLen);
  (void)add_dim(nc, "len_string", 33);
  (void)add_dim(nc, "len_line", 81);
  (void)add_dim(nc, "four", 4);
  const std::uint32_t d_num_dim = add_dim(nc, "num_dim", 3);
  const std::uint32_t d_num_nodes =
      add_dim(nc, "num_nodes", static_cast<std::uint32_t>(mesh.nodes.size()));

  struct BlockBuild {
    std::int32_t block_id = 0;
    std::string name;
    std::string elem_type;
    std::uint32_t nodes_per_elem = 0;
    std::uint32_t num_elems = 0;
    std::vector<std::int32_t> connect;
  };
  std::vector<BlockBuild> blocks;
  std::unordered_map<TriKey, std::vector<FaceOwner>, TriKeyHash> face_owners;

  std::int32_t next_elem_id = 1;
  std::set<std::int32_t> used_block_ids;
  for (std::uint32_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    const auto& vol = mesh.volumes[vi];
    std::int32_t bid = static_cast<std::int32_t>(
        vol.block_id != 0 ? vol.block_id : (vol.global_id != 0 ? vol.global_id : (vi + 1)));
    while (used_block_ids.count(bid)) ++bid;
    used_block_ids.insert(bid);

    BlockBuild bb;
    bb.block_id = bid;
    bb.name = vol.name.empty() ? ("block_" + std::to_string(bid)) : vol.name;

    if (opts.write_tet10_when_available && mesh.elem_order == 2 && !vol.tet10.empty()) {
      bb.elem_type = "TETRA10";
      bb.nodes_per_elem = 10;
      bb.num_elems = static_cast<std::uint32_t>(vol.tet10.size());
      bb.connect.reserve(vol.tet10.size() * 10);
      for (const auto& t : vol.tet10) {
        const std::int32_t eid = next_elem_id++;
        // Gmsh TET10 swaps local edge nodes [8] (edge 2-3) and [9] (edge 1-3) vs Exodus TETRA10.
        const std::array<std::uint32_t, 10> exo_t{
            t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7], t[9], t[8]};
        for (std::uint32_t nid : exo_t) bb.connect.push_back(static_cast<std::int32_t>(nid + 1));
        for (int s = 0; s < 4; ++s) {
          const auto& lf = kExodusTetFaces[static_cast<std::size_t>(s)];
          face_owners[make_tri_key(t[lf[0]], t[lf[1]], t[lf[2]])].push_back({vi, eid, s + 1});
        }
      }
    } else if (!vol.tets.empty()) {
      bb.elem_type = "TETRA4";
      bb.nodes_per_elem = 4;
      bb.num_elems = static_cast<std::uint32_t>(vol.tets.size());
      bb.connect.reserve(vol.tets.size() * 4);
      for (const auto& t : vol.tets) {
        const std::int32_t eid = next_elem_id++;
        for (std::uint32_t nid : t) bb.connect.push_back(static_cast<std::int32_t>(nid + 1));
        for (int s = 0; s < 4; ++s) {
          const auto& lf = kExodusTetFaces[static_cast<std::size_t>(s)];
          face_owners[make_tri_key(t[lf[0]], t[lf[1]], t[lf[2]])].push_back({vi, eid, s + 1});
        }
      }
    } else {
      bb.elem_type = "TRI3";
      bb.nodes_per_elem = 3;
      for (std::uint32_t si : vol.surf_indices) {
        if (si >= mesh.surfaces.size()) continue;
        for (const auto& t : mesh.surfaces[si].tris) {
          const std::int32_t eid = next_elem_id++;
          ++bb.num_elems;
          bb.connect.push_back(static_cast<std::int32_t>(t[0] + 1));
          bb.connect.push_back(static_cast<std::int32_t>(t[1] + 1));
          bb.connect.push_back(static_cast<std::int32_t>(t[2] + 1));
          face_owners[make_tri_key(t[0], t[1], t[2])].push_back({vi, eid, 1});
        }
      }
    }
    if (bb.num_elems > 0) blocks.push_back(std::move(bb));
  }

  if (blocks.empty()) {
    return Status::err(ErrorCode::InvalidArgument, "FacetModel contains 0 elements to export");
  }

  const std::uint32_t d_num_elem =
      add_dim(nc, "num_elem", static_cast<std::uint32_t>(next_elem_id - 1));
  const std::uint32_t d_num_blks =
      add_dim(nc, "num_el_blk", static_cast<std::uint32_t>(blocks.size()));
  (void)d_num_elem;

  // Coordinates & names
  {
    detail::NcVar coor_names;
    coor_names.name = "coor_names";
    coor_names.dim_ids = {d_num_dim, d_len_name};
    coor_names.type = detail::NcType::Char;
    coor_names.char_data = pack_fixed_strings({"x", "y", "z"}, kExoNameLen);
    nc.vars.push_back(std::move(coor_names));

    detail::NcVar cx, cy, cz;
    cx.name = "coordx"; cy.name = "coordy"; cz.name = "coordz";
    cx.dim_ids = cy.dim_ids = cz.dim_ids = {d_num_nodes};
    cx.type = cy.type = cz.type = detail::NcType::Double;
    cx.double_data.resize(mesh.nodes.size());
    cy.double_data.resize(mesh.nodes.size());
    cz.double_data.resize(mesh.nodes.size());
    for (std::size_t i = 0; i < mesh.nodes.size(); ++i) {
      cx.double_data[i] = mesh.nodes[i].x;
      cy.double_data[i] = mesh.nodes[i].y;
      cz.double_data[i] = mesh.nodes[i].z;
    }
    nc.vars.push_back(std::move(cx));
    nc.vars.push_back(std::move(cy));
    nc.vars.push_back(std::move(cz));
  }

  // Element block tables
  {
    std::vector<std::int32_t> eb_ids, eb_status(blocks.size(), 1);
    std::vector<std::string> eb_names;
    for (const auto& b : blocks) {
      eb_ids.push_back(b.block_id);
      eb_names.push_back(b.name);
    }
    detail::NcVar v_id{"eb_prop1", {d_num_blks}, {{"name", detail::NcType::Char, "ID", {}, {}, {}}},
                       detail::NcType::Int, {}, std::move(eb_ids), {}, {}};
    detail::NcVar v_st{"eb_status", {d_num_blks}, {}, detail::NcType::Int, {}, std::move(eb_status), {}, {}};
    detail::NcVar v_nm{"eb_names", {d_num_blks, d_len_name}, {}, detail::NcType::Char,
                       pack_fixed_strings(eb_names, kExoNameLen), {}, {}, {}};
    nc.vars.push_back(std::move(v_id));
    nc.vars.push_back(std::move(v_st));
    nc.vars.push_back(std::move(v_nm));

    for (std::size_t bi = 0; bi < blocks.size(); ++bi) {
      const std::string idx = std::to_string(bi + 1);
      const std::uint32_t d_ne = add_dim(nc, "num_el_in_blk" + idx, blocks[bi].num_elems);
      const std::uint32_t d_nn = add_dim(nc, "num_nod_per_el" + idx, blocks[bi].nodes_per_elem);
      detail::NcVar conn;
      conn.name = "connect" + idx;
      conn.dim_ids = {d_ne, d_nn};
      conn.type = detail::NcType::Int;
      conn.attrs.push_back({"elem_type", detail::NcType::Char, blocks[bi].elem_type, {}, {}, {}});
      conn.int_data = std::move(blocks[bi].connect);
      nc.vars.push_back(std::move(conn));
    }
  }

  // Sidesets: map surface triangles -> (global elem_id, local side 1..4)
  std::unordered_map<std::uint32_t, std::size_t> surf_by_id;
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    surf_by_id[mesh.surfaces[si].global_id] = si;
  }
  struct ResolvedSideset {
    std::int32_t id = 0;
    std::string name;
    std::vector<std::int32_t> elems;
    std::vector<std::int32_t> sides;
  };
  std::vector<ResolvedSideset> r_sidesets;
  for (const auto& ss : mesh.sidesets) {
    ResolvedSideset rs;
    rs.id = static_cast<std::int32_t>(ss.id != 0 ? ss.id : (r_sidesets.size() + 1));
    rs.name = !ss.name.empty() ? ss.name : (!ss.bc_type.empty() ? ss.bc_type : ("sideset_" + std::to_string(rs.id)));
    std::set<std::pair<std::int32_t, std::int32_t>> seen;
    for (std::uint32_t sid : ss.surface_ids) {
      auto sit = surf_by_id.find(sid);
      if (sit == surf_by_id.end()) continue;
      const FacetSurface& surf = mesh.surfaces[sit->second];
      for (const auto& t : surf.tris) {
        auto fit = face_owners.find(make_tri_key(t[0], t[1], t[2]));
        if (fit == face_owners.end() || fit->second.empty()) continue;
        const FaceOwner* chosen = &fit->second.front();
        for (const auto& cand : fit->second) {
          if (static_cast<std::int32_t>(cand.vol_idx) == surf.fwd_vol) {
            chosen = &cand;
            break;
          }
        }
        if (seen.emplace(chosen->elem_id, chosen->side_id).second) {
          rs.elems.push_back(chosen->elem_id);
          rs.sides.push_back(chosen->side_id);
        }
      }
    }
    if (!rs.elems.empty()) r_sidesets.push_back(std::move(rs));
  }
  if (!r_sidesets.empty()) {
    const std::uint32_t d_ss = add_dim(nc, "num_side_sets", static_cast<std::uint32_t>(r_sidesets.size()));
    std::vector<std::int32_t> ss_ids, ss_st(r_sidesets.size(), 1);
    std::vector<std::string> ss_nms;
    for (const auto& rs : r_sidesets) { ss_ids.push_back(rs.id); ss_nms.push_back(rs.name); }
    nc.vars.push_back({"ss_prop1", {d_ss}, {{"name", detail::NcType::Char, "ID", {}, {}, {}}},
                       detail::NcType::Int, {}, std::move(ss_ids), {}, {}});
    nc.vars.push_back({"ss_status", {d_ss}, {}, detail::NcType::Int, {}, std::move(ss_st), {}, {}});
    nc.vars.push_back({"ss_names", {d_ss, d_len_name}, {}, detail::NcType::Char,
                       pack_fixed_strings(ss_nms, kExoNameLen), {}, {}, {}});
    for (std::size_t i = 0; i < r_sidesets.size(); ++i) {
      const std::string idx = std::to_string(i + 1);
      const std::uint32_t d_len =
          add_dim(nc, "num_side_ss" + idx, static_cast<std::uint32_t>(r_sidesets[i].elems.size()));
      nc.vars.push_back({"elem_ss" + idx, {d_len}, {}, detail::NcType::Int, {}, std::move(r_sidesets[i].elems), {}, {}});
      nc.vars.push_back({"side_ss" + idx, {d_len}, {}, detail::NcType::Int, {}, std::move(r_sidesets[i].sides), {}, {}});
    }
  }

  // Nodesets
  struct ResolvedNodeset {
    std::int32_t id = 0;
    std::string name;
    std::vector<std::int32_t> nodes;
  };
  std::vector<ResolvedNodeset> r_nodesets;
  for (const auto& ns : mesh.nodesets) {
    ResolvedNodeset rn;
    rn.id = static_cast<std::int32_t>(ns.id != 0 ? ns.id : (r_nodesets.size() + 1));
    rn.name = !ns.name.empty() ? ns.name : ("nodeset_" + std::to_string(rn.id));
    std::unordered_set<std::uint32_t> seen;
    for (std::uint32_t ni : ns.node_indices) {
      if (ni < mesh.nodes.size() && seen.insert(ni).second) {
        rn.nodes.push_back(static_cast<std::int32_t>(ni + 1));
      }
    }
    if (!rn.nodes.empty()) r_nodesets.push_back(std::move(rn));
  }
  if (!r_nodesets.empty()) {
    const std::uint32_t d_ns = add_dim(nc, "num_node_sets", static_cast<std::uint32_t>(r_nodesets.size()));
    std::vector<std::int32_t> ns_ids, ns_st(r_nodesets.size(), 1);
    std::vector<std::string> ns_nms;
    for (const auto& rn : r_nodesets) { ns_ids.push_back(rn.id); ns_nms.push_back(rn.name); }
    nc.vars.push_back({"ns_prop1", {d_ns}, {{"name", detail::NcType::Char, "ID", {}, {}, {}}},
                       detail::NcType::Int, {}, std::move(ns_ids), {}, {}});
    nc.vars.push_back({"ns_status", {d_ns}, {}, detail::NcType::Int, {}, std::move(ns_st), {}, {}});
    nc.vars.push_back({"ns_names", {d_ns, d_len_name}, {}, detail::NcType::Char,
                       pack_fixed_strings(ns_nms, kExoNameLen), {}, {}, {}});
    for (std::size_t i = 0; i < r_nodesets.size(); ++i) {
      const std::string idx = std::to_string(i + 1);
      const std::uint32_t d_len =
          add_dim(nc, "num_nod_ns" + idx, static_cast<std::uint32_t>(r_nodesets[i].nodes.size()));
      nc.vars.push_back({"node_ns" + idx, {d_len}, {}, detail::NcType::Int, {}, std::move(r_nodesets[i].nodes), {}, {}});
    }
  }

  nc.vars.push_back({"time_whole", {d_time}, {}, detail::NcType::Double, {}, {}, {}, {}});
  return detail::write_exodus_nc_file(filepath, nc);
}

Status write_exodus(const DagmcModel& model,
                    std::string_view filepath,
                    const ExodusWriteOptions& opts) {
  return write_exodus(model.mesh, filepath, opts);
}

}  // namespace meshx
