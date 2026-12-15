// SPDX-License-Identifier: BSD-3-Clause
#include "test_runner.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <STEPControl_Writer.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Pnt.hxx>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "meshx/api/c_api.h"
#include "meshx/api/project.hpp"
#include "meshx/api/python_cad.hpp"

using namespace meshx::api;

MESHX_TEST("Phase 9.1 & 9.2: End-to-end Project facade and Recipe pipeline") {
  const auto tmp = std::filesystem::temp_directory_path();
  const auto step_path = tmp / "meshx_p9_two_blocks.step";
  const auto h5m_path = tmp / "meshx_p9_out.h5m";
  const auto vtk_path = tmp / "meshx_p9_out.vtk";
  const auto rep_path = tmp / "meshx_p9_report.json";
  const auto recipe_path = tmp / "meshx_p9_recipe.yaml";

  // Write a two-block touching STEP file (in mm: 20x20x20 mm = 2x2x2 cm each).
  BRep_Builder b;
  TopoDS_Compound comp;
  b.MakeCompound(comp);
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 20, 20, 20).Shape());
  b.Add(comp, BRepPrimAPI_MakeBox(gp_Pnt(20, 0, 0), 20, 20, 20).Shape());
  STEPControl_Writer w;
  w.Transfer(comp, STEPControl_AsIs);
  MESHX_REQUIRE(w.Write(step_path.string().c_str()) == IFSelect_RetDone);

  // 1. Project facade end-to-end
  Project p;
  MESHX_REQUIRE(p.import_cad(step_path.string()).is_ok());
  MESHX_REQUIRE(p.volumes().size() == 2);
  MESHX_REQUIRE(p.heal().is_ok());
  MESHX_REQUIRE(p.imprint().is_ok());
  MESHX_CHECK(p.assign_material({1}, "fuel") == 1);
  MESHX_CHECK(p.assign_material({2}, "shield") == 1);
  MESHX_CHECK(p.unassigned_volumes().empty());
  p.enable_graveyard(0.20, 0.0, 2.0);
  MESHX_REQUIRE(p.facet(0.05, 15.0).is_ok());
  MESHX_CHECK(!p.mesh_buffer().triangles.empty());

  auto vres = p.verify(500, 200, true);
  MESHX_REQUIRE(vres.is_ok());
  MESHX_CHECK(vres.value().passed);
  MESHX_CHECK(vres.value().watertight);
  MESHX_CHECK(vres.value().total_volumes == 3);  // 2 blocks + graveyard

  MESHX_REQUIRE(p.export_dagmc(h5m_path.string(), vtk_path.string(), rep_path.string()).is_ok());
  MESHX_CHECK(std::filesystem::exists(h5m_path));
  MESHX_CHECK(std::filesystem::exists(vtk_path));
  MESHX_CHECK(std::filesystem::exists(rep_path));

  // Verify exported .h5m standalone
  auto hv = verify_h5m_file(h5m_path.string(), 500);
  MESHX_REQUIRE(hv.is_ok());
  MESHX_CHECK(hv.value().passed);
  MESHX_CHECK(hv.value().watertight);

  // 2. Declarative Recipe file -> run_recipe
  {
    std::ofstream out{recipe_path};
    out << "units: cm\n"
        << "input: " << step_path.string() << "\n"
        << "heal: true\n"
        << "imprint: true\n"
        << "overlaps: error\n"
        << "material: *=steel\n"
        << "graveyard: true\n"
        << "deflection: 0.05\n"
        << "ray_samples: 300\n"
        << "output: " << h5m_path.string() << "\n";
  }
  auto r_loaded = load_recipe_file(recipe_path.string());
  MESHX_REQUIRE(r_loaded.is_ok());
  auto r_run = run_recipe(r_loaded.value());
  MESHX_REQUIRE(r_run.is_ok());
  MESHX_CHECK(r_run.value().watertight);

  std::filesystem::remove(step_path);
  std::filesystem::remove(h5m_path);
  std::filesystem::remove(vtk_path);
  std::filesystem::remove(rep_path);
  std::filesystem::remove(recipe_path);
}

