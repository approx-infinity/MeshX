// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/dagmc/companion_io.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <unordered_map>
#include <vector>

namespace meshx {

Status write_vtu(const FacetModel& mesh, std::string_view filepath) {
  if (mesh.nodes.empty()) {
    return Status::err(ErrorCode::InvalidArgument, "FacetModel has no nodes to write to VTU");
  }
  std::ofstream out{std::string(filepath)};
  if (!out) {
    return Status::err(ErrorCode::IoError, "Cannot create VTU file");
  }

  std::unordered_map<std::string, int> mat_to_id;
  int next_mat = 1;
  for (const auto& v : mesh.volumes) {
    if (!mat_to_id.count(v.material)) mat_to_id[v.material] = next_mat++;
  }

  const bool use_order2 = (mesh.elem_order == 2);
  std::vector<std::uint32_t> conn, offsets;
  std::vector<int> types, cell_surf, cell_vol, cell_mat, cell_block;
  std::vector<double> cell_sj, cell_ar;
  std::size_t running_off = 0;

  auto push_tri_stats = [&](int sid, int vid, int mid, int bid) {
    cell_surf.push_back(sid);
    cell_vol.push_back(vid);
    cell_mat.push_back(mid);
    cell_block.push_back(bid);
    cell_sj.push_back(1.0);
    cell_ar.push_back(1.0);
  };

  for (const auto& s : mesh.surfaces) {
    const int vid = (s.fwd_vol >= 0 && static_cast<std::size_t>(s.fwd_vol) < mesh.volumes.size())
                        ? static_cast<int>(mesh.volumes[static_cast<std::size_t>(s.fwd_vol)].global_id)
                        : 0;
    const int mid = (s.fwd_vol >= 0 && static_cast<std::size_t>(s.fwd_vol) < mesh.volumes.size())
                        ? mat_to_id[mesh.volumes[static_cast<std::size_t>(s.fwd_vol)].material]
                        : 0;
    const int bid = (s.fwd_vol >= 0 && static_cast<std::size_t>(s.fwd_vol) < mesh.volumes.size())
                        ? static_cast<int>(
                              mesh.volumes[static_cast<std::size_t>(s.fwd_vol)].block_id != 0
                                  ? mesh.volumes[static_cast<std::size_t>(s.fwd_vol)].block_id
                                  : mesh.volumes[static_cast<std::size_t>(s.fwd_vol)].global_id)
                        : 0;
    if (use_order2 && !s.tri6.empty()) {
      for (const auto& t6 : s.tri6) {
        conn.insert(conn.end(), t6.begin(), t6.end());
        running_off += 6;
        offsets.push_back(static_cast<std::uint32_t>(running_off));
        types.push_back(22);  // VTK_QUADRATIC_TRIANGLE
        push_tri_stats(static_cast<int>(s.global_id), vid, mid, bid);
      }
    } else {
      for (const auto& t : s.tris) {
        conn.insert(conn.end(), t.begin(), t.end());
        running_off += 3;
        offsets.push_back(static_cast<std::uint32_t>(running_off));
        types.push_back(5);  // VTK_TRIANGLE
        push_tri_stats(static_cast<int>(s.global_id), vid, mid, bid);
      }
    }
  }

  for (const auto& v : mesh.volumes) {
    const int vid = static_cast<int>(v.global_id);
    const int mid = mat_to_id[v.material];
    const int bid = static_cast<int>(v.block_id != 0 ? v.block_id : v.global_id);

    auto push_tet_stats = [&](const std::uint32_t i0, const std::uint32_t i1,
                              const std::uint32_t i2, const std::uint32_t i3) {
      cell_surf.push_back(0);
      cell_vol.push_back(vid);
      cell_mat.push_back(mid);
      cell_block.push_back(bid);
      if (i0 < mesh.nodes.size() && i1 < mesh.nodes.size() &&
          i2 < mesh.nodes.size() && i3 < mesh.nodes.size()) {
        cell_sj.push_back(tet4_scaled_jacobian(mesh.nodes[i0], mesh.nodes[i1],
                                               mesh.nodes[i2], mesh.nodes[i3]));
        const double ar = tet4_aspect_ratio(mesh.nodes[i0], mesh.nodes[i1],
                                            mesh.nodes[i2], mesh.nodes[i3]);
        cell_ar.push_back(std::isfinite(ar) ? ar : 1e12);
      } else {
        cell_sj.push_back(-1.0);
        cell_ar.push_back(1e12);
      }
    };

    if (use_order2 && !v.tet10.empty()) {
      for (const auto& t10 : v.tet10) {
        // VTK_QUADRATIC_TETRA (24) swaps local nodes [8] and [9] relative to Gmsh TET10.
        const std::array<std::uint32_t, 10> vtk_t10{
            t10[0], t10[1], t10[2], t10[3], t10[4], t10[5], t10[6], t10[7], t10[9], t10[8]};
        conn.insert(conn.end(), vtk_t10.begin(), vtk_t10.end());
        running_off += 10;
        offsets.push_back(static_cast<std::uint32_t>(running_off));
        types.push_back(24);  // VTK_QUADRATIC_TETRA
        push_tet_stats(t10[0], t10[1], t10[2], t10[3]);
      }
    } else {
      for (const auto& t : v.tets) {
        conn.insert(conn.end(), t.begin(), t.end());
        running_off += 4;
        offsets.push_back(static_cast<std::uint32_t>(running_off));
        types.push_back(10);  // VTK_TETRA
        push_tet_stats(t[0], t[1], t[2], t[3]);
      }
    }
  }

  out << std::setprecision(12);
  out << "<?xml version=\"1.0\"?>\n";
  out << "<VTKFile type=\"UnstructuredGrid\" version=\"0.1\" byte_order=\"LittleEndian\">\n";
  out << "  <UnstructuredGrid>\n";
  out << "    <Piece NumberOfPoints=\"" << mesh.nodes.size()
      << "\" NumberOfCells=\"" << types.size() << "\">\n";
  out << "      <Points>\n";
  out << "        <DataArray type=\"Float64\" NumberOfComponents=\"3\" format=\"ascii\">\n";
  for (const Vec3& p : mesh.nodes) out << "          " << p.x << " " << p.y << " " << p.z << "\n";
  out << "        </DataArray>\n";
  out << "      </Points>\n";
  out << "      <Cells>\n";
  out << "        <DataArray type=\"Int32\" Name=\"connectivity\" format=\"ascii\">\n         ";
  for (std::uint32_t nid : conn) out << " " << nid;
  out << "\n        </DataArray>\n";
  out << "        <DataArray type=\"Int32\" Name=\"offsets\" format=\"ascii\">\n         ";
  for (std::uint32_t off : offsets) out << " " << off;
  out << "\n        </DataArray>\n";
  out << "        <DataArray type=\"UInt8\" Name=\"types\" format=\"ascii\">\n         ";
  for (int tp : types) out << " " << tp;
  out << "\n        </DataArray>\n";
  out << "      </Cells>\n";
  out << "      <CellData Scalars=\"block_id\">\n";

  auto write_int_arr = [&](const char* name, const std::vector<int>& vals) {
    out << "        <DataArray type=\"Int32\" Name=\"" << name << "\" format=\"ascii\">\n         ";
    for (int v : vals) out << " " << v;
    out << "\n        </DataArray>\n";
  };
  auto write_dbl_arr = [&](const char* name, const std::vector<double>& vals) {
    out << "        <DataArray type=\"Float64\" Name=\"" << name << "\" format=\"ascii\">\n         ";
    for (double v : vals) out << " " << v;
    out << "\n        </DataArray>\n";
  };

  write_int_arr("surface_id", cell_surf);
  write_int_arr("volume_id", cell_vol);
  write_int_arr("material_id", cell_mat);
  write_int_arr("block_id", cell_block);
  write_dbl_arr("scaled_jacobian", cell_sj);
  write_dbl_arr("aspect_ratio", cell_ar);

  out << "      </CellData>\n";
  out << "    </Piece>\n";
  out << "  </UnstructuredGrid>\n";
  out << "</VTKFile>\n";
  return Status::ok();
}

Status write_vtu(const DagmcModel& model, std::string_view filepath) {
  return write_vtu(model.mesh, filepath);
}

}  // namespace meshx
