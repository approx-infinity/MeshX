// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepPrimAPI_MakeTorus.hxx>
#include <gp_Pnt.hxx>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "meshx/facet/faceting.hpp"
#include "meshx/facet/gmsh_facet.hpp"
#include "meshx/fem/fem_mesh.hpp"
#include "meshx/geom/model.hpp"

using namespace meshx;

MESHX_TEST("Phase 6.1 & 6.6: Sphere volume converges from Coarse to Fine preset") {
  geom::Model m;
  MESHX_REQUIRE(m.set_shape(BRepPrimAPI_MakeSphere(gp_Pnt(0, 0, 0), 5.0).Shape()).is_ok());
  m.volumes_mut()[0].name = "core_sphere";
  m.volumes_mut()[0].material = "UO2";

  const FacetingSpec coarse = make_faceting_spec(FacetPreset::Coarse, m.bbox().diagonal());
  const FacetingSpec fine = make_faceting_spec(FacetPreset::Fine, m.bbox().diagonal());

  auto r_coarse = facet_geom_model(m, coarse);
  auto r_fine = facet_geom_model(m, fine);
  MESHX_REQUIRE(r_coarse.is_ok());
  MESHX_REQUIRE(r_fine.is_ok());

  MESHX_CHECK(count_volume_open_edges(r_coarse.value().model, 0) == 0);
  MESHX_CHECK(count_volume_open_edges(r_fine.value().model, 0) == 0);
  MESHX_CHECK(r_fine.value().quality.total_triangles > r_coarse.value().quality.total_triangles);
  MESHX_CHECK(r_fine.value().accuracy.max_rel_volume_error <
            r_coarse.value().accuracy.max_rel_volume_error);
  MESHX_CHECK(r_fine.value().accuracy.max_rel_volume_error < 5e-3);
  MESHX_CHECK(r_fine.value().model.volumes[0].name == "core_sphere");
  MESHX_CHECK(r_fine.value().model.volumes[0].material == "UO2");
}

MESHX_TEST("Phase 6.2 & 6.10: Cone and thin plate are zero-weld watertight") {
  // Cone (has pole / degenerate edge)
  {
    geom::Model m;
    MESHX_REQUIRE(m.set_shape(BRepPrimAPI_MakeCone(3.0, 0.0, 6.0).Shape()).is_ok());
    auto res = facet_geom_model(m, make_faceting_spec(FacetPreset::Medium, m.bbox().diagonal()));
    MESHX_REQUIRE(res.is_ok());
    MESHX_CHECK(res.value().edge_mismatches == 0);
    MESHX_CHECK(count_volume_open_edges(res.value().model, 0) == 0);
    MESHX_CHECK(res.value().accuracy.max_rel_volume_error < 1e-2);
  }
  // Thin plate (100 x 100 x 0.05)
  {
    geom::Model m;
    MESHX_REQUIRE(m.set_shape(BRepPrimAPI_MakeBox(100.0, 100.0, 0.05).Shape()).is_ok());
    auto res = facet_geom_model(m);
    MESHX_REQUIRE(res.is_ok());
    MESHX_CHECK(count_volume_open_edges(res.value().model, 0) == 0);
    MESHX_CHECK(res.value().accuracy.max_rel_volume_error < 1e-6);
  }
}

