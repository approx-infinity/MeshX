// SPDX-License-Identifier: BSD-3-Clause
#include <cstdio>
#include <map>
#include <string>
#include <string_view>

#include "meshx/api/inspect.hpp"
#include "meshx/api/project.hpp"

using namespace meshx::api;

namespace {

void print_usage() {
  std::fprintf(stderr,
               "Usage:\n"
               "  meshx inspect <cad-file> [--json]\n"
               "  meshx convert <in-cad> <out.h5m> [--material glob=mat] "
               "[--deflection d] [--mesher occt|gmsh] [--gmsh-algo2d N] [--gmsh-algo3d N] [--threads N] [--volume-tets] "
               "[--overlaps error|ignore|priority|split] "
               "[--graveyard] [--vtk out.vtk] [--msh out.msh] [--tet-h5m out_tet.h5m] [--report out.json]\n"
               "  meshx fem-convert <in-cad> <out.exo> [--order 1|2] [--min-size s] [--max-size s] "
               "[--min-jacobian 0.1] [--auto-refine] [--refine-iters N] [--material glob=mat] "
               "[--msh out.msh] [--vtu out.vtu] [--threads N] [--report out.json]\n"
               "  meshx run <recipe.yaml>\n"
               "  meshx verify <file.h5m> [--rays N] [--json out.json] "
               "[--openmc] [--particles N] [--vol-samples N] [--openmc-python py]\n"
               "  meshx retag <in.h5m> -o <out.h5m> [--rename old=new] "
               "[--vol id=mat]\n");
}

int cmd_inspect(int argc, char** argv) {
  if (argc < 3) {
    print_usage();
    return 2;
  }
  const char* path = nullptr;
  bool as_json = false;
  for (int i = 2; i < argc; ++i) {
    const std::string_view arg(argv[i]);
    if (arg == "--json") {
      as_json = true;
    } else if (!path) {
      path = argv[i];
    } else {
      print_usage();
      return 2;
    }
  }
  if (!path) {
    print_usage();
    return 2;
  }
  auto res = inspect_file(path);
  if (res.is_err()) {
    std::fprintf(stderr, "Error: %s\n", res.error().message.c_str());
    return 1;
  }
  const auto& s = res.value();
  if (as_json) {
    const std::string json = inspect_to_json(s);
    std::fwrite(json.data(), 1, json.size(), stdout);
    return 0;
  }
  std::printf("File:   %s\nFormat: %s\n", s.filepath.c_str(), s.format.c_str());
  std::printf("Units:  %s (source: %s, scale: %.6g)\n",
              s.working_unit.c_str(), s.source_unit.c_str(), s.unit_scale);
  std::printf("Counts: volumes=%zu, surfaces=%zu, curves=%zu, vertices=%zu\n",
              s.volume_count, s.surface_count, s.curve_count, s.vertex_count);
  std::printf("BBox:   [%.4g, %.4g, %.4g] .. [%.4g, %.4g, %.4g]\n",
              s.bbox.lo.x, s.bbox.lo.y, s.bbox.lo.z,
              s.bbox.hi.x, s.bbox.hi.y, s.bbox.hi.z);
  for (const auto& v : s.volumes) {
    std::printf("  [%u] %-20s vol=%.6g  rgb=(%.2f,%.2f,%.2f)\n",
                v.id, v.name.c_str(), v.volume, v.color.r, v.color.g, v.color.b);
  }
  return 0;
}

int cmd_convert(int argc, char** argv) {
  if (argc < 4) {
    print_usage();
    return 2;
  }
  Recipe r;
  r.input_file = argv[2];
  r.output_h5m = argv[3];
  for (int i = 4; i < argc; ++i) {
    const std::string_view arg(argv[i]);
    if (arg == "--material" && i + 1 < argc) {
      std::string kv(argv[++i]);
      const std::size_t eq = kv.find('=');
      if (eq != std::string::npos) {
        r.material_globs.emplace_back(kv.substr(0, eq), kv.substr(eq + 1));
      }
    } else if (arg == "--deflection" && i + 1 < argc) {
      r.deflection = std::stod(argv[++i]);
    } else if (arg == "--mesher" && i + 1 < argc) {
      r.mesher = argv[++i];
    } else if (arg == "--gmsh-algo2d" && i + 1 < argc) {
      r.gmsh_algorithm_2d = std::stoi(argv[++i]);
    } else if (arg == "--gmsh-algo3d" && i + 1 < argc) {
      r.gmsh_algorithm_3d = std::stoi(argv[++i]);
    } else if (arg == "--threads" && i + 1 < argc) {
      r.gmsh_threads = std::stoi(argv[++i]);
    } else if (arg == "--volume-tets") {
      r.volume_tets = true;
      r.mesher = "gmsh";
    } else if (arg == "--overlaps" && i + 1 < argc) {
      r.overlaps = argv[++i];
    } else if (arg == "--graveyard") {
      r.add_graveyard = true;
    } else if (arg == "--vtk" && i + 1 < argc) {
      r.output_vtk = argv[++i];
    } else if (arg == "--msh" && i + 1 < argc) {
      r.output_msh = argv[++i];
    } else if (arg == "--tet-h5m" && i + 1 < argc) {
      r.output_tet_h5m = argv[++i];
    } else if (arg == "--report" && i + 1 < argc) {
      r.output_report_json = argv[++i];
    }
  }
  auto res = run_recipe(r);
  if (res.is_err()) {
    std::fprintf(stderr, "Error: %s\n", res.error().message.c_str());
    return 1;
  }
  std::printf("%s", res.value().text_report.c_str());
  return res.value().watertight ? 0 : 1;
}

int cmd_fem_convert(int argc, char** argv) {
  if (argc < 4) {
    print_usage();
    return 2;
  }
  Recipe r;
  r.workbench = "fem";
  r.mesher = "gmsh";
  r.input_file = argv[2];
  r.output_exo = argv[3];
  for (int i = 4; i < argc; ++i) {
    const std::string_view arg(argv[i]);
    if (arg == "--material" && i + 1 < argc) {
      std::string kv(argv[++i]);
      const std::size_t eq = kv.find('=');
      if (eq != std::string::npos) r.material_globs.emplace_back(kv.substr(0, eq), kv.substr(eq + 1));
    } else if (arg == "--order" && i + 1 < argc) {
      r.element_order = (std::stoi(argv[++i]) == 2) ? 2 : 1;
    } else if (arg == "--min-size" && i + 1 < argc) {
      r.min_mesh_size = std::stod(argv[++i]);
    } else if (arg == "--max-size" && i + 1 < argc) {
      r.max_mesh_size = std::stod(argv[++i]);
    } else if (arg == "--threads" && i + 1 < argc) {
      r.gmsh_threads = std::stoi(argv[++i]);
    } else if (arg == "--min-jacobian" && i + 1 < argc) {
      r.min_jacobian = std::stod(argv[++i]);
    } else if (arg == "--auto-refine") {
      r.auto_refine = true;
    } else if (arg == "--refine-iters" && i + 1 < argc) {
      r.refine_iters = std::stoi(argv[++i]);
      r.auto_refine = true;
    } else if (arg == "--msh" && i + 1 < argc) {
      r.output_msh = argv[++i];
    } else if (arg == "--vtu" && i + 1 < argc) {
      r.output_vtu = argv[++i];
    } else if (arg == "--report" && i + 1 < argc) {
      r.output_report_json = argv[++i];
    } else if (arg == "--overlaps" && i + 1 < argc) {
      r.overlaps = argv[++i];
    }
  }
  auto res = run_recipe(r);
  if (res.is_err()) {
    std::fprintf(stderr, "Error: %s\n", res.error().message.c_str());
    return 1;
  }
  std::printf("%s", res.value().text_report.c_str());
  return res.value().passed ? 0 : 1;
}

int cmd_run(const char* recipe_path) {
  auto r = load_recipe_file(recipe_path);
  if (r.is_err()) {
    std::fprintf(stderr, "Error: %s\n", r.error().message.c_str());
    return 1;
  }
  auto res = run_recipe(r.value());
  if (res.is_err()) {
    std::fprintf(stderr, "Error: %s\n", res.error().message.c_str());
    return 1;
  }
  std::printf("%s", res.value().text_report.c_str());
  return res.value().watertight ? 0 : 1;
}

int cmd_verify(int argc, char** argv) {
  if (argc < 3) {
    print_usage();
    return 2;
  }
  std::size_t rays = 1000, particles = 10000, vol_samples = 50000;
  std::string json_out, openmc_py;
  bool run_openmc = false;
  for (int i = 3; i < argc; ++i) {
    const std::string_view arg(argv[i]);
    if (arg == "--rays" && i + 1 < argc) rays = std::stoull(argv[++i]);
    else if (arg == "--json" && i + 1 < argc) json_out = argv[++i];
    else if (arg == "--openmc") run_openmc = true;
    else if (arg == "--particles" && i + 1 < argc) particles = std::stoull(argv[++i]);
    else if (arg == "--vol-samples" && i + 1 < argc) vol_samples = std::stoull(argv[++i]);
    else if (arg == "--openmc-python" && i + 1 < argc) { openmc_py = argv[++i]; run_openmc = true; }
  }
  auto res = verify_h5m_file(argv[2], rays, json_out);
  if (res.is_err()) {
    std::fprintf(stderr, "Error: %s\n", res.error().message.c_str());
    return 1;
  }
  std::printf("%s", res.value().text_report.c_str());
  bool ok = res.value().passed;
  if (run_openmc) {
    auto ores = verify_h5m_openmc(argv[2], particles, vol_samples, openmc_py);
    if (ores.is_err()) {
      std::fprintf(stderr, "OpenMC Validation Error: %s\n", ores.error().message.c_str());
      return 1;
    }
    std::printf("%s", ores.value().text_report.c_str());
    ok = ok && ores.value().passed;
  }
  return ok ? 0 : 1;
}

int cmd_retag(int argc, char** argv) {
  if (argc < 5) {
    print_usage();
    return 2;
  }
  std::string in_path = argv[2];
  std::string out_path;
  std::map<std::string, std::string> renames;
  std::map<std::uint32_t, std::string> vol_mats;
  for (int i = 3; i < argc; ++i) {
    const std::string_view arg(argv[i]);
    if (arg == "-o" && i + 1 < argc) {
      out_path = argv[++i];
    } else if (arg == "--rename" && i + 1 < argc) {
      std::string kv(argv[++i]);
      const std::size_t eq = kv.find('=');
      if (eq != std::string::npos) renames[kv.substr(0, eq)] = kv.substr(eq + 1);
    } else if (arg == "--vol" && i + 1 < argc) {
      std::string kv(argv[++i]);
      const std::size_t eq = kv.find('=');
      if (eq != std::string::npos) {
        vol_mats[static_cast<std::uint32_t>(std::stoul(kv.substr(0, eq)))] =
            kv.substr(eq + 1);
      }
    }
  }
  if (out_path.empty()) {
    print_usage();
    return 2;
  }
  auto st = retag_h5m_file(in_path, out_path, renames, vol_mats);
  if (st.is_err()) {
    std::fprintf(stderr, "Error: %s\n", st.error().message.c_str());
    return 1;
  }
  std::printf("Wrote retagged H5M: %s\n", out_path.c_str());
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    print_usage();
    return 2;
  }
  const std::string_view cmd(argv[1]);
  if (cmd == "inspect") return cmd_inspect(argc, argv);
  if (cmd == "convert") return cmd_convert(argc, argv);
  if (cmd == "fem-convert") return cmd_fem_convert(argc, argv);
  if (cmd == "run" && argc >= 3) return cmd_run(argv[2]);
  if (cmd == "verify") return cmd_verify(argc, argv);
  if (cmd == "retag") return cmd_retag(argc, argv);
  print_usage();
  return 2;
}
