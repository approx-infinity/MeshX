// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Ax2.hxx>
#include <gp_Pnt.hxx>

#include <filesystem>

#include "meshx/api/project.hpp"
#include "meshx/facet/faceting.hpp"
#include "meshx/facet/gmsh_facet.hpp"
#include "meshx/fem/exodus_io.hpp"
#include "meshx/fem/fem_mesh.hpp"
#include "meshx/geom/model.hpp"
#include "meshx/geom/persistence.hpp"
#include "meshx/verify/fem_verify.hpp"

using namespace meshx;

MESHX_TEST("Phase F6: Skewed sliver tet triggers aspect-ratio, dihedral, and marker diagnostics") {
  FacetModel m;
  m.nodes = {
      {0.0, 0.0, 0.0},
      {1.0, 0.0, 0.0},
      {0.5, 0.01, 0.0},
      {0.5, 0.005, 0.0005},
  };
  FacetVolume v{1, "sliver", "steel", {}, {{0, 1, 2, 3}}, 1, {}};
  m.volumes.push_back(std::move(v));
  skin_tet_volumes_to_surfaces(m);

  verify::FemVerifyOptions opts;
  opts.min_scaled_jacobian = 0.10;
  opts.max_aspect_ratio = 20.0;
  opts.min_dihedral_deg = 10.0;
  const verify::FemVerifyReport rep = verify::verify_fem_mesh(m, nullptr, opts);

  MESHX_CHECK(rep.conformal_boundary);
  MESHX_CHECK(rep.inverted_tets == 0);
  MESHX_CHECK(rep.poor_tets == 1);
  MESHX_CHECK(rep.max_aspect_ratio > 20.0);
  MESHX_CHECK(rep.min_dihedral_deg < 10.0);
  MESHX_REQUIRE(rep.markers.size() == 1);
  MESHX_APPROX(rep.markers[0].centroid.x, 0.5, 1e-6);
}

MESHX_TEST("Per-block tet optimizer eliminates poor interior sliver via 2-3 flip and smoothing") {
  FacetModel m;
  m.nodes = {
      {0.0, 0.0, 0.0},   // 0
      {1.0, 0.0, 0.0},   // 1
      {0.0, 1.0, 0.0},   // 2
      {0.2, 0.2, 0.01},  // 3 (nearly coplanar with 0-1-2 -> poor sliver)
      {0.2, 0.2, 1.0},   // 4 (top apex)
      {0.2, 0.2, -1.0},  // 5 (bottom apex)
  };
  // Surface boundary of bipyramid (0,1,2) equatorial ring + apices 4, 5 (node 3 is interior)
  FacetSurface s;
  s.global_id = 1;
  s.fwd_vol = 0;
  s.tris = {{0, 2, 4}, {2, 1, 4}, {1, 0, 4}, {0, 1, 5}, {1, 2, 5}, {2, 0, 5}};
  m.surfaces.push_back(s);
  // Partition bipyramid using interior node 3 inside top half (0,1,2,4) plus bottom tet (0,2,1,5)
  FacetVolume v;
  v.global_id = 1;
  v.name = "bipyramid";
  v.block_id = 1;
  v.surf_indices = {0};
  v.tets = {
      {0, 1, 2, 3}, {0, 2, 4, 3}, {2, 1, 4, 3}, {1, 0, 4, 3}, {0, 2, 1, 5},
  };
  m.volumes.push_back(std::move(v));

  const auto before = verify::verify_fem_mesh(m);
  MESHX_REQUIRE(before.conformal_boundary);
  MESHX_CHECK(before.min_scaled_jacobian < 0.08);
  const std::size_t ops = optimize_fem_blocks(m, nullptr, 0.20);
  MESHX_CHECK(ops > 0);
  const auto after = verify::verify_fem_mesh(m);
  MESHX_CHECK(after.conformal_boundary);
  MESHX_CHECK(after.inverted_tets == 0);
  MESHX_CHECK(after.min_scaled_jacobian > before.min_scaled_jacobian);
}