MESHX_TEST("Volumetric Tet4 .h5m export via Project facade and reload") {
  if (!is_gmsh_backend_available()) return;
  const auto tmp = std::filesystem::temp_directory_path();
  const auto step_p = tmp / "meshx_tet_h5m_src.step";
  const auto surf_h5m = tmp / "meshx_tet_h5m_surf.h5m";
  const auto tet_h5m = tmp / "meshx_tet_h5m_vol.h5m";

  STEPControl_Writer w;
  w.Transfer(BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 20, 20, 20).Shape(), STEPControl_AsIs);
  MESHX_REQUIRE(w.Write(step_p.string().c_str()) == IFSelect_RetDone);

  Project p;
  MESHX_REQUIRE(p.import_cad(step_p.string()).is_ok());
  MESHX_CHECK(p.assign_material({1}, "steel") == 1);
  MESHX_REQUIRE(p.facet(0.0, 15.0, {}, {}, 0.8, 1.2, "gmsh", true, 5, 10).is_ok());
  MESHX_REQUIRE(p.tetrahedra_count() > 0);
  MESHX_REQUIRE(p.export_dagmc(surf_h5m.string(), "", "", "", tet_h5m.string()).is_ok());

  Project p_surf, p_vol;
  MESHX_REQUIRE(p_surf.import_cad(surf_h5m.string()).is_ok());
  MESHX_CHECK(p_surf.tetrahedra_count() == 0);
  MESHX_REQUIRE(p_vol.import_cad(tet_h5m.string()).is_ok());
  MESHX_CHECK(p_vol.tetrahedra_count() == p.tetrahedra_count());
  MESHX_CHECK(p_vol.volumes()[0].material == "steel");

  std::filesystem::remove(step_p);
  std::filesystem::remove(surf_h5m);
  std::filesystem::remove(tet_h5m);
}

MESHX_TEST("Python CAD script import (Paramak/CadQuery bridge, units, materials, colors)") {
  namespace fs = std::filesystem;
  const fs::path work = fs::temp_directory_path() / "meshx_pycad_unit_test";
  fs::remove_all(work);
  fs::create_directories(work / "OCP");

  // Generate genuine OCCT ASCII BREP for two touching 10x10x10 solids.
  TopoDS_Shape s1 = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 10, 10, 10).Shape();
  TopoDS_Shape s2 = BRepPrimAPI_MakeBox(gp_Pnt(10, 0, 0), 10, 10, 10).Shape();
  auto to_brep = [](const TopoDS_Shape& sh) {
    std::ostringstream oss;
    BRepTools::Write(sh, oss);
    return oss.str();
  };
  {
    std::ofstream b1(work / "s1.brep"); b1 << to_brep(s1);
    std::ofstream b2(work / "s2.brep"); b2 << to_brep(s2);
  }
  // Minimal fake OCP + cadquery + paramak stack in `work` (picked up via sys.path[0]).
  {
    std::ofstream ocp_init(work / "OCP" / "__init__.py"); ocp_init << "";
    std::ofstream ocp_bt(work / "OCP" / "BRepTools.py");
    ocp_bt << "from pathlib import Path\nclass BRepTools:\n    @staticmethod\n"
              "    def Write_s(comp, path):\n"
              "        # Single-compound test fixture: pick 10x10x10+10x10x10 compound saved alongside\n"
              "        Path(path).write_bytes((Path(__file__).resolve().parents[1] / 'comp.brep').read_bytes())\n"
              "        return True\n";
    std::ofstream ocp_b(work / "OCP" / "BRep.py");
    ocp_b << "class BRep_Builder:\n    def MakeCompound(self, c): pass\n    def Add(self, c, s): pass\n";
    std::ofstream ocp_t(work / "OCP" / "TopoDS.py");
    ocp_t << "class TopoDS_Compound: pass\n";

    BRep_Builder b; TopoDS_Compound comp; b.MakeCompound(comp); b.Add(comp, s1); b.Add(comp, s2);
    std::ofstream cb(work / "comp.brep"); cb << to_brep(comp);

    std::ofstream cq_py(work / "cadquery.py");
    cq_py << "class Shape:\n    def __init__(self, idx): self.wrapped = idx\n"
             "    def Solids(self): return [self]\n";
    std::ofstream pm_py(work / "paramak.py");
    pm_py << "import cadquery\n"
             "class _Comp:\n"
             "    def __init__(self, name, material_tag, color, idx):\n"
             "        self.name = name; self.material_tag = material_tag\n"
             "        self.color = color; self.solid = cadquery.Shape(idx)\n"
             "class BallReactor:\n"
             "    def __init__(self):\n"
             "        self.shapes_and_components = [\n"
             "            _Comp('plasma', 'vacuum', (0.9, 0.2, 0.8), 1),\n"
             "            _Comp('blanket', 'Li4SiO4', (0.2, 0.6, 0.3), 2),\n"
             "        ]\n"
             "    @property\n    def solid(self): return self.shapes_and_components\n";
    std::ofstream script(work / "reactor.py");
    script << "import paramak\nmy_tokamak = paramak.BallReactor()\nprint('built tokamak')\n";
  }

  Project p;
  std::string log;
  // Pass /usr/bin/python3 (or env python3) with source_unit="mm" -> 10mm cube = 1 cm^3!
  const char* py_exe = "/usr/bin/python3";
  MESHX_REQUIRE(p.import_python_script((work / "reactor.py").string(), py_exe, "", "mm", {}, {}, &log).is_ok());
  MESHX_CHECK(log.find("built tokamak") != std::string::npos);
  MESHX_REQUIRE(p.volumes().size() == 2);
  MESHX_CHECK(p.volumes()[0].name == "plasma");
  MESHX_CHECK(p.volumes()[0].material == "vacuum");
  MESHX_CHECK(p.volumes()[1].name == "blanket");
  MESHX_CHECK(p.volumes()[1].material == "Li4SiO4");
  MESHX_CHECK(std::abs(p.volumes()[0].volume - 1.0) < 1e-4);
  MESHX_CHECK(p.volumes()[0].color.r > 0.8f);

  MESHX_REQUIRE(p.imprint().is_ok());
  MESHX_REQUIRE(p.facet(0.02, 15.0).is_ok());
  auto v = p.verify(400, 100, true);
  MESHX_REQUIRE(v.is_ok());
  MESHX_CHECK(v.value().passed);
  MESHX_CHECK(v.value().watertight);

  fs::remove_all(work);
}

