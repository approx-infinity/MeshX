// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "meshx/dagmc/companion_io.hpp"
#include "meshx/facet/faceting.hpp"
#include "meshx/facet/gmsh_facet.hpp"
#include "meshx/fem/exodus_io.hpp"
#include "meshx/geom/imprint.hpp"
#include "meshx/geom/model.hpp"
#include "meshx/verify/fem_verify.hpp"

using namespace meshx;

MESHX_TEST("Phase F3: Native Exodus II TET4 multi-block sideset and nodeset round-trip") {
  FacetModel fm;
  fm.nodes = {
      {0.0, 0.0, 0.0},
      {1.0, 0.0, 0.0},
      {0.0, 1.0, 0.0},
      {0.0, 0.0, 1.0},
      {1.0, 1.0, 1.0},
  };
  FacetVolume v1{1, "core_tet", "steel", {}, {{0, 1, 2, 3}}, 10, {}};
  FacetVolume v2{2, "blanket_tet", "copper", {}, {{1, 2, 3, 4}}, 20, {}};
  fm.volumes.push_back(std::move(v1));
  fm.volumes.push_back(std::move(v2));
  skin_tet_volumes_to_surfaces(fm);
  MESHX_REQUIRE(fm.surfaces.size() == 3);

  std::vector<std::uint32_t> ext_surfs;
  for (const auto& s : fm.surfaces) {
    if (s.rev_vol < 0) ext_surfs.push_back(s.global_id);
  }
  fm.sidesets.push_back({101, "outer_convection", "Convection", ext_surfs});
  fm.nodesets.push_back({201, "fixed_origin", {0, 1}});

  const auto exo_path = std::filesystem::temp_directory_path() / "meshx_f3_tet4.exo";
  MESHX_REQUIRE(write_exodus(fm, exo_path.string()).is_ok());
  MESHX_REQUIRE(std::filesystem::exists(exo_path));

  auto r_back = read_exodus(exo_path.string());
  MESHX_REQUIRE(r_back.is_ok());
  const FacetModel& back = r_back.value();
  MESHX_CHECK(back.nodes.size() == 5);
  MESHX_REQUIRE(back.volumes.size() == 2);
  MESHX_CHECK(back.volumes[0].block_id == 10);
  MESHX_CHECK(back.volumes[0].name == "core_tet");
  MESHX_CHECK(back.volumes[0].tets.size() == 1);
  MESHX_CHECK(back.volumes[1].block_id == 20);
  MESHX_CHECK(back.volumes[1].name == "blanket_tet");
  MESHX_CHECK(back.volumes[1].tets.size() == 1);
  MESHX_REQUIRE(back.sidesets.size() == 1);
  MESHX_CHECK(back.sidesets[0].id == 101);
  MESHX_CHECK(back.sidesets[0].name == "outer_convection");
  MESHX_CHECK(!back.sidesets[0].surface_ids.empty());
  MESHX_REQUIRE(back.nodesets.size() == 1);
  MESHX_CHECK(back.nodesets[0].id == 201);
  MESHX_CHECK(back.nodesets[0].name == "fixed_origin");
  MESHX_CHECK(back.nodesets[0].node_indices.size() == 2);
  MESHX_CHECK(back.nodesets[0].node_indices[0] == 0);
  MESHX_CHECK(back.nodesets[0].node_indices[1] == 1);

  const auto rep = verify::verify_fem_mesh(back);
  MESHX_CHECK(rep.passed);
  MESHX_CHECK(rep.conformal_boundary);
  MESHX_CHECK(rep.boundary_mismatches == 0);
  MESHX_CHECK(rep.inverted_tets == 0);

  std::filesystem::remove(exo_path);
}