MESHX_TEST("Fast straight-edged TET10 promotion deduplicates edges and matches Gmsh edge order") {
  FacetModel m;
  m.nodes = {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}, {1.0, 1.0, 1.0}};
  FacetSurface s;
  s.global_id = 1;
  s.fwd_vol = 0;
  s.tris = {{0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {1, 2, 4}, {1, 4, 3}, {2, 3, 4}};
  m.surfaces.push_back(s);
  FacetVolume v;
  v.global_id = 1;
  v.block_id = 1;
  v.surf_indices = {0};
  v.tets = {{0, 1, 2, 3}, {1, 2, 3, 4}};
  m.volumes.push_back(std::move(v));

  promote_fem_mesh_to_order2(m);
  MESHX_CHECK(m.elem_order == 2);
  MESHX_REQUIRE(m.surfaces[0].tri6.size() == 6);
  MESHX_REQUIRE(m.volumes[0].tet10.size() == 2);
  MESHX_CHECK(m.nodes.size() == 14);  // 5 corners + 9 unique edges across 2 face-sharing tets
  const auto& t0 = m.volumes[0].tet10[0];
  MESHX_APPROX(length(m.nodes[t0[8]] - (m.nodes[t0[2]] + m.nodes[t0[3]]) * 0.5), 0.0, 1e-12);
  MESHX_APPROX(length(m.nodes[t0[9]] - (m.nodes[t0[1]] + m.nodes[t0[3]]) * 0.5), 0.0, 1e-12);
  const auto rep = verify::verify_fem_mesh(m);
  MESHX_CHECK(rep.passed);
  MESHX_CHECK(rep.conformal_boundary);
  MESHX_CHECK(rep.total_tet10 == 2);

  if (is_gmsh_available()) {
    geom::Model gm;
    MESHX_REQUIRE(gm.set_shape(BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 2.0, 4.0).Shape()).is_ok());
    FacetingSpec fast_spec;
    fast_spec.backend = MesherBackend::Gmsh;
    fast_spec.generate_volume_tets = true;
    fast_spec.element_order = 2;
    fast_spec.fast_order2 = true;
    fast_spec.max_mesh_size = 1.5;
    const std::string geo = build_gmsh_geo_script("a.brep", "a.msh", gm, fast_spec);
    MESHX_CHECK(geo.find("Mesh.SecondOrderLinear = 1;") != std::string::npos);
    auto r = generate_fem_volume_mesh(gm, fast_spec);
    MESHX_REQUIRE(r.is_ok());
    const auto q = verify::verify_fem_mesh(r.value().model, &gm);
    MESHX_CHECK(q.passed);
    MESHX_CHECK(q.conformal_boundary);
    MESHX_CHECK(q.elem_order == 2);
    MESHX_CHECK(q.total_tet10 > 10);
  }
}