MESHX_TEST("Phase 6.3 & 6.4: T-junction sealing and inverted-volume orientation fix") {
  // Build a unit cube where one face is split at midpoint (0.5, 0, 0) creating a T-junction.
  FacetModel fm;
  fm.nodes = {
      {0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0},
      {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1},
      {0.5, 0, 0},  // node 8: midpoint on edge (0, 1)
  };
  FacetSurface s;
  s.global_id = 1;
  s.fwd_vol = 0;
  // Front face (y=0) uses midpoint node 8; bottom face (z=0) still uses edge (0, 1)!
  s.tris = {
      {0, 2, 1}, {0, 3, 2},        // bottom (has edge 1->0)
      {4, 5, 6}, {4, 6, 7},        // top
      {0, 8, 5}, {8, 1, 5}, {0, 5, 4},  // front (split at node 8!)
      {2, 3, 7}, {2, 7, 6},        // back
      {0, 4, 7}, {0, 7, 3},        // left
      {1, 2, 6}, {1, 6, 5},        // right
  };
  // Invert all triangles to also test orient_volumes_outward!
  for (auto& t : s.tris) std::swap(t[1], t[2]);

  fm.surfaces.push_back(std::move(s));
  fm.volumes.push_back(FacetVolume{1, "cracked_cube", "steel", {0}, {}, 0, {}});

  MESHX_CHECK(count_volume_open_edges(fm, 0) > 0);
  const std::size_t splits = seal_volume_tjunctions(fm, 0, 1e-5);
  MESHX_CHECK(splits >= 1);
  MESHX_CHECK(count_volume_open_edges(fm, 0) == 0);

  MESHX_CHECK(volume_signed_volume(fm, 0) < 0.0);
  MESHX_CHECK(orient_volumes_outward(fm) == 1);
  MESHX_APPROX(volume_signed_volume(fm, 0), 1.0, 1e-12);
}

MESHX_TEST("Global and local per-surface/per-volume mesh sizes stay 100% watertight") {
  geom::Model m;
  MESHX_REQUIRE(m.set_shape(BRepPrimAPI_MakeBox(10.0, 10.0, 10.0).Shape()).is_ok());

  // 1. Global max_mesh_size = 2.5 enforces max_edge_length <= 2.5
  FacetingSpec global_spec;
  global_spec.max_mesh_size = 2.5;
  auto r_glob = facet_geom_model(m, global_spec);
  MESHX_REQUIRE(r_glob.is_ok());
  MESHX_CHECK(count_volume_open_edges(r_glob.value().model, 0) == 0);
  MESHX_CHECK(r_glob.value().quality.max_edge_length <= 2.5001);
  MESHX_APPROX(volume_signed_volume(r_glob.value().model, 0), 1000.0, 1e-6);

  // 2. Local per-surface max_mesh_size = 1.5 refines surface #1 conformally with 0 open edges
  FacetingSpec local_spec;
  local_spec.per_surface[m.surfaces()[0].id] = FacetingOverride{0.0, 0.0, 0.0, 1.5};
  auto r_loc = facet_geom_model(m, local_spec);
  MESHX_REQUIRE(r_loc.is_ok());
  MESHX_CHECK(count_volume_open_edges(r_loc.value().model, 0) == 0);
  MESHX_CHECK(r_loc.value().quality.total_triangles > 40);
  MESHX_APPROX(volume_signed_volume(r_loc.value().model, 0), 1000.0, 1e-6);
}

