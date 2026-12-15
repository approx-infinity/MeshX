// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/api/project.hpp"
#include "meshx/api/python_cad.hpp"
#include "meshx/api/project_impl.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <set>
#include "meshx/core/predicates.hpp"
#include "meshx/dagmc/companion_io.hpp"
#include "meshx/dagmc/h5m_reader.hpp"
#include "meshx/dagmc/h5m_writer.hpp"
#include "meshx/dagmc/materials.hpp"
#include "meshx/facet/facet_import.hpp"
#include "meshx/facet/faceting.hpp"
#include "meshx/fem/exodus_io.hpp"
#include "meshx/fem/fem_mesh.hpp"
#include "meshx/geom/cad_import.hpp"
#include "meshx/geom/healer.hpp"
#include "meshx/geom/imprint.hpp"
#include "meshx/geom/persistence.hpp"
#include "meshx/verify/openmc_verify.hpp"

namespace meshx::api {
namespace {

geom::OverlapPolicy parse_overlap_policy(std::string_view s) {
  if (s == "ignore")   return geom::OverlapPolicy::Ignore;
  if (s == "priority") return geom::OverlapPolicy::Priority;
  if (s == "split")    return geom::OverlapPolicy::Split;
  return geom::OverlapPolicy::Error;
}

BoundaryKind parse_bc_kind(std::string_view s) {
  if (s == "vacuum" || s == "Vacuum")     return BoundaryKind::Vacuum;
  if (s == "white" || s == "White")       return BoundaryKind::White;
  if (s == "periodic" || s == "Periodic") return BoundaryKind::Periodic;
  return BoundaryKind::Reflecting;
}

bool has_ext_ci(std::string_view path, std::string_view suffix) {
  if (path.size() < suffix.size()) return false;
  std::string ext(path.substr(path.size() - suffix.size()));
  for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return ext == suffix;
}

bool simple_glob_match(std::string_view pat, std::string_view str) {
  std::size_t p = 0, s = 0, star = std::string_view::npos, match = 0;
  while (s < str.size()) {
    if (p < pat.size() && (pat[p] == '?' || pat[p] == str[s])) { ++p; ++s; }
    else if (p < pat.size() && pat[p] == '*') { star = p++; match = s; }
    else if (star != std::string_view::npos) { p = star + 1; s = ++match; }
    else return false;
  }
  while (p < pat.size() && pat[p] == '*') ++p;
  return p == pat.size();
}

VerifySummary to_verify_summary(const verify::VerifyReport& r) {
  VerifySummary out{r.passed, r.watertight, r.total_volumes, r.total_surfaces,
                    r.total_triangles, r.total_open_edges, r.total_ray_leaks,
                    r.total_faceted_overlaps, verify::format_verify_report_text(r), {}};
  for (const auto& iss : r.issues) out.issues.push_back(to_issue_summary(iss));
  return out;
}

}  // namespace

Project::Project(LengthUnit working_unit) : impl_(std::make_unique<Impl>(working_unit)) {}
Project::~Project() = default;
Project::Project(Project&&) noexcept = default;
Project& Project::operator=(Project&&) noexcept = default;

Status Project::import_cad(std::string_view filepath, std::string_view source_unit) {
  std::optional<LengthUnit> explicit_unit;
  if (!source_unit.empty() && source_unit != "auto" && source_unit != "AUTO") {
    explicit_unit = parse_unit(source_unit);
    if (!explicit_unit.has_value()) {
      return Status::err(ErrorCode::InvalidArgument,
                         "Unknown source unit: " + std::string(source_unit));
    }
  }
  if (has_ext_ci(filepath, ".py")) {
    return import_python_script(filepath, "", "", source_unit);
  }
  if (has_ext_ci(filepath, ".yaml") || has_ext_ci(filepath, ".yml")) {
    if (is_parastell_yaml_config(filepath)) {
      return import_python_script(filepath, "", "", source_unit);
    }
    return Status::err(
        ErrorCode::InvalidArgument,
        "YAML file is a MeshX pipeline recipe; run it with 'meshx run <recipe.yaml>'.");
  }
  if (has_ext_ci(filepath, ".h5m")) {
    auto hres = read_h5m(filepath);
    if (hres.is_err()) return Status::err(hres.error().code, hres.error().message);
    impl_->geom_model = geom::Model(impl_->working_unit);
    impl_->dagmc_model = std::move(hres.value());
    impl_->reset_verification();
    return Status::ok();
  }
  if (has_ext_ci(filepath, ".exo") || has_ext_ci(filepath, ".e")) {
    auto eres = read_exodus_as_dagmc(filepath);
    if (eres.is_err()) return Status::err(eres.error().code, eres.error().message);
    impl_->geom_model = geom::Model(impl_->working_unit);
    impl_->dagmc_model = std::move(eres.value());
    impl_->reset_verification();
    return Status::ok();
  }
  const geom::CadFormat fmt = geom::probe_cad_format(filepath);
  if (fmt == geom::CadFormat::Stl || fmt == geom::CadFormat::Obj ||
      fmt == geom::CadFormat::Ply || fmt == geom::CadFormat::Off ||
      fmt == geom::CadFormat::Msh || fmt == geom::CadFormat::Vtk ||
      has_ext_ci(filepath, ".vtk") || has_ext_ci(filepath, ".msh")) {
    FacetImportOptions fopts;
    fopts.working_unit = impl_->working_unit;
    fopts.source_unit = explicit_unit.value_or(impl_->working_unit);
    auto fres = import_faceted_file(filepath, fopts);
    if (fres.is_err()) return Status::err(fres.error().code, fres.error().message);
    impl_->geom_model = geom::Model(impl_->working_unit);
    impl_->geom_model.set_source_unit_info(fopts.source_unit);
    impl_->dagmc_model = make_dagmc_model(std::move(fres.value()));
    impl_->last_verify.reset(); impl_->last_openmc_issues.clear();
    return Status::ok();
  }
  geom::CadImportOptions opts;
  opts.working_unit = impl_->working_unit;
  opts.override_source_unit = explicit_unit;
  auto res = geom::import_cad(filepath, opts);
  if (res.is_err()) return Status::err(res.error().code, res.error().message);
  impl_->geom_model = std::move(res.value()); impl_->dagmc_model.reset(); impl_->last_verify.reset();
  return Status::ok();
}

LengthUnit Project::source_unit() const { return impl_->geom_model.source_unit(); }

double Project::unit_scale() const { return impl_->geom_model.unit_scale(); }

Status Project::import_brep_bytes(std::string_view brep_data, std::string_view source_unit) {
  geom::CadImportOptions opts; opts.working_unit = impl_->working_unit;
  if (!source_unit.empty()) {
    auto u = parse_unit(source_unit);
    if (!u.has_value()) return Status::err(ErrorCode::InvalidArgument, "Unknown source unit: " + std::string(source_unit));
    opts.override_source_unit = *u;
  }
  auto res = geom::import_brep_bytes(brep_data, opts);
  if (res.is_err()) return Status::err(res.error().code, res.error().message);
  impl_->geom_model = std::move(res.value()); impl_->dagmc_model.reset(); impl_->last_verify.reset();
  return Status::ok();
}

Status Project::import_python_script(std::string_view script_path, std::string_view python_executable,
                                     std::string_view target_name, std::string_view source_unit,
                                     ProgressSink progress, CancelToken cancel, std::string* out_log) {
  PythonCadImportOptions opts{std::string(script_path), std::string(python_executable),
                              std::string(target_name), std::string(source_unit),
                              std::move(progress), std::move(cancel)};
  return import_python_cad_script(*this, opts, out_log);
}

Status Project::heal(double tolerance, bool unify_faces) {
  geom::HealOptions opts;
  opts.tolerance = tolerance;
  opts.unify_same_domain = unify_faces;
  auto res = geom::heal_model(impl_->geom_model, opts);
  return res.is_err() ? Status::err(res.error().code, res.error().message) : Status::ok();
}

Status Project::imprint(double fuzzy, std::string_view overlaps_policy,
                        ProgressSink progress, CancelToken cancel) {
  geom::ImprintOptions opts;
  opts.fuzzy = fuzzy;
  opts.overlaps = parse_overlap_policy(overlaps_policy);
  opts.progress = std::move(progress);
  opts.cancel = std::move(cancel);
  auto res = geom::imprint_and_merge(impl_->geom_model, opts);
  return res.is_err() ? Status::err(res.error().code, res.error().message) : Status::ok();
}

std::size_t Project::assign_from_cad_names() {
  return meshx::assign_from_cad_names(impl_->geom_model).assigned;
}

std::size_t Project::assign_material_by_glob(std::string_view pattern, std::string_view material, bool overwrite) {
  if (impl_->geom_model.empty() && impl_->dagmc_model.has_value()) {
    std::size_t n = 0;
    for (auto& v : impl_->dagmc_model->mesh.volumes) {
      const std::string label = v.name.empty() ? ("vol_" + std::to_string(v.global_id)) : v.name;
      if (simple_glob_match(pattern, label) && (overwrite || v.material.empty())) { v.material = std::string(material); ++n; }
    }
    if (n > 0) impl_->dagmc_model = make_dagmc_model(std::move(impl_->dagmc_model->mesh), impl_->dagmc_model->provenance);
    return n;
  }
  return meshx::assign_material_by_glob(impl_->geom_model, pattern, material, overwrite).assigned;
}
std::size_t Project::assign_material_by_color(Rgb color, std::string_view material, float tol, bool overwrite) {
  return meshx::assign_material_by_color(impl_->geom_model, color, material, tol, overwrite).assigned;
}
std::size_t Project::assign_material(const std::vector<std::uint32_t>& volume_ids, std::string_view material, bool overwrite) {
  if (impl_->geom_model.empty() && impl_->dagmc_model.has_value()) {
    std::set<std::uint32_t> target(volume_ids.begin(), volume_ids.end());
    std::size_t n = 0;
    for (auto& v : impl_->dagmc_model->mesh.volumes) {
      if (target.count(v.global_id) != 0 && (overwrite || v.material.empty())) { v.material = std::string(material); ++n; }
    }
    if (n > 0) impl_->dagmc_model = make_dagmc_model(std::move(impl_->dagmc_model->mesh), impl_->dagmc_model->provenance);
    return n;
  }
  std::vector<VolumeId> ids;
  ids.reserve(volume_ids.size());
  for (std::uint32_t raw : volume_ids) ids.push_back(VolumeId{raw});
  return meshx::assign_material_to_volumes(impl_->geom_model, ids, material, overwrite).assigned;
}

std::vector<std::uint32_t> Project::unassigned_volumes() const {
  std::vector<std::uint32_t> out;
  if (impl_->geom_model.empty() && impl_->dagmc_model.has_value()) {
    for (const auto& v : impl_->dagmc_model->mesh.volumes) {
      if (v.material.empty()) out.push_back(v.global_id);
    }
    return out;
  }
  for (VolumeId id : meshx::find_unassigned_volumes(impl_->geom_model)) out.push_back(id.value);
  return out;
}

bool Project::rename_volume(std::uint32_t volume_id, std::string_view new_name) {
  if (!impl_->geom_model.empty()) {
    if (auto* v = impl_->geom_model.find_volume(VolumeId{volume_id})) { v->name = std::string(new_name); return true; }
  }
  if (impl_->dagmc_model.has_value()) {
    for (auto& v : impl_->dagmc_model->mesh.volumes) {
      if (v.global_id == volume_id) { v.name = std::string(new_name); return true; }
    }
  }
  return false;
}

bool Project::set_volume_color(std::uint32_t volume_id, Rgb color) {
  if (!impl_->geom_model.empty()) {
    if (auto* v = impl_->geom_model.find_volume(VolumeId{volume_id})) { v->color = color; return true; }
  }
  return false;
}

std::size_t Project::set_surface_bc(const std::vector<std::uint32_t>& surface_ids,
                                    std::string_view kind) {
  std::set<std::uint32_t> target(surface_ids.begin(), surface_ids.end());
  std::size_t n = 0;
  if (!impl_->geom_model.empty()) {
    for (auto& s : impl_->geom_model.surfaces_mut()) { if (target.count(s.id.value) != 0) { s.bc = std::string(kind); ++n; } }
  }
  if (impl_->dagmc_model.has_value()) {
    for (auto& s : impl_->dagmc_model->mesh.surfaces) { if (target.count(s.global_id) != 0) { s.bc = std::string(kind); ++n; } }
    if (n > 0) impl_->dagmc_model = make_dagmc_model(std::move(impl_->dagmc_model->mesh), impl_->dagmc_model->provenance);
  }
  return n;
}

std::size_t Project::assign_bc_by_plane(Vec3 point, Vec3 normal, std::string_view kind, double tol) {
  return meshx::assign_bc_by_plane(impl_->geom_model, point, normal, parse_bc_kind(kind), tol);
}
void Project::enable_graveyard(double margin_fraction, double margin_abs, double thickness) {
  impl_->want_graveyard = true; impl_->graveyard_opts = GraveyardOptions{margin_fraction, margin_abs, thickness};
}
void Project::disable_graveyard() { impl_->want_graveyard = false; }
void Project::set_volume_mesh_size(std::uint32_t volume_id, double min_size, double max_size) {
  if (min_size <= 0.0 && max_size <= 0.0) {
    impl_->vol_mesh_sizes.erase(volume_id);
    impl_->pending_local_vols.erase(volume_id);
    impl_->refined_vol_sizes.erase(volume_id);
  } else {
    impl_->vol_mesh_sizes[volume_id] = MeshSizeOverride{min_size, max_size};
    impl_->pending_local_vols.insert(volume_id);
    impl_->refined_vol_sizes.erase(volume_id);
  }
}
void Project::set_surface_mesh_size(std::uint32_t surface_id, double min_size, double max_size) {
  if (min_size <= 0.0 && max_size <= 0.0) {
    impl_->surf_mesh_sizes.erase(surface_id);
    impl_->pending_local_surfs.erase(surface_id);
    impl_->refined_surf_sizes.erase(surface_id);
  } else {
    impl_->surf_mesh_sizes[surface_id] = MeshSizeOverride{min_size, max_size};
    impl_->pending_local_surfs.insert(surface_id);
    impl_->refined_surf_sizes.erase(surface_id);
  }
}
void Project::set_curve_mesh_size(std::uint32_t curve_id, double min_size, double max_size) {
  if (min_size <= 0.0 && max_size <= 0.0) impl_->curve_mesh_sizes.erase(curve_id);
  else impl_->curve_mesh_sizes[curve_id] = MeshSizeOverride{min_size, max_size};
}
void Project::clear_mesh_size_overrides() {
  impl_->vol_mesh_sizes.clear();
  impl_->surf_mesh_sizes.clear();
  impl_->curve_mesh_sizes.clear();
  impl_->vol_max_elements.clear();
  impl_->surf_max_elements.clear();
  impl_->pending_local_vols.clear();
  impl_->pending_local_surfs.clear();
  impl_->refined_vol_sizes.clear();
  impl_->refined_surf_sizes.clear();
  impl_->refined_hotspots.clear();
}
std::map<std::uint32_t, MeshSizeOverride> Project::volume_mesh_sizes() const { return impl_->vol_mesh_sizes; }
std::map<std::uint32_t, MeshSizeOverride> Project::surface_mesh_sizes() const { return impl_->surf_mesh_sizes; }
std::map<std::uint32_t, MeshSizeOverride> Project::curve_mesh_sizes() const { return impl_->curve_mesh_sizes; }

Status Project::facet(double deflection, double angular_deg, ProgressSink progress,
                      CancelToken cancel, double min_mesh_size, double max_mesh_size,
                      std::string_view mesher, bool volume_tets,
                      int gmsh_algorithm_2d, int gmsh_algorithm_3d,
                      int gmsh_threads) {
  FacetingSpec spec;
  spec.backend = (mesher == "gmsh") ? MesherBackend::Gmsh : MesherBackend::Occt;
  spec.gmsh_algorithm_2d = gmsh_algorithm_2d;
  spec.gmsh_algorithm_3d = gmsh_algorithm_3d;
  spec.gmsh_threads = gmsh_threads;
  spec.generate_volume_tets = volume_tets;
  spec.deflection = deflection; spec.angular_deg = angular_deg;
  spec.min_mesh_size = min_mesh_size; spec.max_mesh_size = max_mesh_size;
  for (const auto& [vid, ov] : impl_->vol_mesh_sizes) {
    spec.per_volume[VolumeId{vid}] = FacetingOverride{0.0, 0.0, ov.min_size, ov.max_size};
  }
  for (const auto& [sid, ov] : impl_->surf_mesh_sizes) {
    spec.per_surface[SurfaceId{sid}] = FacetingOverride{0.0, 0.0, ov.min_size, ov.max_size};
  }
  spec.progress = std::move(progress);
  spec.cancel = std::move(cancel);

  auto fres = volume_tets ? generate_fem_volume_mesh(impl_->geom_model, spec)
                        : facet_geom_model(impl_->geom_model, spec);
  if (fres.is_err()) {
    return Status::err(fres.error().code, fres.error().message);
  }
  FacetModel mesh = std::move(fres.value().model);
  if (impl_->want_graveyard) {
    Status gst = add_graveyard(mesh, impl_->graveyard_opts);
    if (gst.is_err()) return gst;
  }
  ProvenanceInfo prov;
  prov.working_unit = std::string(unit_name(impl_->geom_model.working_unit()));
  prov.source_unit = std::string(unit_name(impl_->geom_model.source_unit()));
  prov.unit_scale = impl_->geom_model.unit_scale();
  impl_->dagmc_model = make_dagmc_model(std::move(mesh), std::move(prov));
  impl_->last_verify.reset();
  return Status::ok();
}
Result<VerifySummary> Project::verify(std::size_t ray_samples,
                                      std::size_t overlap_samples,
                                      bool require_materials) {
  if (!impl_->dagmc_model.has_value()) {
    return Result<VerifySummary>::err(ErrorCode::InvalidArgument, "Run facet() before verify()");
  }
  verify::VerifyOptions vopts;
  vopts.ray_samples = ray_samples;
  vopts.overlap_samples = overlap_samples;
  vopts.require_materials = require_materials;
  impl_->last_verify = verify::verify_dagmc_model(*impl_->dagmc_model, vopts);
  return Result<VerifySummary>::ok(to_verify_summary(*impl_->last_verify));
}
Result<OpenmcVerifySummary> Project::verify_openmc(std::size_t particles,
                                                   std::size_t volume_samples,
                                                   std::string_view python_hint,
                                                   ProgressSink progress,
                                                   CancelToken cancel) {
  if (!impl_->dagmc_model.has_value()) {
    return Result<OpenmcVerifySummary>::err(ErrorCode::InvalidArgument, "Run facet() before verify_openmc()");
  }
  verify::OpenmcVerifyOptions opts;
  opts.particles = particles;
  opts.volume_samples = volume_samples;
  opts.python_executable = std::string(python_hint);
  opts.progress = std::move(progress);
  opts.cancel = std::move(cancel);
  auto res = verify::verify_with_openmc(*impl_->dagmc_model, opts);
  if (res.is_err()) return Result<OpenmcVerifySummary>::err(res.error().code, res.error().message);
  const auto& r = res.value();
  OpenmcVerifySummary out{r.openmc_available, r.passed, r.openmc_version, r.python_used,
                          r.particles_simulated, r.lost_particles, {}, {}, r.text_report};
  for (const auto& v : r.volumes) out.volumes.push_back({v.material, v.volume_cm3, v.uncertainty_cm3});
  for (const auto& iss : r.issues) {
    out.issues.push_back({"error", iss.code, iss.entity_id, iss.location, iss.message});
  }
  impl_->last_openmc_issues = out.issues;
  return Result<OpenmcVerifySummary>::ok(std::move(out));
}
Status Project::export_dagmc(std::string_view h5m_path,
                             std::string_view vtk_path,
                             std::string_view report_json_path,
                             std::string_view msh_path,
                             std::string_view tet_h5m_path) {
  if (!impl_->dagmc_model.has_value()) return Status::err(ErrorCode::InvalidArgument, "Run facet() before export_dagmc()");
  if (!h5m_path.empty()) { Status st = write_h5m(*impl_->dagmc_model, h5m_path); if (st.is_err()) return st; }
  if (!tet_h5m_path.empty()) { Status tst = write_tet_h5m(*impl_->dagmc_model, tet_h5m_path); if (tst.is_err()) return tst; }
  if (!vtk_path.empty()) { Status vst = write_vtk(*impl_->dagmc_model, vtk_path); if (vst.is_err()) return vst; }
  if (!msh_path.empty()) { Status mst = write_gmsh_msh(*impl_->dagmc_model, msh_path); if (mst.is_err()) return mst; }
  if (!report_json_path.empty() && impl_->last_verify.has_value()) {
    Status jst = verify::write_verify_report_json(*impl_->last_verify, report_json_path);
    if (jst.is_err()) return jst;
  }
  return Status::ok();
}

Status Project::save(std::string_view project_dir) const {
  if (!impl_->geom_model.empty()) return geom::save_model_project(impl_->geom_model, project_dir);
  if (impl_->dagmc_model.has_value()) {
    std::filesystem::create_directories(project_dir);
    return write_h5m(*impl_->dagmc_model, (std::filesystem::path(project_dir) / "facets.h5m").string());
  }
  return Status::err(ErrorCode::InvalidArgument, "No geometry or facets to save");
}

Status Project::load(std::string_view project_dir) {
  const std::filesystem::path facets_path = std::filesystem::path(project_dir) / "facets.h5m";
  if (std::filesystem::exists(facets_path) &&
      !std::filesystem::exists(std::filesystem::path(project_dir) / "geometry.brep")) {
    return import_cad(facets_path.string());
  }
  auto res = geom::load_model_project(project_dir);
  if (res.is_err()) return Status::err(res.error().code, res.error().message);
  impl_->geom_model = std::move(res.value());
  impl_->dagmc_model.reset();
  impl_->last_verify.reset();
  return Status::ok();
}

std::vector<VolumeSummary> Project::volumes() const {
  std::vector<VolumeSummary> out;
  if (!impl_->geom_model.empty()) {
    for (const auto& v : impl_->geom_model.volumes()) {
      out.push_back(VolumeSummary{v.id.value, v.name, v.material, v.color, v.volume, v.bbox});
    }
    return out;
  }
  if (impl_->dagmc_model.has_value()) {
    const FacetModel& mesh = impl_->dagmc_model->mesh;
    for (std::uint32_t vi = 0; vi < mesh.volumes.size(); ++vi) {
      const auto& v = mesh.volumes[vi];
      BBox box;
      for (std::uint32_t si : v.surf_indices) {
        if (si >= mesh.surfaces.size()) continue;
        for (const auto& t : mesh.surfaces[si].tris) {
          box.expand(mesh.nodes[t[0]]); box.expand(mesh.nodes[t[1]]); box.expand(mesh.nodes[t[2]]);
        }
      }
      const std::string name = v.name.empty() ? ("vol_" + std::to_string(v.global_id)) : v.name;
      out.push_back(VolumeSummary{v.global_id, name, v.material, Rgb{},
                                  std::abs(volume_signed_volume(mesh, vi)), box});
    }
  }
  return out;
}

std::vector<SurfaceSummary> Project::surfaces() const {
  std::vector<SurfaceSummary> out;
  if (!impl_->geom_model.empty()) {
    for (const auto& s : impl_->geom_model.surfaces()) {
      out.push_back(SurfaceSummary{s.id.value, s.fwd_vol.value, s.rev_vol.value, s.area, s.bc});
    }
    return out;
  }
  if (impl_->dagmc_model.has_value()) {
    const FacetModel& mesh = impl_->dagmc_model->mesh;
    for (const auto& s : mesh.surfaces) {
      double area = 0.0;
      for (const auto& t : s.tris) {
        area += triangle_area(mesh.nodes[t[0]], mesh.nodes[t[1]], mesh.nodes[t[2]]);
      }
      const std::uint32_t fvid =
          (s.fwd_vol >= 0 && static_cast<std::size_t>(s.fwd_vol) < mesh.volumes.size())
              ? mesh.volumes[s.fwd_vol].global_id
              : 0;
      const std::uint32_t rvid =
          (s.rev_vol >= 0 && static_cast<std::size_t>(s.rev_vol) < mesh.volumes.size())
              ? mesh.volumes[s.rev_vol].global_id
              : 0;
      out.push_back(SurfaceSummary{s.global_id, fvid, rvid, area, s.bc});
    }
  }
  return out;
}

BBox Project::bbox() const {
  if (!impl_->geom_model.empty()) return impl_->geom_model.bbox();
  BBox box;
  if (impl_->dagmc_model.has_value()) {
    for (const Vec3& p : impl_->dagmc_model->mesh.nodes) box.expand(p);
  }
  return box;
}

}  // namespace meshx::api