MESHX_TEST("Phase F6: Curved cylinder mesh convergence and thin-wall auto_refine_fem") {
  if (!is_gmsh_available()) return;

  // 1. Cylinder volume error decreases with mesh refinement and TET10 runs cleanly
  {
    TopoDS_Shape cyl = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 4.0, 10.0).Shape();
    geom::Model gm;
    MESHX_REQUIRE(gm.set_shape(cyl).is_ok());
    gm.volumes_mut()[0].name = "vessel";
    gm.volumes_mut()[0].material = "inconel";

    FacetingSpec coarse_spec;
    coarse_spec.backend = MesherBackend::Gmsh;
    coarse_spec.generate_volume_tets = true;
    coarse_spec.max_mesh_size = 5.0;
    auto r_coarse = facet_geom_model(gm, coarse_spec);
    MESHX_REQUIRE(r_coarse.is_ok());
    const auto q_coarse = verify::verify_fem_mesh(r_coarse.value().model, &gm);

    FacetingSpec fine_spec = coarse_spec;
    fine_spec.max_mesh_size = 1.5;
    fine_spec.element_order = 2;
    auto r_fine = facet_geom_model(gm, fine_spec);
    MESHX_REQUIRE(r_fine.is_ok());
    FacetModel fine_mesh = std::move(r_fine.value().model);
    sync_fem_sets_from_mesh(fine_mesh);
    const auto q_fine = verify::verify_fem_mesh(fine_mesh, &gm);

    MESHX_CHECK(q_fine.passed);
    MESHX_CHECK(q_fine.conformal_boundary);
    MESHX_CHECK(q_fine.elem_order == 2);
    MESHX_CHECK(q_fine.total_tet10 > 20);
    MESHX_CHECK(q_fine.max_rel_volume_error <= q_coarse.max_rel_volume_error + 1e-6);
    MESHX_CHECK(q_fine.max_rel_volume_error < 0.02);
  }

  // 2. Curved thin-wall hollow pipe converges via Project::auto_refine_fem + Exodus round-trip
  {
    TopoDS_Shape outer = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 5.0, 8.0).Shape();
    TopoDS_Shape inner = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 4.4, 8.0).Shape();
    TopoDS_Shape pipe = BRepAlgoAPI_Cut(outer, inner).Shape();

    const auto tmp = std::filesystem::temp_directory_path() / "meshx_f6_refine";
    std::filesystem::create_directories(tmp);
    const auto exo_p = tmp / "pipe_refined.exo";
    const auto vtu_p = tmp / "pipe_refined.vtu";
    const auto rec_p = tmp / "pipe_recipe.yaml";
    const auto brep_p = tmp / "pipe.brep";
    {
      geom::Model gm;
      MESHX_REQUIRE(gm.set_shape(pipe).is_ok());
      gm.volumes_mut()[0].name = "cladding_tube";
      gm.volumes_mut()[0].material = "zircaloy";
      MESHX_REQUIRE(geom::save_model_project(gm, (tmp / "proj_tmp").string()).is_ok());
      std::filesystem::copy_file(tmp / "proj_tmp" / "geometry.brep", brep_p,
                                 std::filesystem::copy_options::overwrite_existing);
    }

    api::Recipe rec;
    rec.workbench = "fem";
    rec.input_file = brep_p.string();
    rec.mesher = "gmsh";
    rec.max_mesh_size = 3.5;
    rec.auto_refine = true;
    rec.refine_iters = 3;
    rec.min_jacobian = 0.15;
    rec.output_exo = exo_p.string();
    rec.output_vtu = vtu_p.string();
    MESHX_REQUIRE(api::save_recipe_file(rec, rec_p.string()).is_ok());

    auto loaded = api::load_recipe_file(rec_p.string());
    MESHX_REQUIRE(loaded.is_ok());
    auto res = api::run_recipe(loaded.value());
    MESHX_REQUIRE(res.is_ok());
    MESHX_CHECK(res.value().passed);
    MESHX_CHECK(res.value().watertight);
    MESHX_CHECK(res.value().total_triangles > 50);
    MESHX_REQUIRE(std::filesystem::exists(exo_p));
    MESHX_REQUIRE(std::filesystem::exists(vtu_p));

    auto back = read_exodus(exo_p.string());
    MESHX_REQUIRE(back.is_ok());
    MESHX_CHECK(back.value().volumes.size() == 1);
    MESHX_CHECK(verify::verify_fem_mesh(back.value()).passed);

    std::filesystem::remove_all(tmp);
  }
}

MESHX_TEST("Scoped Auto-Refine refines only user-targeted volumes and skips thin sheets") {
  if (!is_gmsh_available()) return;

  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 8.0, 8.0, 8.0).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(20, 0, 0), 1000.0, 1000.0, 1.0).Shape());

  geom::Model gm;
  MESHX_REQUIRE(gm.set_shape(comp).is_ok());
  FacetingSpec base;
  base.backend = MesherBackend::Gmsh;
  base.generate_volume_tets = true;
  base.max_mesh_size = 200.0;
  base.per_volume[gm.volumes()[0].id] = {0.0, 0.0, 0.4, 4.0};

  AutoRefineOptions opts;
  opts.max_iters = 2;
  opts.min_scaled_jacobian = 0.25;
  auto rref = auto_refine_geom_model(gm, base, opts);
  MESHX_REQUIRE(rref.is_ok());
  // Thin sheet (Vol 2, D/t ~ 1414) must not be flagged for poor SJ refinement.
  for (const auto& vid : rref.value().refined_volumes) {
    MESHX_CHECK(vid == gm.volumes()[0].id);
  }
}

