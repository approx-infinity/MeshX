// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/facet/gmsh_facet.hpp"
#include "meshx/core/logger.hpp"

#include <BRepTools.hxx>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>
#include <thread>

namespace meshx {
namespace {

struct TempDirGuard {
  std::filesystem::path dir;
  bool keep = false;
  ~TempDirGuard() {
    if (!dir.empty() && !keep) {
      std::error_code ec;
      std::filesystem::remove_all(dir, ec);
    }
  }
};

bool is_executable_file(const std::filesystem::path& p) {
  std::error_code ec;
  return !p.empty() && std::filesystem::is_regular_file(p, ec) &&
         ::access(p.c_str(), X_OK) == 0;
}

double bbox_max_corner_diff(const BBox& a, const BBox& b) {
  const Vec3 dlo = a.lo - b.lo;
  const Vec3 dhi = a.hi - b.hi;
  return std::max({std::abs(dlo.x), std::abs(dlo.y), std::abs(dlo.z),
                   std::abs(dhi.x), std::abs(dhi.y), std::abs(dhi.z)});
}

double surface_tris_area(const std::vector<Vec3>& nodes,
                         const std::vector<std::array<std::uint32_t, 3>>& tris) {
  double total = 0.0;
  for (const auto& t : tris) {
    const Vec3 ab = nodes[t[1]] - nodes[t[0]];
    const Vec3 ac = nodes[t[2]] - nodes[t[0]];
    total += 0.5 * length(cross(ab, ac));
  }
  return total;
}

int resolve_gmsh_threads(const FacetingSpec& spec) {
  if (!spec.parallel) return 1;
  if (const char* raw = std::getenv("MESHX_GMSH_THREADS")) {
    char* end = nullptr;
    const long requested = std::strtol(raw, &end, 10);
    if (end != raw && *end == '\0' && requested > 0) {
      return static_cast<int>(std::clamp(requested, 1L, 64L));
    }
  }
  if (spec.gmsh_threads > 0) {
    return std::clamp(spec.gmsh_threads, 1, 64);
  }
  const unsigned hw = std::thread::hardware_concurrency();
  return static_cast<int>(std::clamp(hw > 0 ? std::min(hw, 4U) : 2U, 1U, 4U));
}

Status run_gmsh_process(const std::string& gmsh_bin,
                        const std::filesystem::path& work_dir,
                        const std::filesystem::path& geo_path,
                        int num_threads,
                        const CancelToken& cancel,
                        std::string& out_log) {
  int pipefd[2]{-1, -1};
  if (::pipe(pipefd) != 0) return Status::err(ErrorCode::FacetingError, "Failed to create pipe for gmsh");
  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(pipefd[0]); ::close(pipefd[1]);
    return Status::err(ErrorCode::FacetingError, "Failed to fork gmsh process");
  }
  if (pid == 0) {
    ::close(pipefd[0]); ::dup2(pipefd[1], STDOUT_FILENO); ::dup2(pipefd[1], STDERR_FILENO); ::close(pipefd[1]);
    if (::chdir(work_dir.c_str()) != 0) _exit(127);
    std::string geo_name = geo_path.filename().string(), nt_str = std::to_string(std::max(1, num_threads));
    char* const argv[] = {const_cast<char*>(gmsh_bin.c_str()), const_cast<char*>(geo_name.c_str()),
                          const_cast<char*>("-nt"), const_cast<char*>(nt_str.c_str()),
                          const_cast<char*>("-v"), const_cast<char*>("1"),
                          const_cast<char*>("-nopopup"), const_cast<char*>("-"), nullptr};
    ::execvp(gmsh_bin.c_str(), argv);
    _exit(127);
  }
  ::close(pipefd[1]);
  ::fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
  int status = 0;
  char buf[2048];
  auto drain_pipe = [&] {
    for (ssize_t n = 0; (n = ::read(pipefd[0], buf, sizeof(buf))) > 0;) {
      out_log.append(buf, static_cast<std::size_t>(n));
    }
  };
  while (true) {
    drain_pipe();
    if (cancel.is_cancelled()) {
      ::kill(pid, SIGTERM); ::waitpid(pid, &status, 0); drain_pipe(); ::close(pipefd[0]);
      return Status::err(ErrorCode::Cancelled, "Gmsh meshing cancelled");
    }
    if (::waitpid(pid, &status, WNOHANG) != 0) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
  }
  drain_pipe();
  ::close(pipefd[0]);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    return Status::err(ErrorCode::FacetingError, "Gmsh exited with error: " + out_log);
  }
  return Status::ok();
}