MESHX_TEST("Gmsh backend: .geo script generation, .msh v4.1 parser, and topology mapping") {
  geom::Model m;
  MESHX_REQUIRE(m.set_shape(BRepPrimAPI_MakeBox(10.0, 10.0, 10.0).Shape()).is_ok());
  m.volumes_mut()[0].name = "steel_block";
  m.volumes_mut()[0].material = "steel";

  FacetingSpec spec;
  spec.backend = MesherBackend::Gmsh;
  spec.min_mesh_size = 0.5;
  spec.max_mesh_size = 2.0;
  spec.angular_deg = 12.0;
  spec.per_surface[m.surfaces()[0].id] = FacetingOverride{0.0, 0.0, 0.0, 0.8};

  const std::string geo = build_gmsh_geo_script("model.brep", "mesh.msh", m, spec);
  MESHX_CHECK(geo.find("SetFactory(\"OpenCASCADE\");") != std::string::npos);
  MESHX_CHECK(geo.find("Mesh.Algorithm = 5;") != std::string::npos);
  MESHX_CHECK(geo.find("Mesh.AlgorithmSwitchOnFailure = 1;") != std::string::npos);
  MESHX_CHECK(geo.find("Mesh.MeshSizeFromCurvature = 30;") != std::string::npos);
  MESHX_CHECK(geo.find("Mesh.Binary = 1;") != std::string::npos);
  MESHX_CHECK(geo.find("= Restrict;") != std::string::npos);
  MESHX_CHECK(geo.find("Mesh 2;") != std::string::npos);
  const std::string safe_geo = build_gmsh_geo_script("model.brep", "mesh.msh", m, spec, true);
  MESHX_CHECK(safe_geo.find("Mesh.Algorithm = 1;") != std::string::npos);
  MESHX_CHECK(safe_geo.find("Mesh.MeshSizeFromCurvature = 0;") != std::string::npos);
  MESHX_CHECK(safe_geo.find("Mesh.MeshSizeMin = 0.4;") != std::string::npos);
  spec.gmsh_algorithm_2d = 6;
  const std::string frontal_geo = build_gmsh_geo_script("model.brep", "mesh.msh", m, spec);
  MESHX_CHECK(frontal_geo.find("Mesh.Algorithm = 6;") != std::string::npos);
  MESHX_CHECK(frontal_geo.find("Mesh.MaxNumThreads2D = 4;") != std::string::npos);
  const std::string st2d_geo = build_gmsh_geo_script("model.brep", "mesh.msh", m, spec, false, true);
  MESHX_CHECK(st2d_geo.find("Mesh.MaxNumThreads2D = 1;") != std::string::npos);

  geom::Model thin;
  MESHX_REQUIRE(thin.set_shape(BRepPrimAPI_MakeBox(1000.0, 1000.0, 0.2).Shape()).is_ok());
  FacetingSpec thin_spec;
  thin_spec.generate_volume_tets = true;
  const std::string thin_geo = build_gmsh_geo_script("thin.brep", "thin.msh", thin, thin_spec);
  MESHX_CHECK(thin_geo.find("Mesh.MeshSizeFromCurvature = 24;") != std::string::npos);
  MESHX_CHECK(thin_geo.find("Mesh.MeshSizeMin = 0.141421") != std::string::npos);
  MESHX_CHECK(thin_geo.find("= MathEval;") != std::string::npos);
  MESHX_CHECK(thin_geo.find("= Restrict;") != std::string::npos);
  MESHX_CHECK(thin_geo.find("Abs(Boundary{ Volume{1}; })") != std::string::npos);
  MESHX_CHECK(thin_geo.find("Mesh.OptimizeThreshold = 0.01;") != std::string::npos);
  const auto thin_plan = plan_gmsh_sizing(thin, thin_spec);
  MESHX_CHECK(thin_plan.has_ultra_thin);
  MESHX_REQUIRE(thin_plan.thin_volume_max.count(thin.volumes()[0].id.value) == 1);
  MESHX_CHECK(thin_plan.thin_volume_max.at(thin.volumes()[0].id.value) < thin_plan.global_max * 0.65);

  // Synthetic ASCII .msh v4.1 for [0,10]^3 box matching the 6 B-Rep faces.
  const auto msh_path = std::filesystem::temp_directory_path() / "meshx_test_box.msh";
  {
    std::ofstream f(msh_path);
    f << "$MeshFormat\n4.1 0 8\n$EndMeshFormat\n";
    f << "$Entities\n0 0 6 1\n";
    f << "1 0 0 0 0 10 10 0 0\n";
    f << "2 10 0 0 10 10 10 0 0\n";
    f << "3 0 0 0 10 0 10 0 0\n";
    f << "4 0 10 0 10 10 10 0 0\n";
    f << "5 0 0 0 10 10 0 0 0\n";
    f << "6 0 0 10 10 10 10 0 0\n";
    f << "1 0 0 0 10 10 10 0 6 1 2 3 4 5 6\n";
    f << "$EndEntities\n";
    f << "$Nodes\n1 8 1 8\n3 1 0 8\n1 2 3 4 5 6 7 8\n";
    f << "0 0 0\n10 0 0\n10 10 0\n0 10 0\n0 0 10\n10 0 10\n10 10 10\n0 10 10\n";
    f << "$EndNodes\n";
    f << "$Elements\n6 12 1 12\n";
    f << "2 1 2 2\n1 1 5 8\n2 1 8 4\n";
    f << "2 2 2 2\n3 2 3 7\n4 2 7 6\n";
    f << "2 3 2 2\n5 1 2 6\n6 1 6 5\n";
    f << "2 4 2 2\n7 4 8 7\n8 4 7 3\n";
    f << "2 5 2 2\n9 1 4 3\n10 1 3 2\n";
    f << "2 6 2 2\n11 5 6 7\n12 5 7 8\n";
    f << "$EndElements\n";
  }

  auto parsed = parse_gmsh_msh4(msh_path.string());
  std::filesystem::remove(msh_path);
  MESHX_REQUIRE(parsed.is_ok());
  MESHX_CHECK(parsed.value().surfaces.size() == 6);
  MESHX_CHECK(parsed.value().volumes.size() == 1);

  auto built = build_facet_model_from_gmsh_msh(m, parsed.value());
  MESHX_REQUIRE(built.is_ok());
  FacetModel fm = std::move(built.value());
  orient_volumes_outward(fm);
  MESHX_CHECK(fm.nodes.size() == 8);
  MESHX_CHECK(fm.volumes.size() == 1);
  MESHX_CHECK(fm.volumes[0].name == "steel_block");
  MESHX_CHECK(fm.volumes[0].material == "steel");
  MESHX_CHECK(count_volume_open_edges(fm, 0) == 0);
  MESHX_APPROX(volume_signed_volume(fm, 0), 1000.0, 1e-6);

  if (is_gmsh_available()) {
    auto live = facet_geom_model(m, spec);
    MESHX_REQUIRE(live.is_ok());
    MESHX_CHECK(count_volume_open_edges(live.value().model, 0) == 0);
    MESHX_APPROX(volume_signed_volume(live.value().model, 0), 1000.0, 1e-3);

    FacetingSpec spec3d = spec;
    spec3d.generate_volume_tets = true;
    auto live3d = facet_geom_model(m, spec3d);
    MESHX_REQUIRE(live3d.is_ok());
    MESHX_CHECK(live3d.value().quality.total_tetrahedra > 0);
    MESHX_CHECK(count_volume_open_edges(live3d.value().model, 0) == 0);
    MESHX_APPROX(volume_signed_volume(live3d.value().model, 0), 1000.0, 1e-3);
  } else {
    setenv("MESHX_GMSH_BIN", "/nonexistent/gmsh_binary", 1);
    auto missing = facet_geom_model(m, spec);
    unsetenv("MESHX_GMSH_BIN");
    MESHX_CHECK(missing.is_err());
  }
}