MESHX_TEST("Global Auto-Refine respects max_total_elements and Local Auto-Refine is stateful per edited volume") {
  if (!is_gmsh_available()) return;

  namespace fs = std::filesystem;
  const fs::path tmp = fs::temp_directory_path() / "meshx_stateful_local_refine";
  fs::remove_all(tmp);
  fs::create_directories(tmp);
  const fs::path brep_p = tmp / "two_boxes.brep";
  {
    BRep_Builder b;
    TopoDS_Compound comp;
    b.MakeCompound(comp);
    b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 8.0, 8.0, 8.0).Shape());
    b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(8, 0, 0), 8.0, 8.0, 8.0).Shape());
    geom::Model gm;
    MESHX_REQUIRE(gm.set_shape(comp).is_ok());
    MESHX_REQUIRE(geom::save_model_project(gm, (tmp / "cad_tmp").string()).is_ok());
    fs::copy_file(tmp / "cad_tmp" / "geometry.brep", brep_p,
                  fs::copy_options::overwrite_existing);
  }

  api::Project proj;
  MESHX_REQUIRE(proj.import_cad(brep_p.string()).is_ok());
  MESHX_REQUIRE(proj.imprint(0.0, "tolerant").is_ok());

  api::FemAutoRefineSpec gspec;
  gspec.mesh.mesher = "gmsh";
  gspec.mesh.max_mesh_size = 4.0;
  gspec.max_iters = 3;
  gspec.min_scaled_jacobian = 0.25;
  gspec.max_total_elements = 120;
  MESHX_REQUIRE(proj.auto_refine_fem(gspec).is_ok());
  MESHX_CHECK(proj.tetrahedra_count() > 10);

  proj.set_volume_mesh_size(1, 0.3, 3.0);
  proj.set_volume_mesh_size(2, 0.4, 3.5);
  proj.set_volume_max_elements(2, 200);
  const auto p1 = proj.pending_local_refine_volumes();
  MESHX_REQUIRE(p1.size() == 2);
  MESHX_CHECK(p1[0] == 1);
  MESHX_CHECK(p1[1] == 2);

  api::FemAutoRefineSpec lspec;
  lspec.mesh.mesher = "gmsh";
  lspec.mesh.max_mesh_size = 4.0;
  lspec.max_iters = 2;
  lspec.min_scaled_jacobian = 0.20;
  lspec.max_total_elements = 50000;
  MESHX_REQUIRE(proj.local_auto_refine_fem(lspec).is_ok());
  MESHX_CHECK(proj.pending_local_refine_volumes().empty());

  // Change only Volume 2; only Volume 2 should become pending for the next local refine pass.
  proj.set_volume_mesh_size(2, 0.2, 1.5);
  const auto p2 = proj.pending_local_refine_volumes();
  MESHX_REQUIRE(p2.size() == 1);
  MESHX_CHECK(p2[0] == 2);

  MESHX_REQUIRE(proj.local_auto_refine_fem(lspec).is_ok());
  MESHX_CHECK(proj.pending_local_refine_volumes().empty());
  const auto q = proj.verify_fem(0.10);
  MESHX_REQUIRE(q.is_ok());
  MESHX_CHECK(q.value().conformal_boundary);
  MESHX_CHECK(q.value().inverted_tets == 0);

  // Partial RefinementRegions: Scoped Box on Vol 1 + All-overlapping Painted region on Vol 2
  api::RefinementRegionInfo rbox;
  rbox.shape = 1;  // Box
  rbox.center = {2.0, 2.0, 2.0};
  rbox.size = {2.5, 2.5, 2.5};
  rbox.max_mesh_size = 0.6;
  rbox.max_elements = 120;
  rbox.scoped_only = true;
  rbox.scope_volumes = {1};
  const std::uint32_t id1 = proj.add_refinement_region(rbox);

  api::RefinementRegionInfo rpaint;
  rpaint.shape = 3;  // Painted
  rpaint.points = {{12.0, 4.0, 4.0}, {13.0, 4.0, 4.0}};
  rpaint.radius = 1.5;
  rpaint.max_mesh_size = 0.7;
  rpaint.scoped_only = false;
  const std::uint32_t id2 = proj.add_refinement_region(rpaint);

  MESHX_REQUIRE(proj.pending_local_refine_regions().size() == 2);
  MESHX_REQUIRE(proj.local_auto_refine_fem(lspec).is_ok());
  MESHX_CHECK(proj.pending_local_refine_regions().empty());
  const auto rcnts = proj.region_element_counts();
  MESHX_CHECK(rcnts.at(id1) > 0);
  MESHX_CHECK(rcnts.at(id2) > 0);

  // Update only Region 2; only Region 2 should become pending for the next pass.
  rpaint.max_mesh_size = 0.45;
  MESHX_REQUIRE(proj.update_refinement_region(id2, rpaint));
  const auto pr2 = proj.pending_local_refine_regions();
  MESHX_REQUIRE(pr2.size() == 1);
  MESHX_CHECK(pr2[0] == id2);
  MESHX_REQUIRE(proj.local_auto_refine_fem(lspec).is_ok());
  MESHX_CHECK(proj.pending_local_refine_regions().empty());

  // 2 disjoint solids: explicit Painted region refines Vol 1 in 1 pass and keeps Vol 2 untouched
  {
    const fs::path dj_p = tmp / "disjoint_boxes.brep";
    BRep_Builder b2;
    TopoDS_Compound c2;
    b2.MakeCompound(c2);
    b2.Add(c2, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 8.0, 8.0, 8.0).Shape());
    b2.Add(c2, BRepPrimAPI_MakeBox(gp_Pnt(30, 0, 0), 8.0, 8.0, 8.0).Shape());
    geom::Model g2;
    MESHX_REQUIRE(g2.set_shape(c2).is_ok());
    MESHX_REQUIRE(geom::save_model_project(g2, (tmp / "dj_tmp").string()).is_ok());
    fs::copy_file(tmp / "dj_tmp" / "geometry.brep", dj_p, fs::copy_options::overwrite_existing);

    api::Project p_dj;
    MESHX_REQUIRE(p_dj.import_cad(dj_p.string()).is_ok());
    api::FemAutoRefineSpec dj_spec;
    dj_spec.mesh.mesher = "gmsh";
    dj_spec.mesh.max_mesh_size = 4.0;
    dj_spec.max_iters = 4;
    MESHX_REQUIRE(p_dj.auto_refine_fem(dj_spec).is_ok());
    const std::size_t v2_before = p_dj.volume_tet_counts().at(2);

    api::RefinementRegionInfo rp;
    rp.shape = 3;
    rp.points = {{4.0, 4.0, 0.0}};
    rp.radius = 2.0;
    rp.max_mesh_size = 1.2;
    p_dj.add_refinement_region(rp);
    MESHX_REQUIRE(p_dj.local_auto_refine_fem(dj_spec).is_ok());
    MESHX_CHECK(p_dj.volume_tet_counts().at(2) == v2_before);
    MESHX_CHECK(p_dj.volume_tet_counts().at(1) > v2_before);
    const auto q_dj = p_dj.verify_fem(0.10);
    MESHX_REQUIRE(q_dj.is_ok());
    MESHX_CHECK(q_dj.value().conformal_boundary);
    MESHX_CHECK(q_dj.value().inverted_tets == 0);
  }

  // Regression: Millimeter STEP/CAD import (source_unit != working_unit) must NOT double-scale
  // sub-components during local_auto_refine_fem; refining Vol 2 Painted patch must increase Vol 2 tets.
  {
    const fs::path mm_p = tmp / "disjoint_mm.brep";
    BRep_Builder b3;
    TopoDS_Compound c3;
    b3.MakeCompound(c3);
    b3.Add(c3, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 80.0, 80.0, 80.0).Shape());
    b3.Add(c3, BRepPrimAPI_MakeBox(gp_Pnt(200, 0, 0), 80.0, 80.0, 80.0).Shape());
    MESHX_REQUIRE(BRepTools::Write(c3, mm_p.string().c_str()));

    api::Project p_mm;
    MESHX_REQUIRE(p_mm.import_cad(mm_p.string(), "mm").is_ok());
    api::FemAutoRefineSpec mm_spec;
    mm_spec.mesh.mesher = "gmsh";
    mm_spec.mesh.max_mesh_size = 4.0;
    mm_spec.max_iters = 2;
    MESHX_REQUIRE(p_mm.auto_refine_fem(mm_spec).is_ok());
    const std::size_t v1_before = p_mm.volume_tet_counts().at(1);
    const std::size_t v2_before = p_mm.volume_tet_counts().at(2);

    api::RefinementRegionInfo rp2;
    rp2.shape = 3;
    rp2.points = {{24.0, 4.0, 0.0}};
    rp2.radius = 2.0;
    rp2.max_mesh_size = 0.8;
    p_mm.add_refinement_region(rp2);
    MESHX_REQUIRE(p_mm.local_auto_refine_fem(mm_spec).is_ok());
    MESHX_CHECK(p_mm.volume_tet_counts().at(1) == v1_before);
    MESHX_CHECK(p_mm.volume_tet_counts().at(2) > v2_before * 2);
  }

  // Dense multi-point Painted patch (>24 seeds) must leave NO central coarse hole triangles
  {
    const fs::path p_patch = tmp / "patch_box.brep";
    MESHX_REQUIRE(BRepTools::Write(BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 20.0, 20.0, 10.0).Shape(),
                                   p_patch.string().c_str()));
    api::Project p_cov;
    MESHX_REQUIRE(p_cov.import_cad(p_patch.string(), "cm").is_ok());
    api::FemAutoRefineSpec cspec;
    cspec.mesh.mesher = "gmsh";
    cspec.mesh.max_mesh_size = 5.0;
    cspec.max_iters = 2;
    api::RefinementRegionInfo pr;
    pr.shape = 3;
    pr.radius = 0.8;
    pr.max_mesh_size = 0.6;
    for (int ix = 0; ix < 6; ++ix) {
      for (int iy = 0; iy < 6; ++iy) {
        pr.points.push_back({7.5 + ix * 1.0, 7.5 + iy * 1.0, 0.0});
      }
    }
    p_cov.add_refinement_region(pr);
    MESHX_REQUIRE(p_cov.local_auto_refine_fem(cspec).is_ok());
    const auto mb = p_cov.mesh_buffer();
    double max_core_edge = 0.0;
    double min_far_edge = 1e9;
    for (const auto& t : mb.triangles) {
      const Vec3 &a = mb.nodes[t[0]], &b = mb.nodes[t[1]], &c = mb.nodes[t[2]];
      const Vec3 cen = (a + b + c) / 3.0;
      const double emax = std::max({length(b - a), length(c - b), length(a - c)});
      if (std::abs(cen.z) < 1e-4 && cen.x >= 8.0 && cen.x <= 12.0 && cen.y >= 8.0 && cen.y <= 12.0) {
        max_core_edge = std::max(max_core_edge, emax);
      } else if (std::abs(cen.z) < 1e-4 && (cen.x <= 4.0 || cen.x >= 16.0 || cen.y <= 4.0 || cen.y >= 16.0)) {
        min_far_edge = std::min(min_far_edge, emax);
      }
    }
    MESHX_CHECK(max_core_edge > 0.0);
    MESHX_CHECK(max_core_edge <= 1.2);
    MESHX_CHECK(min_far_edge >= 2.0);
  }

  fs::remove_all(tmp);
}