void emit_mt_fallback_warn(const ProgressSink& progress, std::string_view reason) {
  const std::string msg =
      std::string(reason) +
      "; switching to single-threaded 2D meshing (MaxNumThreads2D=1).";
  Logger{}.warn(msg);
  report_progress(progress, 0.5, msg);
}

std::size_t count_model_open_edges(const FacetModel& model) {
  std::size_t total = 0;
  for (std::uint32_t vi = 0; vi < model.volumes.size(); ++vi) {
    total += count_volume_open_edges(model, vi);
  }
  return total;
}

}  // namespace

std::string find_gmsh_executable() {
  if (const char* env_bin = std::getenv("MESHX_GMSH_BIN")) {
    if (is_executable_file(env_bin)) return env_bin;
  }
  for (const char* candidate : {"/usr/bin/gmsh", "/usr/local/bin/gmsh"}) {
    if (is_executable_file(candidate)) return candidate;
  }
  if (const char* path_env = std::getenv("PATH")) {
    std::stringstream ss(path_env);
    std::string dir;
    while (std::getline(ss, dir, ':')) {
      const std::filesystem::path p = std::filesystem::path(dir) / "gmsh";
      if (is_executable_file(p)) return p.string();
    }
  }
  return {};
}

bool is_gmsh_available() { return !find_gmsh_executable().empty(); }

namespace detail {
void emit_gmsh_sizing_fields(std::ostringstream& out,
                             const geom::Model& model,
                             const FacetingSpec& spec,
                             const GmshSizingPlan& plan,
                             bool safe_fallback);
void emit_mt_fallback_warn(const ProgressSink& progress, std::string_view reason) {
  const std::string msg =
      std::string(reason) +
      "; switching to single-threaded 2D meshing (MaxNumThreads2D=1).";
  Logger{}.warn(msg);
  report_progress(progress, 0.5, msg);
}

std::size_t count_model_open_edges(const FacetModel& model) {
  std::size_t total = 0;
  for (std::uint32_t vi = 0; vi < model.volumes.size(); ++vi) {
    total += count_volume_open_edges(model, vi);
  }
  return total;
}

}  // namespace detail