MESHX_TEST("Gmsh 3D conformal tetrahedral mesh shares surface nodes 1-to-1 with DAGMC H5M") {
  geom::Model m;
  MESHX_REQUIRE(m.set_shape(BRepPrimAPI_MakeBox(10.0, 10.0, 10.0).Shape()).is_ok());
  m.volumes_mut()[0].name = "breeder";
  m.volumes_mut()[0].material = "Li4SiO4";

  FacetingSpec spec;
  spec.backend = MesherBackend::Gmsh;
  spec.generate_volume_tets = true;
  spec.max_mesh_size = 5.0;
  const std::string geo = build_gmsh_geo_script("model.brep", "mesh.msh", m, spec);
  MESHX_CHECK(geo.find("Mesh.Algorithm3D = 10;") != std::string::npos);
  MESHX_CHECK(geo.find("Mesh.OptimizeThreshold = 0.2;") != std::string::npos);
  spec.gmsh_algorithm_3d = 4;
  const std::string geo3d = build_gmsh_geo_script("model.brep", "mesh.msh", m, spec);
  MESHX_CHECK(geo3d.find("Mesh.Algorithm3D = 4;") != std::string::npos);
  MESHX_CHECK(geo.find("General.NumThreads = ") != std::string::npos);
  MESHX_CHECK(geo.find("Mesh.Binary = 1;") != std::string::npos);
  MESHX_CHECK(geo.find("Mesh 3;") != std::string::npos);

  // Occt backend must cleanly reject 3D volume tets when misconfigured.
  FacetingSpec bad_spec;
  bad_spec.generate_volume_tets = true;
  MESHX_CHECK(facet_geom_model(m, bad_spec).is_err());

  // Synthetic ASCII .msh v4.1 with 8 surface nodes, 1 interior node (5,5,5), 12 surface tris, and 12 tets.
  const auto tmp = std::filesystem::temp_directory_path();
  const auto msh_in = tmp / "meshx_test_vol3d.msh";
  {
    std::ofstream f(msh_in);
    f << "$MeshFormat\n4.1 0 8\n$EndMeshFormat\n";
    f << "$Entities\n0 0 6 1\n";
    f << "1 0 0 0 0 10 10 0 0\n2 10 0 0 10 10 10 0 0\n";
    f << "3 0 0 0 10 0 10 0 0\n4 0 10 0 10 10 10 0 0\n";
    f << "5 0 0 0 10 10 0 0 0\n6 0 0 10 10 10 10 0 0\n";
    f << "1 0 0 0 10 10 10 0 6 1 2 3 4 5 6\n$EndEntities\n";
    f << "$Nodes\n1 9 1 9\n3 1 0 9\n1 2 3 4 5 6 7 8 9\n";
    f << "0 0 0\n10 0 0\n10 10 0\n0 10 0\n0 0 10\n10 0 10\n10 10 10\n0 10 10\n5 5 5\n$EndNodes\n";
    f << "$Elements\n7 24 1 24\n";
    f << "2 1 2 2\n1 1 5 8\n2 1 8 4\n";
    f << "2 2 2 2\n3 2 3 7\n4 2 7 6\n";
    f << "2 3 2 2\n5 1 2 6\n6 1 6 5\n";
    f << "2 4 2 2\n7 4 8 7\n8 4 7 3\n";
    f << "2 5 2 2\n9 1 4 3\n10 1 3 2\n";
    f << "2 6 2 2\n11 5 6 7\n12 5 7 8\n";
    f << "3 1 4 12\n";
    f << "13 1 5 8 9\n14 1 8 4 9\n15 2 3 7 9\n16 2 7 6 9\n";
    f << "17 1 2 6 9\n18 1 6 5 9\n19 4 8 7 9\n20 4 7 3 9\n";
    f << "21 1 4 3 9\n22 1 3 2 9\n23 5 6 7 9\n24 5 7 8 9\n";
    f << "$EndElements\n";
  }

  auto parsed = parse_gmsh_msh4(msh_in.string());
  std::filesystem::remove(msh_in);
  MESHX_REQUIRE(parsed.is_ok());
  MESHX_CHECK(parsed.value().volumes[0].tets.size() == 12);

  auto built = build_facet_model_from_gmsh_msh(m, parsed.value());
  MESHX_REQUIRE(built.is_ok());
  FacetModel fm = std::move(built.value());
  orient_volumes_outward(fm);
  MESHX_CHECK(fm.nodes.size() == 9);
  MESHX_CHECK(total_tetrahedra(fm) == 12);
  MESHX_CHECK(count_volume_open_edges(fm, 0) == 0);
}