MESHX_TEST("Python CAD script import (ParaStell Stellarator/InVesselBuild/MagnetSet)") {
  namespace fs = std::filesystem;
  const fs::path work = fs::temp_directory_path() / "meshx_parastell_unit_test";
  fs::remove_all(work);
  fs::create_directories(work / "OCP");

  TopoDS_Shape s1 = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 10, 10, 10).Shape();
  TopoDS_Shape s2 = BRepPrimAPI_MakeBox(gp_Pnt(10, 0, 0), 10, 10, 10).Shape();
  auto to_brep = [](const TopoDS_Shape& sh) {
    std::ostringstream oss;
    BRepTools::Write(sh, oss);
    return oss.str();
  };
  {
    BRep_Builder b; TopoDS_Compound comp; b.MakeCompound(comp); b.Add(comp, s1); b.Add(comp, s2);
    std::ofstream cb(work / "comp.brep"); cb << to_brep(comp);
  }
  {
    std::ofstream ocp_init(work / "OCP" / "__init__.py"); ocp_init << "";
    std::ofstream ocp_bt(work / "OCP" / "BRepTools.py");
    ocp_bt << "from pathlib import Path\nclass BRepTools:\n    @staticmethod\n"
              "    def Write_s(comp, path):\n"
              "        Path(path).write_bytes((Path(__file__).resolve().parents[1] / 'comp.brep').read_bytes())\n"
              "        return True\n";
    std::ofstream ocp_b(work / "OCP" / "BRep.py");
    ocp_b << "class BRep_Builder:\n    def MakeCompound(self, c): pass\n    def Add(self, c, s): pass\n";
    std::ofstream ocp_t(work / "OCP" / "TopoDS.py");
    ocp_t << "class TopoDS_Compound: pass\n";

    std::ofstream cq_py(work / "cadquery.py");
    cq_py << "class Shape:\n    def __init__(self, idx): self.wrapped = idx\n"
             "    def Solids(self): return [self]\n";
    std::ofstream ps_py(work / "parastell.py");
    ps_py << "import cadquery\n"
             "class _RB:\n"
             "    def __init__(self): self.radial_build = {'first_wall': {'mat_tag': 'tungsten'}}\n"
             "class _IVB:\n"
             "    def __init__(self):\n"
             "        self.use_pydagmc = False; self.radial_build = _RB()\n"
             "        self.Components = {'first_wall': cadquery.Shape(1)}\n"
             "    def extract_solids_and_mat_tags(self): return [self.Components['first_wall']], ['tungsten']\n"
             "class _Mag:\n"
             "    def __init__(self):\n"
             "        self.mat_tag = 'copper'\n"
             "        self.coil_solids = [[cadquery.Shape(2)]]\n"
             "        self.all_coil_solids = [self.coil_solids[0][0]]\n"
             "class Stellarator:\n"
             "    def __init__(self, vmec):\n"
             "        self.invessel_build = _IVB(); self.magnet_set = _Mag()\n"
             "    def construct_invessel_build(self, *a, **k): pass\n";
    std::ofstream script(work / "stellarator_model.py");
    script << "import parastell\nresult = parastell.Stellarator('w.nc')\nprint('built stell')\n";
  }

  const char* py_exe = "/usr/bin/python3";
  const PythonCadEnv probed = inspect_cad_python_env(py_exe, work.string());
  MESHX_CHECK(probed.has_parastell);
  MESHX_CHECK(probed.capability_score(false, true) > probed.capability_score(false, false));

  Project p;
  std::string log;
  MESHX_REQUIRE(p.import_python_script((work / "stellarator_model.py").string(), py_exe, "", "cm", {}, {}, &log).is_ok());
  MESHX_CHECK(log.find("built stell") != std::string::npos);
  MESHX_REQUIRE(p.volumes().size() == 2);
  MESHX_CHECK(p.volumes()[0].name == "first_wall");
  MESHX_CHECK(p.volumes()[0].material == "tungsten");
  MESHX_CHECK(p.volumes()[1].name == "coil_01");
  MESHX_CHECK(p.volumes()[1].material == "copper");

  MESHX_REQUIRE(p.imprint().is_ok());
  MESHX_REQUIRE(p.facet(0.02, 15.0).is_ok());
  auto v = p.verify(400, 100, true);
  MESHX_REQUIRE(v.is_ok());
  MESHX_CHECK(v.value().passed);
  MESHX_CHECK(v.value().watertight);

  // Also verify Phase 5 ParaStell YAML config vs MeshX recipe disambiguation.
  {
    {
      std::ofstream r_yaml(work / "recipe.yaml");
      r_yaml << "workbench: dagmc\ninput: model.step\noutput: out.h5m\n";
    }
    MESHX_CHECK(!is_parastell_yaml_config((work / "recipe.yaml").string()));
    Project p_rec;
    MESHX_CHECK(p_rec.import_cad((work / "recipe.yaml").string()).is_err());

    {
      std::ofstream ps_yaml(work / "stell.yaml");
      ps_yaml << "vmec_file: sub/wout_test.nc\n"
                 "invessel_build:\n"
                 "  toroidal_angles: [0.0, 90.0]\n"
                 "  poloidal_angles: [0.0, 360.0]\n"
                 "  wall_s: 1.08\n"
                 "  radial_build:\n"
                 "    first_wall:\n"
                 "      thickness_matrix: [[5, 5], [5, 5]]\n"
                 "  use_pydagmc: True\n"
                 "magnet_coils:\n"
                 "  coils_file: coils.txt\n"
                 "  width: 20.0\n"
                 "  thickness: 25.0\n"
                 "  toroidal_extent: 90.0\n";
    }
    MESHX_CHECK(is_parastell_yaml_config((work / "stell.yaml").string()));
  }

  fs::remove_all(work);
}