std::string build_gmsh_geo_script(const std::string& brep_filename,
                                  const std::string& msh_filename,
                                  const geom::Model& model,
                                  const FacetingSpec& spec,
                                  bool safe_fallback,
                                  bool single_thread_2d) {
  const double ang = std::clamp(spec.angular_deg > 0.0 ? spec.angular_deg : 15.0, 1.0, 60.0);
  const int pts_per_circle = std::max(12, static_cast<int>(std::lround(360.0 / ang)));
  const int nthreads = safe_fallback ? 1 : resolve_gmsh_threads(spec);
  const int threads_2d = (safe_fallback || single_thread_2d) ? 1 : nthreads;
  const GmshSizingPlan plan = plan_gmsh_sizing(model, spec);

  std::ostringstream out;
  out << std::setprecision(12);
  out << "SetFactory(\"OpenCASCADE\");\nGeneral.NumThreads = " << nthreads << ";\n"
      << "Mesh.MaxNumThreads1D = 1;\nMesh.MaxNumThreads2D = " << threads_2d
      << ";\nMesh.MaxNumThreads3D = " << nthreads << ";\n"
      << "Merge \"" << brep_filename << "\";\n";
  int alg2d = safe_fallback ? 1 : (spec.gmsh_algorithm_2d > 0 ? spec.gmsh_algorithm_2d : 5);
  if (!safe_fallback && !spec.regions.empty() && alg2d == 6) {
    alg2d = 5;
  }
  const int alg3d = safe_fallback ? 1 : (spec.gmsh_algorithm_3d > 0 ? spec.gmsh_algorithm_3d : 10);
  const int switch_on_fail = (!safe_fallback && alg2d == 6) ? 0 : 1;
  out << "Mesh.Algorithm = " << alg2d << ";\nMesh.AlgorithmSwitchOnFailure = " << switch_on_fail << ";\n"
      << "Mesh.LcIntegrationPrecision = " << (safe_fallback ? "2e-3" : "1e-3") << ";\n"
      << "Mesh.MeshSizeFromCurvature = " << ((safe_fallback || !spec.curvature_sizing) ? 0 : pts_per_circle) << ";\n"
      << "Mesh.MeshSizeExtendFromBoundary = " << ((spec.size_gradation > 0.0) ? 1 : 0) << ";\n"
      << "Mesh.MeshSizeMin = " << plan.global_min << ";\nMesh.MeshSizeMax = " << plan.global_max << ";\n"
      << "Mesh.ElementOrder = " << (spec.element_order == 2 ? 2 : 1) << ";\n";
  if (spec.element_order == 2 && spec.fast_order2) {
    out << "Mesh.SecondOrderLinear = 1;\n";
  }
  if (!safe_fallback && spec.optimize_mesh && spec.regions.empty() && spec.generate_volume_tets) {
    out << "Mesh.Smoothing = 5;\n";
  }
  if (spec.generate_volume_tets && spec.optimize_mesh) {
    const char* opt_thr = plan.all_ultra_thin ? "0.01" : (alg3d == 1 ? "0.25" : "0.2");
    out << "Mesh.Optimize = 1;\nMesh.OptimizeThreshold = " << opt_thr << ";\n";
  }
  detail::emit_gmsh_sizing_fields(out, model, spec, plan, safe_fallback);

  if (spec.generate_volume_tets) {
    out << "Mesh.Algorithm3D = " << alg3d << ";\n";
    out << "Mesh 3;\n";
  } else {
    out << "Mesh 2;\n";
  }
  out << "Mesh.MshFileVersion = 4.1;\n";
  out << "Mesh.Binary = 1;\n";
  out << "Save \"" << msh_filename << "\";\n";
  return out.str();
}