MESHX_TEST("Native binary Gmsh MSH v4.1 parser decodes without gmsh subprocess") {
  const auto bin_msh = std::filesystem::temp_directory_path() / "meshx_test_bin41.msh";
  {
    std::ofstream f(bin_msh, std::ios::binary);
    auto wr = [&](const auto& v) { f.write(reinterpret_cast<const char*>(&v), sizeof(v)); };
    f << "$MeshFormat\n4.1 1 " << sizeof(std::size_t) << "\n";
    const std::int32_t one = 1;
    wr(one);
    f << "\n$EndMeshFormat\n$Entities\n";
    const std::size_t np = 0, nc = 0, ns = 1, nv = 1;
    wr(np); wr(nc); wr(ns); wr(nv);
    const int s_tag = 1;
    const double s_bb[6] = {0, 0, 0, 1, 1, 0};
    const std::size_t zero = 0, nb_v = 1;
    wr(s_tag); wr(s_bb); wr(zero); wr(zero);
    const int v_tag = 1, sb = 1;
    const double v_bb[6] = {0, 0, 0, 1, 1, 1};
    wr(v_tag); wr(v_bb); wr(zero); wr(nb_v); wr(sb);
    f << "\n$EndEntities\n$Nodes\n";
    const std::size_t nblk = 1, ntot = 4, min_t = 1, max_t = 4;
    wr(nblk); wr(ntot); wr(min_t); wr(max_t);
    const int dim3 = 3, ent1 = 1, param0 = 0;
    wr(dim3); wr(ent1); wr(param0); wr(ntot);
    const std::size_t tags[4] = {1, 2, 3, 4};
    const double coords[12] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
    wr(tags); wr(coords);
    f << "\n$EndNodes\n$Elements\n";
    const std::size_t eblk = 2, etot = 2, e_min = 1, e_max = 2;
    wr(eblk); wr(etot); wr(e_min); wr(e_max);
    const int dim2 = 2, tri2 = 2, tet4 = 4;
    const std::size_t cnt1 = 1;
    wr(dim2); wr(s_tag); wr(tri2); wr(cnt1);
    const std::size_t tri_rec[4] = {1, 1, 2, 3};
    wr(tri_rec);
    wr(dim3); wr(v_tag); wr(tet4); wr(cnt1);
    const std::size_t tet_rec[5] = {2, 1, 2, 3, 4};
    wr(tet_rec);
    f << "\n$EndElements\n";
  }

  setenv("MESHX_GMSH_BIN", "/nonexistent/gmsh_binary", 1);
  auto parsed = parse_gmsh_msh4(bin_msh.string());
  unsetenv("MESHX_GMSH_BIN");
  std::filesystem::remove(bin_msh);

  MESHX_REQUIRE(parsed.is_ok());
  MESHX_CHECK(parsed.value().nodes.size() == 4);
  MESHX_CHECK(parsed.value().surfaces.size() == 1);
  MESHX_CHECK(parsed.value().surfaces[0].tris.size() == 1);
  MESHX_CHECK(parsed.value().volumes.size() == 1);
  MESHX_CHECK(parsed.value().volumes[0].tets.size() == 1);
}

