// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/api/project.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <string>

#include "meshx/dagmc/h5m_reader.hpp"
#include "meshx/facet/gmsh_facet.hpp"
#include "meshx/verify/openmc_verify.hpp"
#include "meshx/verify/verify.hpp"

namespace meshx::api {
namespace {

std::string trim(std::string_view s) {
  std::size_t a = 0;
  while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  std::size_t b = s.size();
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  std::string out(s.substr(a, b - a));
  if (out.size() >= 2 &&
      ((out.front() == '"' && out.back() == '"') ||
       (out.front() == '\'' && out.back() == '\''))) {
    out = out.substr(1, out.size() - 2);
  }
  return out;
}

}  // namespace

Result<Recipe> load_recipe_file(std::string_view filepath) {
  std::ifstream in{std::string(filepath)};
  if (!in) {
    return Result<Recipe>::err(ErrorCode::IoError,
                               "Cannot open recipe file: " + std::string(filepath));
  }

  Recipe r;
  std::string line;
  while (std::getline(in, line)) {
    const std::size_t hash = line.find('#');
    if (hash != std::string::npos) line.resize(hash);
    const std::size_t colon = line.find(':');
    if (colon == std::string::npos) continue;
    const std::string key = trim(line.substr(0, colon));
    const std::string val = trim(line.substr(colon + 1));
    if (key.empty() || val.empty()) continue;

    if (key == "workbench") r.workbench = (val == "fem") ? "fem" : "dagmc";
    else if (key == "units") r.units = val;
    else if (key == "input") r.input_file = val;
    else if (key == "heal") r.do_heal = (val == "true" || val == "1");
    else if (key == "heal_tolerance") r.heal_tol = std::stod(val);
    else if (key == "imprint") r.do_imprint = (val == "true" || val == "1");
    else if (key == "fuzzy") r.imprint_fuzzy = (val == "auto") ? 0.0 : std::stod(val);
    else if (key == "overlaps") r.overlaps = val;
    else if (key == "material") {
      const std::size_t eq = val.find('=');
      if (eq != std::string::npos) {
        r.material_globs.emplace_back(trim(val.substr(0, eq)),
                                      trim(val.substr(eq + 1)));
      }
    } else if (key == "graveyard") r.add_graveyard = (val == "true" || val == "1");
    else if (key == "graveyard_margin") r.graveyard_margin = std::stod(val);
    else if (key == "graveyard_thickness") r.graveyard_thickness = std::stod(val);
    else if (key == "deflection") r.deflection = std::stod(val);
    else if (key == "angular_deg") r.angular_deg = std::stod(val);
    else if (key == "min_size") r.min_mesh_size = std::stod(val);
    else if (key == "max_size") r.max_mesh_size = std::stod(val);
    else if (key == "mesher") r.mesher = (val == "gmsh") ? "gmsh" : "occt";
    else if (key == "element_order") r.element_order = (std::stoi(val) == 2) ? 2 : 1;
    else if (key == "auto_refine") r.auto_refine = (val == "true" || val == "1");
    else if (key == "refine_iters") r.refine_iters = std::stoi(val);
    else if (key == "min_jacobian") r.min_jacobian = std::stod(val);
    else if (key == "gmsh_algorithm_2d") r.gmsh_algorithm_2d = std::stoi(val);
    else if (key == "gmsh_algorithm_3d") r.gmsh_algorithm_3d = std::stoi(val);
    else if (key == "gmsh_threads") r.gmsh_threads = std::stoi(val);
    else if (key == "volume_mesh") r.volume_tets = (val == "true" || val == "1");
    else if (key == "ray_samples") r.ray_samples = static_cast<std::size_t>(std::stoull(val));
    else if (key == "output") {
      if (r.workbench == "fem" || val.ends_with(".exo") || val.ends_with(".e")) r.output_exo = val;
      else r.output_h5m = val;
    }
    else if (key == "output_exo") { r.output_exo = val; r.workbench = "fem"; }
    else if (key == "output_vtk") r.output_vtk = val;
    else if (key == "output_vtu") r.output_vtu = val;
    else if (key == "output_msh") r.output_msh = val;
    else if (key == "output_tet_h5m") r.output_tet_h5m = val;
    else if (key == "output_report") r.output_report_json = val;
  }

  if (r.input_file.empty() || (r.output_h5m.empty() && r.output_exo.empty())) {
    return Result<Recipe>::err(ErrorCode::InvalidArgument,
                               "Recipe must specify 'input:' and 'output:' (or 'output_exo:')");
  }
  return Result<Recipe>::ok(std::move(r));
}

Status save_recipe_file(const Recipe& r, std::string_view filepath) {
  std::ofstream out{std::string(filepath)};
  if (!out) {
    return Status::err(ErrorCode::IoError,
                       "Cannot write recipe file: " + std::string(filepath));
  }
  out << "workbench: " << (r.workbench == "fem" ? "fem" : "dagmc") << "\n";
  out << "units: " << (r.units.empty() ? "cm" : r.units) << "\n";
  out << "input: " << (r.input_file.empty() ? "model.step" : r.input_file) << "\n";
  out << "heal: " << (r.do_heal ? "true" : "false") << "\n";
  out << "heal_tolerance: " << r.heal_tol << "\n";
  out << "imprint: " << (r.do_imprint ? "true" : "false") << "\n";
  out << "fuzzy: " << r.imprint_fuzzy << "\n";
  out << "overlaps: " << (r.overlaps.empty() ? "error" : r.overlaps) << "\n";
  for (const auto& [glob, mat] : r.material_globs) {
    out << "material: " << glob << "=" << mat << "\n";
  }
  out << "graveyard: " << (r.add_graveyard ? "true" : "false") << "\n";
  out << "graveyard_margin: " << r.graveyard_margin << "\n";
  out << "graveyard_thickness: " << r.graveyard_thickness << "\n";
  out << "deflection: " << r.deflection << "\n";
  out << "angular_deg: " << r.angular_deg << "\n";
  if (r.min_mesh_size > 0.0) out << "min_size: " << r.min_mesh_size << "\n";
  if (r.max_mesh_size > 0.0) out << "max_size: " << r.max_mesh_size << "\n";
  out << "mesher: " << (r.mesher == "gmsh" ? "gmsh" : "occt") << "\n";
  if (r.element_order == 2) out << "element_order: 2\n";
  if (r.auto_refine) {
    out << "auto_refine: true\n";
    out << "refine_iters: " << r.refine_iters << "\n";
    out << "min_jacobian: " << r.min_jacobian << "\n";
  }
  out << "gmsh_algorithm_2d: " << r.gmsh_algorithm_2d << "\n";
  out << "gmsh_algorithm_3d: " << r.gmsh_algorithm_3d << "\n";
  out << "gmsh_threads: " << r.gmsh_threads << "\n";
  out << "volume_mesh: " << (r.volume_tets ? "true" : "false") << "\n";
  out << "ray_samples: " << r.ray_samples << "\n";
  if (!r.output_exo.empty()) out << "output_exo: " << r.output_exo << "\n";
  else out << "output: " << (r.output_h5m.empty() ? "model.h5m" : r.output_h5m) << "\n";
  if (!r.output_vtk.empty()) out << "output_vtk: " << r.output_vtk << "\n";
  if (!r.output_vtu.empty()) out << "output_vtu: " << r.output_vtu << "\n";
  if (!r.output_msh.empty()) out << "output_msh: " << r.output_msh << "\n";
  if (!r.output_tet_h5m.empty()) out << "output_tet_h5m: " << r.output_tet_h5m << "\n";
  if (!r.output_report_json.empty()) out << "output_report: " << r.output_report_json << "\n";
  return Status::ok();
}

Result<VerifySummary> run_recipe(const Recipe& r,
                                 ProgressSink progress,
                                 CancelToken cancel) {
  const LengthUnit unit = parse_unit(r.units).value_or(LengthUnit::Centimeter);
  Project proj(unit);

  Status st = proj.import_cad(r.input_file);
  if (st.is_err()) return Result<VerifySummary>::err(st.error().code, st.error().message);

  if (r.do_heal && proj.has_geometry()) {
    st = proj.heal(r.heal_tol);
    if (st.is_err()) return Result<VerifySummary>::err(st.error().code, st.error().message);
  }
  if (r.do_imprint && proj.has_geometry()) {
    st = proj.imprint(r.imprint_fuzzy, r.overlaps, progress, cancel);
    if (st.is_err()) return Result<VerifySummary>::err(st.error().code, st.error().message);
  }

  proj.assign_from_cad_names();
  for (const auto& [glob, mat] : r.material_globs) {
    proj.assign_material_by_glob(glob, mat, true);
  }
  if (r.workbench == "fem" || !r.output_exo.empty()) {
    FemMeshSpec mspec;
    mspec.mesher = (r.mesher == "occt") ? "occt" : "gmsh";
    mspec.element_order = (r.element_order == 2) ? 2 : 1;
    mspec.min_mesh_size = r.min_mesh_size;
    mspec.max_mesh_size = r.max_mesh_size;
    mspec.deflection = r.deflection;
    mspec.angular_deg = r.angular_deg;
    mspec.gmsh_algorithm_2d = r.gmsh_algorithm_2d;
    mspec.gmsh_algorithm_3d = r.gmsh_algorithm_3d;
    mspec.gmsh_threads = r.gmsh_threads;
    if (proj.has_geometry()) {
      if (r.auto_refine) {
        FemAutoRefineSpec aspec;
        aspec.mesh = mspec;
        aspec.max_iters = r.refine_iters;
        aspec.min_scaled_jacobian = r.min_jacobian;
        st = proj.auto_refine_fem(aspec, progress, cancel);
      } else {
        st = proj.generate_fem_mesh(mspec, progress, cancel);
      }
      if (st.is_err()) return Result<VerifySummary>::err(st.error().code, st.error().message);
    }
    auto fres = proj.verify_fem(r.min_jacobian);
    if (fres.is_err()) return Result<VerifySummary>::err(fres.error().code, fres.error().message);
    st = proj.export_fem(r.output_exo, r.output_msh, r.output_vtu, r.output_report_json);
    if (st.is_err()) return Result<VerifySummary>::err(st.error().code, st.error().message);
    const auto& fq = fres.value();
    VerifySummary out;
    out.passed = fq.passed;
    out.watertight = fq.conformal_boundary;
    out.total_volumes = fq.total_blocks;
    out.total_triangles = fq.total_tets;
    out.text_report = fq.text_report;
    out.issues = fq.issues;
    return Result<VerifySummary>::ok(std::move(out));
  }

  if (r.add_graveyard) {
    proj.enable_graveyard(r.graveyard_margin, 0.0, r.graveyard_thickness);
  }

  if (proj.has_geometry()) {
    st = proj.facet(r.deflection, r.angular_deg, progress, cancel, r.min_mesh_size,
                    r.max_mesh_size, r.mesher, r.volume_tets, r.gmsh_algorithm_2d,
                    r.gmsh_algorithm_3d, r.gmsh_threads);
    if (st.is_err()) return Result<VerifySummary>::err(st.error().code, st.error().message);
  }

  auto vres = proj.verify(r.ray_samples, 500, /*require_materials=*/false);
  if (vres.is_err()) return vres;

  st = proj.export_dagmc(r.output_h5m, r.output_vtk, r.output_report_json, r.output_msh, r.output_tet_h5m);
  if (st.is_err()) return Result<VerifySummary>::err(st.error().code, st.error().message);
  return vres;
}

Result<VerifySummary> verify_h5m_file(std::string_view h5m_path,
                                      std::size_t ray_samples,
                                      std::string_view report_json_path) {
  auto loaded = read_h5m(h5m_path);
  if (loaded.is_err()) {
    return Result<VerifySummary>::err(loaded.error().code, loaded.error().message);
  }
  verify::VerifyOptions opts;
  opts.ray_samples = ray_samples;
  verify::VerifyReport rep = verify::verify_dagmc_model(loaded.value(), opts);
  if (!report_json_path.empty()) {
    Status jst = verify::write_verify_report_json(rep, report_json_path);
    if (jst.is_err()) {
      return Result<VerifySummary>::err(jst.error().code, jst.error().message);
    }
  }
  VerifySummary out;
  out.passed = rep.passed;
  out.watertight = rep.watertight;
  out.total_volumes = rep.total_volumes;
  out.total_surfaces = rep.total_surfaces;
  out.total_triangles = rep.total_triangles;
  out.total_open_edges = rep.total_open_edges;
  out.total_ray_leaks = rep.total_ray_leaks;
  out.total_faceted_overlaps = rep.total_faceted_overlaps;
  out.text_report = verify::format_verify_report_text(rep);
  return Result<VerifySummary>::ok(std::move(out));
}

Status retag_h5m_file(std::string_view in_path,
                      std::string_view out_path,
                      const std::map<std::string, std::string>& rename_materials,
                      const std::map<std::uint32_t, std::string>& volume_materials) {
  RetagOptions opts;
  opts.rename_materials = rename_materials;
  opts.volume_materials = volume_materials;
  return retag_h5m(in_path, out_path, opts);
}

bool is_gmsh_backend_available() { return is_gmsh_available(); }
bool is_openmc_validator_available(std::string_view python_hint) {
  return verify::is_openmc_available(python_hint);
}

Result<OpenmcVerifySummary> verify_h5m_openmc(std::string_view h5m_path,
                                              std::size_t particles,
                                              std::size_t volume_samples,
                                              std::string_view python_hint) {
  Project proj;
  if (Status ist = proj.import_cad(h5m_path); ist.is_err()) {
    return Result<OpenmcVerifySummary>::err(ist.error().code, ist.error().message);
  }
  return proj.verify_openmc(particles, volume_samples, python_hint);
}

}  // namespace meshx::api