MESHX_TEST("Phase F4: Project FEM workflow, recipe, C ABI, and Exodus re-import") {
  if (!is_gmsh_backend_available()) return;

  namespace fs = std::filesystem;
  const fs::path tmp = fs::temp_directory_path();
  const fs::path brep_p = tmp / "meshx_f4_two_box.brep";
  const fs::path exo_p = tmp / "meshx_f4_out.exo";
  const fs::path msh_p = tmp / "meshx_f4_out.msh";
  const fs::path vtu_p = tmp / "meshx_f4_out.vtu";
  const fs::path rep_p = tmp / "meshx_f4_report.json";
  const fs::path rec_p = tmp / "meshx_f4_recipe.yaml";

  {
    TopoDS_Shape s1 = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 4, 4, 4).Shape();
    TopoDS_Shape s2 = BRepPrimAPI_MakeBox(gp_Pnt(4, 0, 0), 4, 4, 4).Shape();
    BRep_Builder b;
    TopoDS_Compound comp;
    b.MakeCompound(comp);
    b.Add(comp, s1);
    b.Add(comp, s2);
    BRepTools::Write(comp, brep_p.string().c_str());
  }

  Project p;
  MESHX_REQUIRE(p.import_cad(brep_p.string()).is_ok());
  MESHX_REQUIRE(p.imprint().is_ok());
  MESHX_CHECK(p.set_volume_block({1}, 10, "fuel_block") == 1);
  MESHX_CHECK(p.set_volume_block({2}, 20, "coolant_block") == 1);
  const std::uint32_t ss_id =
      p.create_sideset_by_plane({0, 0, 0}, {0, 0, 1}, 101, "z0_fixed", "Dirichlet", 1e-4);
  MESHX_CHECK(ss_id == 101);
  p.set_volume_mesh_size(1, 0.2, 1.5);

  FemMeshSpec spec;
  spec.mesher = "gmsh";
  spec.max_mesh_size = 1.8;
  MESHX_REQUIRE(p.generate_fem_mesh(spec).is_ok());
  MESHX_CHECK(p.tetrahedra_count() > 10);

  const auto surfs = p.surfaces();
  std::uint32_t ns_surf = surfs.empty() ? 1 : surfs.front().id;
  MESHX_CHECK(p.create_nodeset_by_surfaces({ns_surf}, 201, "fixed_nodes") == 201);

  auto q = p.verify_fem(0.10);
  MESHX_REQUIRE(q.is_ok());
  MESHX_CHECK(q.value().passed);
  MESHX_CHECK(q.value().conformal_boundary);
  MESHX_CHECK(q.value().total_blocks == 2);
  MESHX_CHECK(q.value().min_scaled_jacobian > 0.10);

  const MeshBuffer buf = p.mesh_buffer();
  MESHX_CHECK(buf.tets.size() == q.value().total_tets);
  MESHX_CHECK(buf.tet_scaled_jacobians.size() == q.value().total_tets);

  MESHX_REQUIRE(p.export_fem(exo_p.string(), msh_p.string(), vtu_p.string(), rep_p.string()).is_ok());
  MESHX_CHECK(fs::exists(exo_p));
  MESHX_CHECK(fs::exists(msh_p));
  MESHX_CHECK(fs::exists(vtu_p));
  MESHX_CHECK(fs::exists(rep_p));

  // Verify Project::import_cad imports Exodus II cleanly
  Project reloaded;
  MESHX_REQUIRE(reloaded.import_cad(exo_p.string()).is_ok());
  MESHX_CHECK(reloaded.volumes().size() == 2);
  MESHX_CHECK(reloaded.tetrahedra_count() == q.value().total_tets);

  // Verify Recipe YAML FEM round-trip
  Recipe r;
  r.workbench = "fem";
  r.mesher = "gmsh";
  r.input_file = brep_p.string();
  r.max_mesh_size = 2.0;
  r.output_exo = exo_p.string();
  MESHX_REQUIRE(save_recipe_file(r, rec_p.string()).is_ok());
  auto loaded_rec = load_recipe_file(rec_p.string());
  MESHX_REQUIRE(loaded_rec.is_ok());
  MESHX_CHECK(loaded_rec.value().workbench == "fem");
  auto rres = run_recipe(loaded_rec.value());
  MESHX_REQUIRE(rres.is_ok());
  MESHX_CHECK(rres.value().passed);

  // Verify C ABI FEM symbols directly
  meshx_project* cp = meshx_project_new("cm");
  MESHX_REQUIRE(cp != nullptr);
  MESHX_REQUIRE(meshx_import_cad(cp, brep_p.string().c_str()) == 0);
  MESHX_REQUIRE(meshx_imprint(cp, 0.0, "error") == 0);
  const std::uint32_t bid_vols[1] = {1};
  MESHX_CHECK(meshx_set_volume_block(cp, bid_vols, 1, 5, "c_block") == 1);
  MESHX_REQUIRE(meshx_generate_fem_mesh(cp, 2.0, 0.0, 1, "gmsh", 1, 1.0) == 0);
  meshx_fem_verify_result fres{};
  MESHX_REQUIRE(meshx_verify_fem(cp, 0.10, &fres) == 0);
  MESHX_CHECK(fres.passed == 1);
  MESHX_CHECK(fres.total_tets > 5);
  MESHX_REQUIRE(meshx_export_exodus(cp, exo_p.string().c_str(), nullptr, nullptr, nullptr) == 0);
  meshx_project_free(cp);

  fs::remove(brep_p);
  fs::remove(exo_p);
  fs::remove(msh_p);
  fs::remove(vtu_p);
  fs::remove(rep_p);
  fs::remove(rec_p);
}