MESHX_TEST("OCCT TKMesh handles torus seams, large min_mesh_size recovery, and open-vertex welding") {
  // 1. Torus (double-periodic seam edges) + oversized min_mesh_size recovery
  geom::Model torus;
  MESHX_REQUIRE(torus.set_shape(BRepPrimAPI_MakeTorus(10.0, 2.0).Shape()).is_ok());
  FacetingSpec spec = make_faceting_spec(FacetPreset::Medium, torus.bbox().diagonal());
  spec.min_mesh_size = 5.0;  // larger than minor radius; AdjustMinSize keeps faces meshed
  auto tres = facet_geom_model(torus, spec);
  MESHX_REQUIRE(tres.is_ok());
  MESHX_CHECK(tres.value().edge_mismatches == 0);
  MESHX_CHECK(count_volume_open_edges(tres.value().model, 0) == 0);
  MESHX_CHECK(tres.value().quality.total_triangles > 20);

  // 2. Open-vertex welding closes unshared coincident corner nodes on a cube
  FacetModel cracked;
  cracked.nodes = {
      {0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0},
      {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1},
      {0, 0, 0},  // node 8: coincident duplicate of node 0 used by bottom face
  };
  FacetSurface s;
  s.global_id = 1;
  s.fwd_vol = 0;
  s.tris = {
      {8, 2, 1}, {8, 3, 2}, {4, 5, 6}, {4, 6, 7},
      {0, 1, 5}, {0, 5, 4}, {2, 3, 7}, {2, 7, 6},
      {0, 4, 7}, {0, 7, 3}, {1, 2, 6}, {1, 6, 5},
  };
  cracked.surfaces.push_back(std::move(s));
  cracked.volumes.push_back(FacetVolume{1, "split_corner", "steel", {0}, {}, 0, {}});
  MESHX_CHECK(count_volume_open_edges(cracked, 0) > 0);
  MESHX_CHECK(seal_volume_tjunctions(cracked, 0, 1e-5) >= 1);
  MESHX_CHECK(count_volume_open_edges(cracked, 0) == 0);
}

