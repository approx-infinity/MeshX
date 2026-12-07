// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>
#include <hdf5.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include "meshx/dagmc/companion_io.hpp"
#include "meshx/dagmc/dagmc_model.hpp"
#include "meshx/dagmc/h5m_reader.hpp"
#include "meshx/dagmc/h5m_writer.hpp"
#include "meshx/facet/facet_import.hpp"
#include "meshx/facet/faceting.hpp"
#include "meshx/facet/gmsh_facet.hpp"
#include "meshx/geom/imprint.hpp"
#include "meshx/geom/model.hpp"

using namespace meshx;

MESHX_TEST("Phase 7.4, 7.5, 7.6 & 7.7: H5M round-trip, retag, VTK, and binary STL") {
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 2, 2, 2).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(2, 0, 0), 2, 2, 2).Shape());

  geom::Model gm;
  MESHX_REQUIRE(gm.set_shape(comp).is_ok());
  gm.volumes_mut()[0].material = "fuel";
  gm.volumes_mut()[1].material = "shield";
  MESHX_REQUIRE(geom::imprint_and_merge(gm).is_ok());

  auto fres = facet_geom_model(gm);
  MESHX_REQUIRE(fres.is_ok());
  FacetModel fm = std::move(fres.value().model);
  fm.surfaces[0].bc = "Reflecting";
  DagmcModel dm = make_dagmc_model(std::move(fm), {"0.1.0", "cm", "mm", 0.1});

  const auto tmp = std::filesystem::temp_directory_path();
  const auto h5m_v1 = tmp / "meshx_p7_v1.h5m";
  const auto h5m_v2 = tmp / "meshx_p7_v2.h5m";
  const auto vtk_p = tmp / "meshx_p7.vtk";
  const auto stl_p = tmp / "meshx_p7_vol0.stl";

  // 1. Write -> read round-trip equality
  MESHX_REQUIRE(write_h5m(dm, h5m_v1.string()).is_ok());
  auto loaded = read_h5m(h5m_v1.string());
  MESHX_REQUIRE(loaded.is_ok());
  const DagmcModel& dm2 = loaded.value();
  MESHX_CHECK(dm2.mesh.nodes.size() == dm.mesh.nodes.size());
  MESHX_CHECK(dm2.mesh.surfaces.size() == dm.mesh.surfaces.size());
  MESHX_CHECK(dm2.mesh.volumes.size() == 2);
  MESHX_CHECK(dm2.mesh.volumes[0].material == "fuel");
  MESHX_CHECK(dm2.mesh.volumes[1].material == "shield");
  MESHX_CHECK(dm2.mesh.surfaces[0].bc == "Reflecting");
  MESHX_CHECK(dm2.provenance.source_unit == "mm");
  MESHX_APPROX(dm2.provenance.unit_scale, 0.1, 1e-12);
  MESHX_CHECK(count_volume_open_edges(dm2.mesh, 0) == 0);
  MESHX_CHECK(count_volume_open_edges(dm2.mesh, 1) == 0);

  // 2. Retag without refaceting
  RetagOptions ropts;
  ropts.rename_materials["fuel"] = "MOX";
  ropts.volume_materials[2] = "EUROFER97";
  MESHX_REQUIRE(retag_h5m(h5m_v1.string(), h5m_v2.string(), ropts).is_ok());
  auto retagged = read_h5m(h5m_v2.string());
  MESHX_REQUIRE(retagged.is_ok());
  MESHX_CHECK(retagged.value().mesh.volumes[0].material == "MOX");
  MESHX_CHECK(retagged.value().mesh.volumes[1].material == "EUROFER97");
  MESHX_CHECK(retagged.value().mesh.nodes.size() == dm.mesh.nodes.size());

  // 3. Companion VTK + binary STL round-trip
  MESHX_REQUIRE(write_vtk(dm, vtk_p.string()).is_ok());
  MESHX_CHECK(std::filesystem::file_size(vtk_p) > 100);
  MESHX_REQUIRE(write_volume_stl(dm.mesh, 0, stl_p.string()).is_ok());
  auto stl_back = import_faceted_file(stl_p.string());
  MESHX_REQUIRE(stl_back.is_ok());
  MESHX_APPROX(volume_signed_volume(stl_back.value(), 0), 8.0, 1e-5);

  std::filesystem::remove(h5m_v1);
  std::filesystem::remove(h5m_v2);
  std::filesystem::remove(vtk_p);
  std::filesystem::remove(stl_p);
}