MESHX_TEST("Project delete_volumes on CAD and conformal mesh with checkpoint undo") {
  if (!is_gmsh_backend_available()) return;

  namespace fs = std::filesystem;
  const fs::path brep_p = fs::temp_directory_path() / "meshx_del_two_box.brep";
  {
    TopoDS_Shape s1 = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 3, 3, 3).Shape();
    TopoDS_Shape s2 = BRepPrimAPI_MakeBox(gp_Pnt(3, 0, 0), 3, 3, 3).Shape();
    BRep_Builder b;
    TopoDS_Compound comp;
    b.MakeCompound(comp);
    b.Add(comp, s1);
    b.Add(comp, s2);
    BRepTools::Write(comp, brep_p.string().c_str());
  }

  Project p;
  MESHX_REQUIRE(p.import_cad(brep_p.string()).is_ok());
  MESHX_REQUIRE(p.imprint().is_ok());
  MESHX_REQUIRE(p.assign_material({1}, "copper") == 1);
  MESHX_REQUIRE(p.assign_material({2}, "steel") == 1);
  p.set_volume_mesh_size(1, 0.2, 1.5);
  p.set_volume_mesh_size(2, 0.2, 1.5);
  MESHX_CHECK(p.set_volume_block({1}, 11, "b1") == 1);
  MESHX_CHECK(p.set_volume_block({2}, 22, "b2") == 1);

  FemMeshSpec spec;
  spec.mesher = "gmsh";
  spec.max_mesh_size = 1.5;
  MESHX_REQUIRE(p.generate_fem_mesh(spec).is_ok());
  const std::size_t tets_both = p.tetrahedra_count();
  MESHX_REQUIRE(tets_both > 10);

  const auto cp = p.capture_checkpoint();
  MESHX_CHECK(p.delete_volumes({1}) == 1);
  MESHX_REQUIRE(p.volumes().size() == 1);
  MESHX_CHECK(p.volumes()[0].id == 2);
  MESHX_CHECK(p.volumes()[0].material == "steel");
  MESHX_CHECK(p.volume_mesh_sizes().count(1) == 0);
  MESHX_CHECK(p.volume_mesh_sizes().count(2) == 1);
  MESHX_CHECK(p.tetrahedra_count() > 0);
  MESHX_CHECK(p.tetrahedra_count() < tets_both);

  auto q = p.verify_fem(0.05);
  MESHX_REQUIRE(q.is_ok());
  MESHX_CHECK(q.value().conformal_boundary);
  MESHX_CHECK(q.value().total_blocks == 1);

  MESHX_REQUIRE(p.restore_checkpoint(cp));
  MESHX_CHECK(p.volumes().size() == 2);
  MESHX_CHECK(p.tetrahedra_count() == tets_both);

  MESHX_CHECK(p.delete_volumes({1, 2}) == 2);
  MESHX_CHECK(p.volumes().empty());
  MESHX_CHECK(!p.has_geometry());
  MESHX_CHECK(!p.has_facets());

  fs::remove(brep_p);
}