MESHX_TEST("Phase F1: Entity-restricted Gmsh sizing, TET10 order-2, FEM sets, and auto_refine") {
  geom::Model gm;
  MESHX_REQUIRE(gm.set_shape(BRepPrimAPI_MakeSphere(5.0).Shape()).is_ok());
  gm.volumes_mut()[0].name = "core";
  gm.volumes_mut()[0].material = "fuel";
  gm.surfaces_mut()[0].bc = "Convection";

  // 1. Verify entity-restricted Restrict fields + Order 2 in generated .geo script
  FacetingSpec spec;
  spec.backend = MesherBackend::Gmsh;
  spec.generate_volume_tets = true;
  spec.element_order = 2;
  spec.per_volume[gm.volumes()[0].id] = {0.0, 0.0, 0.3, 1.8};
  spec.per_surface[gm.surfaces()[0].id] = {0.0, 0.0, 0.2, 1.5};
  if (!gm.curves().empty()) {
    spec.per_curve[gm.curves()[0].id] = {0.0, 0.0, 0.2, 1.0};
  }
  spec.hotspots.push_back(LocalMeshHotspot{{0.0, 0.0, 0.0}, 1.0, 0.25});
  const std::string geo = build_gmsh_geo_script("a.brep", "a.msh", gm, spec);
  MESHX_CHECK(geo.find("= Restrict;") != std::string::npos);
  MESHX_CHECK(geo.find("= Distance;") != std::string::npos);
  MESHX_CHECK(geo.find("= Threshold;") != std::string::npos);
  MESHX_CHECK(geo.find("= Ball;") != std::string::npos);
  MESHX_CHECK(geo.find("= Box;") == std::string::npos);
  MESHX_CHECK(geo.find("Mesh.ElementOrder = 2;") != std::string::npos);
  spec.hotspots.clear();

  // 2. Live quadratic Gmsh TET10 + TRI6 execution + FEM block/sideset/nodeset sync
  if (is_gmsh_available()) {
    auto fres = facet_geom_model(gm, spec);
    MESHX_REQUIRE(fres.is_ok());
    const FacetModel& fm = fres.value().model;
    MESHX_CHECK(fm.elem_order == 2);
    MESHX_CHECK(total_tri6(fm) > 0);
    MESHX_CHECK(total_tet10(fm) > 0);
    MESHX_CHECK(fm.volumes[0].block_id == 1);
    MESHX_REQUIRE(fm.sidesets.size() == 1);
    MESHX_CHECK(fm.sidesets[0].bc_type == "Convection");
    const auto snodes = collect_surface_node_indices(fm, {1});
    MESHX_CHECK(!snodes.empty());
  }

  // 3. Conformal verification-driven auto_refine converges to tight volume accuracy
  FacetingSpec coarse_spec;
  coarse_spec.backend = MesherBackend::Occt;
  coarse_spec.deflection = 0.8;  // deliberately coarse (~>5% sphere volume error)
  coarse_spec.angular_deg = 40.0;
  AutoRefineOptions aropts;
  aropts.max_iters = 5;
  aropts.max_rel_volume_error = 0.005;
  auto rref = auto_refine_geom_model(gm, coarse_spec, aropts);
  MESHX_REQUIRE(rref.is_ok());
  MESHX_CHECK(rref.value().converged);
  MESHX_CHECK(rref.value().iterations_run >= 2);
  MESHX_CHECK(rref.value().total_open_edges == 0);
  MESHX_CHECK(rref.value().faceting.accuracy.max_rel_volume_error <= 0.005);
  MESHX_CHECK(!rref.value().refined_volumes.empty());

  if (is_gmsh_available()) {
    FacetingSpec tet_spec;
    tet_spec.backend = MesherBackend::Gmsh;
    tet_spec.generate_volume_tets = true;
    tet_spec.max_mesh_size = 2.0;
    auto gref = auto_refine_geom_model(gm, tet_spec, aropts);
    MESHX_REQUIRE(gref.is_ok());
    MESHX_CHECK(gref.value().converged);
    MESHX_CHECK(gref.value().inverted_tets == 0);
    MESHX_CHECK(gref.value().min_scaled_jacobian > 0.1);
  }
}