MESHX_TEST("Adaptive conformal repair snaps curved CAD surfaces and preserves zero hanging nodes") {
  if (!is_gmsh_available()) return;
  geom::Model gm;
  MESHX_REQUIRE(gm.set_shape(
      BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 4.0, 6.0).Shape()).is_ok());
  FacetingSpec sp;
  sp.backend = MesherBackend::Gmsh;
  sp.generate_volume_tets = true;
  sp.max_mesh_size = 4.0;
  sp.angular_deg = 45.0;
  auto r = generate_fem_volume_mesh(gm, sp);
  MESHX_REQUIRE(r.is_ok());
  FacetModel mesh = std::move(r.value().model);
  const auto before_acc = audit_faceting_accuracy(gm, mesh);
  AutoRefineOptions aopts;
  aopts.min_scaled_jacobian = 0.25;
  aopts.max_rel_volume_error = 0.005;
  const std::size_t splits = adaptive_conformal_refine_fem(mesh, &gm, {0}, aopts);
  MESHX_CHECK(splits > 0);
  const auto after_acc = audit_faceting_accuracy(gm, mesh);
  const auto rep = verify::verify_fem_mesh(mesh, &gm);
  MESHX_CHECK(rep.conformal_boundary);
  MESHX_CHECK(rep.inverted_tets == 0);
  MESHX_CHECK(after_acc.max_rel_volume_error < before_acc.max_rel_volume_error);
}