MESHX_TEST("Conformal 3D volume tets share boundary vertices with H5M and export MSH/VTK") {
  FacetModel fm;
  fm.nodes = {
      {0, 0, 0}, {10, 0, 0}, {10, 10, 0}, {0, 10, 0},
      {0, 0, 10}, {10, 0, 10}, {10, 10, 10}, {0, 10, 10},
      {5, 5, 5},  // interior tet node
  };
  FacetSurface s;
  s.global_id = 1;
  s.fwd_vol = 0;
  s.bc = "Reflecting";
  s.tris = {
      {0, 3, 2}, {0, 2, 1}, {4, 5, 6}, {4, 6, 7},
      {0, 1, 5}, {0, 5, 4}, {2, 3, 7}, {2, 7, 6},
      {0, 4, 7}, {0, 7, 3}, {1, 2, 6}, {1, 6, 5},
  };
  FacetVolume vol{1, "breeder", "Li4SiO4", {0}, {}, 0, {}};
  for (const auto& t : s.tris) vol.tets.push_back({t[0], t[1], t[2], 8});
  fm.surfaces.push_back(std::move(s));
  fm.volumes.push_back(std::move(vol));

  const DagmcModel dm = make_dagmc_model(std::move(fm));
  const auto tmp = std::filesystem::temp_directory_path();
  const auto h5m_out = tmp / "meshx_vol3d_io.h5m";
  const auto tet_h5m_out = tmp / "meshx_vol3d_tet.h5m";
  const auto vtk_out = tmp / "meshx_vol3d_io.vtk";
  const auto msh_out = tmp / "meshx_vol3d_io.msh";
  MESHX_REQUIRE(write_h5m(dm, h5m_out.string()).is_ok());
  MESHX_REQUIRE(write_tet_h5m(dm, tet_h5m_out.string()).is_ok());
  MESHX_REQUIRE(write_vtk(dm, vtk_out.string()).is_ok());
  MESHX_REQUIRE(write_gmsh_msh(dm, msh_out.string()).is_ok());

  auto h5m_read = read_h5m(h5m_out.string());
  MESHX_REQUIRE(h5m_read.is_ok());
  MESHX_CHECK(h5m_read.value().mesh.nodes.size() == 8);
  MESHX_CHECK(count_volume_open_edges(h5m_read.value().mesh, 0) == 0);

  auto tet_h5m_read = read_h5m(tet_h5m_out.string());
  MESHX_REQUIRE(tet_h5m_read.is_ok());
  MESHX_CHECK(tet_h5m_read.value().mesh.nodes.size() == 9);
  MESHX_REQUIRE(tet_h5m_read.value().mesh.volumes.size() == 1);
  MESHX_CHECK(tet_h5m_read.value().mesh.volumes[0].tets.size() == 12);
  MESHX_CHECK(tet_h5m_read.value().mesh.volumes[0].material == "Li4SiO4");
  MESHX_CHECK(count_volume_open_edges(tet_h5m_read.value().mesh, 0) == 0);

  // Error check when writing volumetric .h5m without tets
  MESHX_CHECK(write_tet_h5m(h5m_read.value(), tet_h5m_out.string()).is_err());

  auto reparsed = parse_gmsh_msh4(msh_out.string());
  MESHX_REQUIRE(reparsed.is_ok());
  MESHX_CHECK(reparsed.value().nodes.size() == 9);
  MESHX_CHECK(reparsed.value().volumes[0].tets.size() == 12);

  {
    std::ifstream vf(vtk_out);
    std::string content((std::istreambuf_iterator<char>(vf)), std::istreambuf_iterator<char>());
    MESHX_CHECK(content.find("DATASET UNSTRUCTURED_GRID") != std::string::npos);
    MESHX_CHECK(content.find("CELLS 24") != std::string::npos);
  }
  std::filesystem::remove(h5m_out);
  std::filesystem::remove(tet_h5m_out);
  std::filesystem::remove(vtk_out);
  std::filesystem::remove(msh_out);
}