Result<FacetModel> build_facet_model_from_gmsh_msh(const geom::Model& model,
                                                   GmshMshData msh) {
  const auto& g_surfs = model.surfaces();
  const auto& g_vols = model.volumes();
  if (msh.surfaces.size() < g_surfs.size()) {
    return Result<FacetModel>::err(
        ErrorCode::FacetingError,
        "Gmsh surface count (" + std::to_string(msh.surfaces.size()) +
            ") is smaller than geometry surface count (" +
            std::to_string(g_surfs.size()) + ")");
  }

  // Precompute surface triangle areas once instead of inside the O(S^2) matching loop.
  std::vector<double> msh_areas(msh.surfaces.size(), 0.0);
  for (std::size_t mi = 0; mi < msh.surfaces.size(); ++mi) {
    msh_areas[mi] = surface_tris_area(msh.nodes, msh.surfaces[mi].tris);
  }

  // Match each geom::Model surface to a unique Gmsh surface entity:
  // first by exact OCCT face_map() tag (Gmsh numbers merged BREP faces 1..N in map order),
  // verified by generous BBox consistency, then BBox+area greedy fallback for any remainder.
  std::vector<bool> used(msh.surfaces.size(), false);
  std::vector<std::size_t> gmsh_for_geom(g_surfs.size(), std::numeric_limits<std::size_t>::max());
  const double diag = std::max(1e-6, model.bbox().diagonal());
  std::unordered_map<int, std::size_t> msh_by_tag;
  msh_by_tag.reserve(msh.surfaces.size());
  for (std::size_t mi = 0; mi < msh.surfaces.size(); ++mi) {
    msh_by_tag[msh.surfaces[mi].tag] = mi;
  }

  for (std::size_t gi = 0; gi < g_surfs.size(); ++gi) {
    const geom::SurfaceInfo& gs = g_surfs[gi];
    const int occt_tag = model.face_map().FindIndex(model.face_shape(gs.id));
    if (occt_tag <= 0) continue;
    const auto it = msh_by_tag.find(occt_tag);
    if (it == msh_by_tag.end() || used[it->second]) continue;
    const auto& ms = msh.surfaces[it->second];
    if (bbox_max_corner_diff(gs.bbox, ms.bbox) <= 0.1 * diag) {
      used[it->second] = true;
      gmsh_for_geom[gi] = it->second;
    }
  }

  for (std::size_t gi = 0; gi < g_surfs.size(); ++gi) {
    if (gmsh_for_geom[gi] != std::numeric_limits<std::size_t>::max()) continue;
    const geom::SurfaceInfo& gs = g_surfs[gi];
    std::size_t best_mi = std::numeric_limits<std::size_t>::max();
    double best_score = std::numeric_limits<double>::infinity();
    for (std::size_t mi = 0; mi < msh.surfaces.size(); ++mi) {
      if (used[mi]) continue;
      const auto& ms = msh.surfaces[mi];
      const double bdiff_score = (bbox_max_corner_diff(gs.bbox, ms.bbox) / diag) * 100.0;
      if (bdiff_score >= best_score) continue;
      const double marea = msh_areas[mi];
      const double adiff = (gs.area > 1e-12)
                               ? std::abs(marea - gs.area) / gs.area
                               : std::abs(marea);
      const double score = bdiff_score + adiff;
      if (score < best_score) {
        best_score = score;
        best_mi = mi;
      }
    }
    if (best_mi == std::numeric_limits<std::size_t>::max()) {
      return Result<FacetModel>::err(ErrorCode::FacetingError,
                                     "Failed to match Gmsh surfaces to CAD topology");
    }
    used[best_mi] = true;
    gmsh_for_geom[gi] = best_mi;
  }

  FacetModel out;
  out.faceting_tol = model.tolerances().deflection;
  out.geometry_resabs = model.tolerances().merge;
  out.volumes.resize(g_vols.size());
  std::unordered_map<std::uint32_t, std::int32_t> vol_idx_by_id;
  for (std::size_t vi = 0; vi < g_vols.size(); ++vi) {
    out.volumes[vi].global_id = g_vols[vi].id.value;
    out.volumes[vi].name = g_vols[vi].name;
    out.volumes[vi].material = g_vols[vi].material;
    vol_idx_by_id[g_vols[vi].id.value] = static_cast<std::int32_t>(vi);
  }

  auto find_vol_idx = [&](VolumeId id) -> std::int32_t {
    if (!id.valid()) return -1;
    const auto it = vol_idx_by_id.find(id.value);
    return (it != vol_idx_by_id.end()) ? it->second : -1;
  };

  out.surfaces.resize(g_surfs.size());
  for (std::size_t si = 0; si < g_surfs.size(); ++si) {
    const geom::SurfaceInfo& gs = g_surfs[si];
    FacetSurface& fs = out.surfaces[si];
    fs.global_id = gs.id.value;
    fs.bc = gs.bc;
    fs.tris = std::move(msh.surfaces[gmsh_for_geom[si]].tris);
    fs.tri6 = std::move(msh.surfaces[gmsh_for_geom[si]].tri6);
    fs.fwd_vol = find_vol_idx(gs.fwd_vol);
    fs.rev_vol = find_vol_idx(gs.rev_vol);
    if (fs.fwd_vol >= 0 && static_cast<std::size_t>(fs.fwd_vol) < out.volumes.size())
      out.volumes[static_cast<std::size_t>(fs.fwd_vol)].surf_indices.push_back(static_cast<std::uint32_t>(si));
    if (fs.rev_vol >= 0 && fs.rev_vol != fs.fwd_vol && static_cast<std::size_t>(fs.rev_vol) < out.volumes.size())
      out.volumes[static_cast<std::size_t>(fs.rev_vol)].surf_indices.push_back(static_cast<std::uint32_t>(si));
  }

  // Match volume tets from Gmsh dim=3 entities back onto CAD volumes (exact tag, then surface overlap).
  std::vector<bool> vol_used(msh.volumes.size(), false);
  std::unordered_map<int, std::size_t> msh_vol_by_tag;
  for (std::size_t mv = 0; mv < msh.volumes.size(); ++mv) {
    msh_vol_by_tag[msh.volumes[mv].tag] = mv;
  }
  for (std::size_t vi = 0; vi < g_vols.size(); ++vi) {
    if (msh.volumes.empty()) break;
    const int occt_vtag = model.solid_map().FindIndex(model.solid_shape(g_vols[vi].id));
    if (occt_vtag > 0) {
      const auto vit = msh_vol_by_tag.find(occt_vtag);
      if (vit != msh_vol_by_tag.end() && !vol_used[vit->second] &&
          bbox_max_corner_diff(g_vols[vi].bbox, msh.volumes[vit->second].bbox) <= 0.1 * diag) {
        vol_used[vit->second] = true;
        out.volumes[vi].tets = std::move(msh.volumes[vit->second].tets);
        out.volumes[vi].tet10 = std::move(msh.volumes[vit->second].tet10);
        continue;
      }
    }
    std::set<int> expected_gmsh_stags;
    for (std::uint32_t si : out.volumes[vi].surf_indices) {
      expected_gmsh_stags.insert(msh.surfaces[gmsh_for_geom[si]].tag);
    }
    std::size_t best_mv = std::numeric_limits<std::size_t>::max();
    double best_vscore = std::numeric_limits<double>::infinity();
    for (std::size_t mv = 0; mv < msh.volumes.size(); ++mv) {
      if (vol_used[mv]) continue;
      int shared = 0;
      for (int st : msh.volumes[mv].surface_tags) {
        if (expected_gmsh_stags.count(st) != 0) ++shared;
      }
      const double bdiff = bbox_max_corner_diff(g_vols[vi].bbox, msh.volumes[mv].bbox) / diag;
      const double score = bdiff * 100.0 - static_cast<double>(shared);
      if (score < best_vscore) {
        best_vscore = score;
        best_mv = mv;
      }
    }
    if (best_mv != std::numeric_limits<std::size_t>::max()) {
      vol_used[best_mv] = true;
      out.volumes[vi].tets = std::move(msh.volumes[best_mv].tets);
      out.volumes[vi].tet10 = std::move(msh.volumes[best_mv].tet10);
    }
  }

  out.elem_order = (!out.volumes.empty() && !out.volumes[0].tet10.empty()) ? 2 : 1;
  // Gmsh node indices already form the shared surface/tet numbering. Move the
  // array instead of compacting into a second full-size coordinate buffer.
  out.nodes = std::move(msh.nodes);
  return Result<FacetModel>::ok(std::move(out));
}

