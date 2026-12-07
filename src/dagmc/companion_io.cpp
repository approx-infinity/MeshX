// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/dagmc/companion_io.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "meshx/core/predicates.hpp"

namespace meshx {

Status write_vtk(const DagmcModel& model, std::string_view filepath) {
  const FacetModel& mesh = model.mesh;
  std::ofstream out{std::string(filepath)};
  if (!out) {
    return Status::err(ErrorCode::IoError, "Cannot create VTK file");
  }

  std::unordered_map<std::string, int> mat_to_id;
  int next_mat = 1;
  for (const auto& v : mesh.volumes) {
    if (!mat_to_id.count(v.material)) mat_to_id[v.material] = next_mat++;
  }

  std::size_t total_tris = 0;
  for (const auto& s : mesh.surfaces) total_tris += s.tris.size();
  const std::size_t total_tets = total_tetrahedra(mesh);
  const bool has_tets = (total_tets > 0);
  const std::size_t total_cells = total_tris + total_tets;

  out << "# vtk DataFile Version 3.0\n";
  out << (has_tets ? "meshx conformal surface + volume mesh\n"
                   : "meshx surface mesh\n");
  out << "ASCII\n";
  out << (has_tets ? "DATASET UNSTRUCTURED_GRID\n" : "DATASET POLYDATA\n");
  out << "POINTS " << mesh.nodes.size() << " double\n";
  out << std::setprecision(12);
  for (const Vec3& p : mesh.nodes) out << p.x << " " << p.y << " " << p.z << "\n";

  const std::size_t cell_ints = (total_tris * 4) + (total_tets * 5);
  out << (has_tets ? "CELLS " : "POLYGONS ") << total_cells << " " << cell_ints << "\n";

  std::vector<int> cell_surf, cell_vol, cell_mat, cell_block, cell_types;
  std::vector<double> cell_sj, cell_ar;
  cell_surf.reserve(total_cells);
  cell_vol.reserve(total_cells);
  cell_mat.reserve(total_cells);
  cell_block.reserve(total_cells);
  cell_sj.reserve(total_cells);
  cell_ar.reserve(total_cells);
  if (has_tets) cell_types.reserve(total_cells);

  for (const auto& s : mesh.surfaces) {
    const bool valid_vol = (s.fwd_vol >= 0 && static_cast<std::size_t>(s.fwd_vol) < mesh.volumes.size());
    const int vid = valid_vol ? static_cast<int>(mesh.volumes[static_cast<std::size_t>(s.fwd_vol)].global_id) : 0;
    const int mid = valid_vol ? mat_to_id[mesh.volumes[static_cast<std::size_t>(s.fwd_vol)].material] : 0;
    const int bid = valid_vol
                        ? static_cast<int>(mesh.volumes[static_cast<std::size_t>(s.fwd_vol)].block_id != 0
                                               ? mesh.volumes[static_cast<std::size_t>(s.fwd_vol)].block_id
                                               : mesh.volumes[static_cast<std::size_t>(s.fwd_vol)].global_id)
                        : 0;
    for (const auto& t : s.tris) {
      out << "3 " << t[0] << " " << t[1] << " " << t[2] << "\n";
      cell_surf.push_back(static_cast<int>(s.global_id));
      cell_vol.push_back(vid);
      cell_mat.push_back(mid);
      cell_block.push_back(bid);
      cell_sj.push_back(1.0);
      cell_ar.push_back(1.0);
      if (has_tets) cell_types.push_back(5);  // VTK_TRIANGLE
    }
  }
  if (has_tets) {
    for (const auto& v : mesh.volumes) {
      const int vid = static_cast<int>(v.global_id);
      const int mid = mat_to_id[v.material];
      const int bid = static_cast<int>(v.block_id != 0 ? v.block_id : v.global_id);
      for (const auto& tet : v.tets) {
        out << "4 " << tet[0] << " " << tet[1] << " " << tet[2] << " " << tet[3] << "\n";
        cell_surf.push_back(0);
        cell_vol.push_back(vid);
        cell_mat.push_back(mid);
        cell_block.push_back(bid);
        if (tet[0] < mesh.nodes.size() && tet[1] < mesh.nodes.size() &&
            tet[2] < mesh.nodes.size() && tet[3] < mesh.nodes.size()) {
          cell_sj.push_back(tet4_scaled_jacobian(mesh.nodes[tet[0]], mesh.nodes[tet[1]],
                                                 mesh.nodes[tet[2]], mesh.nodes[tet[3]]));
          const double ar = tet4_aspect_ratio(mesh.nodes[tet[0]], mesh.nodes[tet[1]],
                                              mesh.nodes[tet[2]], mesh.nodes[tet[3]]);
          cell_ar.push_back(std::isfinite(ar) ? ar : 1e12);
        } else {
          cell_sj.push_back(-1.0);
          cell_ar.push_back(1e12);
        }
        cell_types.push_back(10);  // VTK_TETRA
      }
    }
    out << "CELL_TYPES " << total_cells << "\n";
    for (int ct : cell_types) out << ct << "\n";
  }

  out << "CELL_DATA " << total_cells << "\n";
  out << "SCALARS surface_id int 1\nLOOKUP_TABLE default\n";
  for (int v : cell_surf) out << v << "\n";
  out << "SCALARS volume_id int 1\nLOOKUP_TABLE default\n";
  for (int v : cell_vol) out << v << "\n";
  out << "SCALARS material_id int 1\nLOOKUP_TABLE default\n";
  for (int v : cell_mat) out << v << "\n";
  out << "SCALARS block_id int 1\nLOOKUP_TABLE default\n";
  for (int v : cell_block) out << v << "\n";
  out << "SCALARS scaled_jacobian double 1\nLOOKUP_TABLE default\n";
  for (double v : cell_sj) out << v << "\n";
  out << "SCALARS aspect_ratio double 1\nLOOKUP_TABLE default\n";
  for (double v : cell_ar) out << v << "\n";
  return Status::ok();
}

Status write_gmsh_msh(const FacetModel& mesh, std::string_view filepath) {
  if (mesh.nodes.empty() || (mesh.surfaces.empty() && mesh.volumes.empty())) {
    return Status::err(ErrorCode::InvalidArgument, "FacetModel has no mesh to export");
  }
  std::ofstream out{std::string(filepath)};
  if (!out) {
    return Status::err(ErrorCode::IoError, "Cannot create Gmsh .msh file");
  }
  out << std::setprecision(12);
  out << "$MeshFormat\n4.1 0 8\n$EndMeshFormat\n";

  // Map surfaces to sideset physical labels when FEM sidesets exist.
  std::unordered_map<std::uint32_t, std::string> surf_sideset_name;
  for (const auto& ss : mesh.sidesets) {
    const std::string sname = !ss.name.empty() ? ss.name : (!ss.bc_type.empty() ? ss.bc_type : ("sideset_" + std::to_string(ss.id)));
    for (std::uint32_t sid : ss.surface_ids) {
      if (!surf_sideset_name.count(sid)) surf_sideset_name[sid] = "sideset:" + sname;
    }
  }

  std::vector<std::pair<int, std::string>> phys_nodesets;
  std::vector<std::size_t> valid_ns;
  for (std::size_t ni = 0; ni < mesh.nodesets.size(); ++ni) {
    if (mesh.nodesets[ni].node_indices.empty()) continue;
    const int ptag = static_cast<int>(phys_nodesets.size() + 1);
    const std::string nm = !mesh.nodesets[ni].name.empty()
                               ? mesh.nodesets[ni].name
                               : ("nodeset_" + std::to_string(mesh.nodesets[ni].id));
    phys_nodesets.emplace_back(ptag, "nodeset:" + nm);
    valid_ns.push_back(ni);
  }

  std::vector<std::pair<int, std::string>> phys_surfs;
  std::unordered_map<std::size_t, int> surf_phys_tag;
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    std::string nm;
    auto ssit = surf_sideset_name.find(mesh.surfaces[si].global_id);
    if (ssit != surf_sideset_name.end()) nm = ssit->second;
    else if (!mesh.surfaces[si].bc.empty()) nm = "boundary:" + mesh.surfaces[si].bc;
    if (!nm.empty()) {
      const int ptag = static_cast<int>(si + 1);
      surf_phys_tag[si] = ptag;
      phys_surfs.emplace_back(ptag, std::move(nm));
    }
  }