MESHX_TEST("H5M reader expands MOAB MESHSET_RANGE (0x08) sets and CATEGORY=Group tags") {
  const auto tmp = std::filesystem::temp_directory_path();
  const auto h5m_moab = tmp / "meshx_moab_range.h5m";
  {
    FacetModel fm;
    fm.nodes = {
        {0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0},
        {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1},
    };
    FacetSurface s;
    s.global_id = 1;
    s.fwd_vol = 0;
    s.tris = {
        {0, 3, 2}, {0, 2, 1}, {4, 5, 6}, {4, 6, 7},
        {0, 1, 5}, {0, 5, 4}, {2, 3, 7}, {2, 7, 6},
        {0, 4, 7}, {0, 7, 3}, {1, 2, 6}, {1, 6, 5},
    };
    fm.surfaces.push_back(std::move(s));
    fm.volumes.push_back(FacetVolume{1, "blk", "steel", {0}, {}, 0, {}});
    MESHX_REQUIRE(write_h5m(make_dagmc_model(std::move(fm)), h5m_moab.string()).is_ok());

    // Rewrite sets/list + sets/contents to MOAB MESHSET_RANGE (0x08 | 0x02 = 10) [start, count]
    // and clear GEOM_DIMENSION on Group (idx 2) so CATEGORY="Group" fallback is exercised.
    hid_t f = H5Fopen(h5m_moab.string().c_str(), H5F_ACC_RDWR, H5P_DEFAULT);
    MESHX_REQUIRE(f >= 0);
    // Nodes: 1..8, Tris: 9..20 (count 12), Sets: Surf=21, Vol=22, Group=23
    hid_t ds_c = H5Dopen2(f, "/tstt/sets/contents", H5P_DEFAULT);
    hid_t ds_l = H5Dopen2(f, "/tstt/sets/list", H5P_DEFAULT);
    H5Dclose(ds_c);
    H5Ldelete(f, "/tstt/sets/contents", H5P_DEFAULT);
    const std::vector<std::uint64_t> range_contents = {9, 12, 22, 1};
    const hsize_t cdims[1] = {range_contents.size()};
    hid_t csp = H5Screate_simple(1, cdims, nullptr);
    hid_t nc = H5Dcreate2(f, "/tstt/sets/contents", H5T_STD_U64LE, csp, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    H5Dwrite(nc, H5T_NATIVE_UINT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, range_contents.data());
    H5Dclose(nc);
    H5Sclose(csp);

    hid_t lsp = H5Dget_space(ds_l);
    const std::size_t n_list = static_cast<std::size_t>(H5Sget_simple_extent_npoints(lsp));
    H5Sclose(lsp);
    std::vector<std::int64_t> slist(n_list, 0);
    H5Dread(ds_l, H5T_NATIVE_INT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, slist.data());
    slist[0 * 4 + 0] = 1;  slist[0 * 4 + 3] = 10;  // Surf: range [9, 12]
    slist[1 * 4 + 0] = 1;  slist[1 * 4 + 3] = 10;  // Vol: empty
    slist[2 * 4 + 0] = 3;  slist[2 * 4 + 3] = 10;  // Group: range [22, 1]
    H5Dwrite(ds_l, H5T_NATIVE_INT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, slist.data());
    H5Dclose(ds_l);

    hid_t ds_g = H5Dopen2(f, "/tstt/tags/GEOM_DIMENSION/values", H5P_DEFAULT);
    std::int32_t gvals[3] = {2, 3, -1};  // Group dim omitted (-1), must infer from CATEGORY="Group"
    H5Dwrite(ds_g, H5T_NATIVE_INT32, H5S_ALL, H5S_ALL, H5P_DEFAULT, gvals);
    H5Dclose(ds_g);
    H5Fclose(f);
  }

  auto loaded = read_h5m(h5m_moab.string());
  std::filesystem::remove(h5m_moab);
  MESHX_REQUIRE(loaded.is_ok());
  MESHX_CHECK(loaded.value().mesh.surfaces.size() == 1);
  MESHX_CHECK(loaded.value().mesh.surfaces[0].tris.size() == 12);
  MESHX_CHECK(loaded.value().mesh.volumes.size() == 1);
  MESHX_CHECK(loaded.value().mesh.volumes[0].material == "steel");
  MESHX_CHECK(count_volume_open_edges(loaded.value().mesh, 0) == 0);
}

MESHX_TEST("H5M reader loads optional /tstt/elements/Tet4/connectivity into volumes") {
  const auto tmp = std::filesystem::temp_directory_path();
  const auto h5m_tet = tmp / "meshx_tet4_read.h5m";
  {
    FacetModel fm;
    fm.nodes = {{0,0,0},{1,0,0},{1,1,0},{0,1,0},{0,0,1},{1,0,1},{1,1,1},{0,1,1}};
    FacetSurface s;
    s.global_id = 1;
    s.fwd_vol = 0;
    s.bc = "vacuum";
    s.tris = {{0,3,2},{0,2,1},{4,5,6},{4,6,7},{0,1,5},{0,5,4},
              {2,3,7},{2,7,6},{0,4,7},{0,7,3},{1,2,6},{1,6,5}};
    fm.surfaces.push_back(std::move(s));
    fm.volumes.push_back(FacetVolume{1, "Solid_1", "steel", {0}, {}, 0, {}});
    MESHX_REQUIRE(write_h5m(make_dagmc_model(std::move(fm)), h5m_tet.string()).is_ok());

    hid_t f = H5Fopen(h5m_tet.string().c_str(), H5F_ACC_RDWR, H5P_DEFAULT);
    hid_t g_tet = H5Gcreate2(f, "/tstt/elements/Tet4", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    const hsize_t tdims[2] = {2, 4};
    hid_t sp = H5Screate_simple(2, tdims, nullptr);
    hid_t ds = H5Dcreate2(g_tet, "connectivity", H5T_STD_U64LE, sp, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    const std::int64_t tet_start = 100;
    hid_t asp = H5Screate(H5S_SCALAR);
    hid_t at = H5Acreate2(ds, "start_id", H5T_STD_I64LE, asp, H5P_DEFAULT, H5P_DEFAULT);
    H5Awrite(at, H5T_NATIVE_INT64, &tet_start);
    const std::uint64_t tets[8] = {1, 2, 3, 6, 1, 3, 4, 8};
    H5Dwrite(ds, H5T_NATIVE_UINT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, tets);
    H5Aclose(at); H5Sclose(asp); H5Dclose(ds); H5Sclose(sp); H5Gclose(g_tet);

    H5Ldelete(f, "/tstt/sets/contents", H5P_DEFAULT);
    std::vector<std::uint64_t> contents;
    for (std::uint64_t h = 9; h <= 20; ++h) contents.push_back(h);
    contents.push_back(100); contents.push_back(101); contents.push_back(22); contents.push_back(21);
    const hsize_t cdims[1] = {contents.size()};
    hid_t csp = H5Screate_simple(1, cdims, nullptr);
    hid_t cds = H5Dcreate2(f, "/tstt/sets/contents", H5T_STD_U64LE, csp, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    H5Dwrite(cds, H5T_NATIVE_UINT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, contents.data());
    H5Dclose(cds); H5Sclose(csp);

    hid_t lds = H5Dopen2(f, "/tstt/sets/list", H5P_DEFAULT);
    hid_t lsp = H5Dget_space(lds);
    const std::size_t n_list = static_cast<std::size_t>(H5Sget_simple_extent_npoints(lsp));
    H5Sclose(lsp);
    std::vector<std::int64_t> slist(n_list, 0);
    H5Dread(lds, H5T_NATIVE_INT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, slist.data());
    slist[0 * 4 + 0] = 11; slist[1 * 4 + 0] = 13; slist[2 * 4 + 0] = 14;
    if (n_list >= 16) slist[3 * 4 + 0] = 15;
    H5Dwrite(lds, H5T_NATIVE_INT64, H5S_ALL, H5S_ALL, H5P_DEFAULT, slist.data());
    H5Dclose(lds);
    H5Fclose(f);
  }
  auto loaded = read_h5m(h5m_tet.string());
  std::filesystem::remove(h5m_tet);
  MESHX_REQUIRE(loaded.is_ok());
  MESHX_REQUIRE(loaded.value().mesh.volumes.size() == 1);
  MESHX_CHECK(loaded.value().mesh.volumes[0].tets.size() == 2);
}