Result<FacetModel> facet_gmsh_subprocess(const geom::Model& model, const FacetingSpec& spec) {
  const std::string gmsh_bin = find_gmsh_executable();
  if (gmsh_bin.empty()) {
    return Result<FacetModel>::err(ErrorCode::FacetingError,
        "Gmsh executable not found on PATH or /usr/bin/gmsh. Install 'gmsh' or use the 'occt' mesher.");
  }
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  TempDirGuard tmp{std::filesystem::temp_directory_path() /
                   ("meshx_gmsh_" + std::to_string(::getpid()) + "_" + std::to_string(stamp))};
  std::error_code ec;
  std::filesystem::create_directories(tmp.dir, ec);
  if (ec) return Result<FacetModel>::err(ErrorCode::IoError, "Failed to create Gmsh temp working directory");

  const std::filesystem::path brep_path = tmp.dir / "model.brep", geo_path = tmp.dir / "mesh.geo", msh_path = tmp.dir / "mesh.msh";
  if (!BRepTools::Write(model.compound(), brep_path.string().c_str(),
                        Standard_False, Standard_False, TopTools_FormatVersion_CURRENT)) {
    return Result<FacetModel>::err(ErrorCode::IoError, "Failed to export B-Rep for Gmsh");
  }

  auto run_and_parse = [&](const FacetingSpec& active_spec, bool safe_fallback,
                           bool single_thread_2d, int threads,
                           std::string& out_log) -> Result<FacetModel> {
    std::error_code rm_ec;
    std::filesystem::remove(msh_path, rm_ec);
    std::ofstream geo_out(geo_path);
    if (!geo_out) {
      return Result<FacetModel>::err(ErrorCode::IoError, "Failed to write Gmsh .geo script");
    }
    geo_out << build_gmsh_geo_script("model.brep", "mesh.msh", model, active_spec,
                                     safe_fallback, single_thread_2d);
    geo_out.close();
    Status st = run_gmsh_process(gmsh_bin, tmp.dir, geo_path, threads, spec.cancel, out_log);
    if (st.is_err()) return Result<FacetModel>::err(st.error().code, st.error().message);
    auto msh_res = parse_gmsh_msh4(msh_path.string());
    if (msh_res.is_err()) {
      return Result<FacetModel>::err(msh_res.error().code, msh_res.error().message);
    }
    return build_facet_model_from_gmsh_msh(model, std::move(msh_res.value()));
  };
  auto is_plc_failure = [](const std::string& log) {
    return log.find("PLC Error") != std::string::npos ||
           log.find("Invalid boundary mesh") != std::string::npos;
  };
  const bool keep_tmp = std::getenv("MESHX_KEEP_GMSH_TMP") != nullptr;
  const int nthreads = resolve_gmsh_threads(spec);

  std::string gmsh_log;
  auto res = run_and_parse(spec, false, false, nthreads, gmsh_log);
  if (res.is_ok()) {
    if (nthreads > 1) {
      const std::size_t open_edges = count_model_open_edges(res.value());
      if (open_edges > 0) {
        emit_mt_fallback_warn(
            spec.progress,
            "Multi-threaded Gmsh 2D meshing is not possible safely for this geometry (" +
                std::to_string(open_edges) + " open boundary half-edge(s))");
        std::string st_log;
        auto st_res = run_and_parse(spec, false, true, nthreads, st_log);
        if (st_res.is_ok() && count_model_open_edges(st_res.value()) <= open_edges) {
          return st_res;
        }
      }
    }
    return res;
  }
  if (res.error().code == ErrorCode::Cancelled) {
    return res;
  }

  const bool plc = is_plc_failure(gmsh_log);
  std::string fb_log;
  if (plc && spec.gmsh_algorithm_2d == 6) {
    if (nthreads > 1) {
      emit_mt_fallback_warn(spec.progress, "Multi-threaded Gmsh meshing failed for this geometry");
      auto st_res = run_and_parse(spec, false, true, nthreads, fb_log);
      if (st_res.is_ok()) return st_res;
    }
    tmp.keep = keep_tmp;
    return Result<FacetModel>::err(res.error().code, res.error().message);
  }
  FacetingSpec retry_spec = spec;
  if (plc) retry_spec.gmsh_algorithm_2d = 6;
  if (nthreads > 1) {
    emit_mt_fallback_warn(spec.progress, "Multi-threaded Gmsh meshing failed for this geometry");
  }
  auto fb_res = run_and_parse(retry_spec, !plc, true, plc ? nthreads : 1, fb_log);
  if (fb_res.is_err()) tmp.keep = keep_tmp;
  return fb_res;
}

}  // namespace meshx