  const std::size_t total_phys = phys_nodesets.size() + phys_surfs.size() + mesh.volumes.size();
  out << "$PhysicalNames\n" << total_phys << "\n";
  for (const auto& [tag, nm] : phys_nodesets) out << "0 " << tag << " \"" << nm << "\"\n";
  for (const auto& [tag, nm] : phys_surfs) out << "2 " << tag << " \"" << nm << "\"\n";
  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    const auto& v = mesh.volumes[vi];
    const std::string base = !v.material.empty()
                                 ? v.material
                                 : (v.name.empty() ? ("vol_" + std::to_string(v.global_id)) : v.name);
    const std::string label = (v.block_id != 0)
                                  ? ("block:" + std::to_string(v.block_id) + ":" +
                                     (v.name.empty() ? base : v.name))
                                  : base;
    out << "3 " << (vi + 1) << " \"" << label << "\"\n";
  }
  out << "$EndPhysicalNames\n";

  auto compute_surf_bbox = [&](const FacetSurface& s) -> BBox {
    BBox b;
    for (const auto& t : s.tris) { b.expand(mesh.nodes[t[0]]); b.expand(mesh.nodes[t[1]]); b.expand(mesh.nodes[t[2]]); }
    return b;
  };
  out << "$Entities\n" << valid_ns.size() << " 0 " << mesh.surfaces.size() << " " << mesh.volumes.size() << "\n";
  for (std::size_t k = 0; k < valid_ns.size(); ++k) {
    const std::uint32_t n0 = std::min<std::uint32_t>(
        mesh.nodesets[valid_ns[k]].node_indices.front(),
        static_cast<std::uint32_t>(mesh.nodes.size() - 1));
    const Vec3 p = mesh.nodes[n0];
    out << (k + 1) << " " << p.x << " " << p.y << " " << p.z << " 1 " << phys_nodesets[k].first << "\n";
  }
  std::vector<BBox> sbboxes(mesh.surfaces.size());
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    sbboxes[si] = compute_surf_bbox(mesh.surfaces[si]);
    const BBox& b = sbboxes[si];
    out << (si + 1) << " " << b.lo.x << " " << b.lo.y << " " << b.lo.z << " "
        << b.hi.x << " " << b.hi.y << " " << b.hi.z;
    if (auto it = surf_phys_tag.find(si); it != surf_phys_tag.end()) out << " 1 " << it->second << " 0\n";
    else out << " 0 0\n";
  }
  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    const auto& v = mesh.volumes[vi];
    BBox vb;
    for (std::uint32_t si : v.surf_indices) vb.expand_box(sbboxes[si]);
    out << (vi + 1) << " " << vb.lo.x << " " << vb.lo.y << " " << vb.lo.z << " "
        << vb.hi.x << " " << vb.hi.y << " " << vb.hi.z << " 1 " << (vi + 1) << " "
        << v.surf_indices.size();
    for (std::uint32_t si : v.surf_indices) {
      const int sign = (mesh.surfaces[si].rev_vol == static_cast<std::int32_t>(vi)) ? -1 : 1;
      out << " " << (sign * static_cast<int>(si + 1));
    }
    out << "\n";
  }
  out << "$EndEntities\n";

  const std::size_t nn = mesh.nodes.size();
  out << "$Nodes\n1 " << nn << " 1 " << nn << "\n3 1 0 " << nn << "\n";
  for (std::size_t i = 1; i <= nn; ++i) out << i << "\n";
  for (const Vec3& p : mesh.nodes) out << p.x << " " << p.y << " " << p.z << "\n";
  out << "$EndNodes\n";

  const bool order2 = (mesh.elem_order == 2);
  std::size_t nblocks = 0, nelems = 0;
  for (std::size_t ni : valid_ns) {
    if (!mesh.nodesets[ni].node_indices.empty()) { ++nblocks; nelems += mesh.nodesets[ni].node_indices.size(); }
  }
  for (const auto& s : mesh.surfaces) {
    const std::size_t cnt = (order2 && !s.tri6.empty()) ? s.tri6.size() : s.tris.size();
    if (cnt > 0) { ++nblocks; nelems += cnt; }
  }
  for (const auto& v : mesh.volumes) {
    const std::size_t cnt = (order2 && !v.tet10.empty()) ? v.tet10.size() : v.tets.size();
    if (cnt > 0) { ++nblocks; nelems += cnt; }
  }
  out << "$Elements\n" << nblocks << " " << nelems << " 1 " << std::max<std::size_t>(1, nelems) << "\n";
  std::size_t eid = 1;
  for (std::size_t k = 0; k < valid_ns.size(); ++k) {
    const auto& ns = mesh.nodesets[valid_ns[k]];
    out << "0 " << (k + 1) << " 15 " << ns.node_indices.size() << "\n";
    for (std::uint32_t nidx : ns.node_indices) out << eid++ << " " << (nidx + 1) << "\n";
  }
  for (std::size_t si = 0; si < mesh.surfaces.size(); ++si) {
    const auto& s = mesh.surfaces[si];
    if (order2 && !s.tri6.empty()) {
      out << "2 " << (si + 1) << " 9 " << s.tri6.size() << "\n";
      for (const auto& t : s.tri6) {
        out << eid++;
        for (std::uint32_t n : t) out << " " << (n + 1);
        out << "\n";
      }
    } else if (!s.tris.empty()) {
      out << "2 " << (si + 1) << " 2 " << s.tris.size() << "\n";
      for (const auto& t : s.tris) out << eid++ << " " << (t[0] + 1) << " " << (t[1] + 1) << " " << (t[2] + 1) << "\n";
    }
  }
  for (std::size_t vi = 0; vi < mesh.volumes.size(); ++vi) {
    const auto& v = mesh.volumes[vi];
    if (order2 && !v.tet10.empty()) {
      out << "3 " << (vi + 1) << " 11 " << v.tet10.size() << "\n";
      for (const auto& tet : v.tet10) {
        out << eid++;
        for (std::uint32_t n : tet) out << " " << (n + 1);
        out << "\n";
      }
    } else if (!v.tets.empty()) {
      out << "3 " << (vi + 1) << " 4 " << v.tets.size() << "\n";
      for (const auto& tet : v.tets) {
        out << eid++ << " " << (tet[0] + 1) << " " << (tet[1] + 1) << " "
            << (tet[2] + 1) << " " << (tet[3] + 1) << "\n";
      }
    }
  }
  out << "$EndElements\n";
  return Status::ok();
}