MESHX_TEST("Phase F3: Quadratic TET10 Exodus II round-trip preserves swapped mid-edge nodes") {
  if (!is_gmsh_available()) return;

  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 2, 2, 2).Shape());

  geom::Model gm;
  MESHX_REQUIRE(gm.set_shape(comp).is_ok());
  gm.volumes_mut()[0].name = "fuel_pin";
  gm.volumes_mut()[0].material = "uo2";

  FacetingSpec spec;
  spec.backend = MesherBackend::Gmsh;
  spec.max_mesh_size = 1.5;
  spec.generate_volume_tets = true;
  spec.element_order = 2;
  auto fres = facet_geom_model(gm, spec);
  MESHX_REQUIRE(fres.is_ok());
  FacetModel fm = std::move(fres.value().model);
  MESHX_REQUIRE(fm.elem_order == 2);
  MESHX_REQUIRE(!fm.volumes[0].tet10.empty());
  sync_fem_sets_from_mesh(fm);

  const auto exo_path = std::filesystem::temp_directory_path() / "meshx_f3_tet10.exo";
  const auto vtu_path = std::filesystem::temp_directory_path() / "meshx_f3_tet10.vtu";
  MESHX_REQUIRE(write_exodus(fm, exo_path.string()).is_ok());
  MESHX_REQUIRE(write_vtu(fm, vtu_path.string()).is_ok());

  auto r_back = read_exodus(exo_path.string());
  MESHX_REQUIRE(r_back.is_ok());
  const FacetModel& back = r_back.value();
  MESHX_CHECK(back.elem_order == 2);
  MESHX_REQUIRE(back.volumes.size() == 1);
  MESHX_CHECK(back.volumes[0].tet10.size() == fm.volumes[0].tet10.size());
  // Verify quadratic mid-edge [8] (edge 2-3) and [9] (edge 1-3) match true midpoints.
  const auto& t = back.volumes[0].tet10[0];
  const Vec3 mid_23 = (back.nodes[t[2]] + back.nodes[t[3]]) * 0.5;
  const Vec3 mid_13 = (back.nodes[t[1]] + back.nodes[t[3]]) * 0.5;
  MESHX_APPROX(length(back.nodes[t[8]] - mid_23), 0.0, 1e-6);
  MESHX_APPROX(length(back.nodes[t[9]] - mid_13), 0.0, 1e-6);

  {
    std::ifstream vf(vtu_path);
    const std::string xml((std::istreambuf_iterator<char>(vf)), std::istreambuf_iterator<char>());
    MESHX_CHECK(xml.find("<VTKFile type=\"UnstructuredGrid\"") != std::string::npos);
    MESHX_CHECK(xml.find("Name=\"block_id\"") != std::string::npos);
    MESHX_CHECK(xml.find("Name=\"scaled_jacobian\"") != std::string::npos);
    MESHX_CHECK(xml.find("Name=\"aspect_ratio\"") != std::string::npos);
    MESHX_CHECK(xml.find("24") != std::string::npos);  // VTK_QUADRATIC_TETRA
  }

  std::filesystem::remove(exo_path);
  std::filesystem::remove(vtu_path);
}

MESHX_TEST("Phase F3: VTU, VTK, and Gmsh exports include FEM quality fields and PhysicalNames") {
  FacetModel fm;
  fm.nodes = {
      {0.0, 0.0, 0.0},
      {1.0, 1.0, 0.0},
      {0.0, 1.0, 1.0},
      {1.0, 0.0, 1.0},
  };
  FacetVolume vol{1, "coolant_channel", "water", {}, {{0, 1, 2, 3}}, 42, {}};
  fm.volumes.push_back(std::move(vol));
  skin_tet_volumes_to_surfaces(fm);
  fm.surfaces[0].bc = "Adiabatic";
  fm.sidesets.push_back({5, "wall_flux", "Neumann", {fm.surfaces[0].global_id}});
  fm.nodesets.push_back({9, "clamp_corner", {0}});

  const auto tmp = std::filesystem::temp_directory_path();
  const auto vtk_p = tmp / "meshx_f3_parity.vtk";
  const auto vtu_p = tmp / "meshx_f3_parity.vtu";
  const auto msh_p = tmp / "meshx_f3_parity.msh";

  const DagmcModel dm = make_dagmc_model(fm);
  MESHX_REQUIRE(write_vtk(dm, vtk_p.string()).is_ok());
  MESHX_REQUIRE(write_vtu(dm, vtu_p.string()).is_ok());
  MESHX_REQUIRE(write_gmsh_msh(dm, msh_p.string()).is_ok());

  {
    std::ifstream f(vtk_p);
    const std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    MESHX_CHECK(s.find("SCALARS block_id int 1") != std::string::npos);
    MESHX_CHECK(s.find("SCALARS scaled_jacobian double 1") != std::string::npos);
    MESHX_CHECK(s.find("SCALARS aspect_ratio double 1") != std::string::npos);
  }
  {
    std::ifstream f(vtu_p);
    const std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    MESHX_CHECK(s.find("Name=\"block_id\"") != std::string::npos);
    MESHX_CHECK(s.find("Name=\"scaled_jacobian\"") != std::string::npos);
    MESHX_CHECK(s.find("Name=\"aspect_ratio\"") != std::string::npos);
  }
  {
    std::ifstream f(msh_p);
    const std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    MESHX_CHECK(s.find("block:42:coolant_channel") != std::string::npos);
    MESHX_CHECK(s.find("sideset:wall_flux") != std::string::npos);
    MESHX_CHECK(s.find("nodeset:clamp_corner") != std::string::npos);
    auto msh_back = parse_gmsh_msh4(msh_p.string());
    MESHX_REQUIRE(msh_back.is_ok());
    MESHX_CHECK(msh_back.value().volumes[0].tets.size() == 1);
  }

  std::filesystem::remove(vtk_p);
  std::filesystem::remove(vtu_p);
  std::filesystem::remove(msh_p);
}