Status write_gmsh_msh(const DagmcModel& model, std::string_view filepath) {
  return write_gmsh_msh(model.mesh, filepath);
}

Status write_volume_stl(const FacetModel& mesh,
                        std::uint32_t vol_idx,
                        std::string_view filepath) {
  if (vol_idx >= mesh.volumes.size()) {
    return Status::err(ErrorCode::InvalidArgument, "Invalid volume index");
  }
  std::ofstream out(std::string(filepath), std::ios::binary);
  if (!out) {
    return Status::err(ErrorCode::IoError, "Cannot create STL file");
  }

  std::uint32_t n_tris = 0;
  for (std::uint32_t si : mesh.volumes[vol_idx].surf_indices) {
    n_tris += static_cast<std::uint32_t>(mesh.surfaces[si].tris.size());
  }

  char header[80] = {};
  std::strncpy(header, "meshx binary STL", sizeof(header) - 1);
  out.write(header, 80);
  out.write(reinterpret_cast<const char*>(&n_tris), 4);

  for (std::uint32_t si : mesh.volumes[vol_idx].surf_indices) {
    const FacetSurface& s = mesh.surfaces[si];
    const bool rev = (s.rev_vol == static_cast<std::int32_t>(vol_idx));
    for (const auto& t : s.tris) {
      const Vec3& p0 = mesh.nodes[t[0]];
      const Vec3& p1 = mesh.nodes[rev ? t[2] : t[1]];
      const Vec3& p2 = mesh.nodes[rev ? t[1] : t[2]];
      const Vec3 n = triangle_normal(p0, p1, p2);
      const float rec[12] = {
          static_cast<float>(n.x),  static_cast<float>(n.y),  static_cast<float>(n.z),
          static_cast<float>(p0.x), static_cast<float>(p0.y), static_cast<float>(p0.z),
          static_cast<float>(p1.x), static_cast<float>(p1.y), static_cast<float>(p1.z),
          static_cast<float>(p2.x), static_cast<float>(p2.y), static_cast<float>(p2.z),
      };
      const std::uint16_t attr = 0;
      out.write(reinterpret_cast<const char*>(rec), 48);
      out.write(reinterpret_cast<const char*>(&attr), 2);
    }
  }
  return Status::ok();
}

}  // namespace meshx
