// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "meshx/core/progress.hpp"
#include "meshx/core/result.hpp"

namespace meshx::api {

class Project;

struct PythonCadEnv {
  std::string python_path;
  std::string version;
  bool has_cadquery = false;
  bool has_paramak = false;
  bool has_build123d = false;
  bool has_parastell = false;

  bool usable() const {
    return has_cadquery || has_build123d || has_paramak || has_parastell;
  }
  int capability_score(bool prefer_paramak = false, bool prefer_parastell = false) const {
    if (!usable()) return 0;
    int s = (has_cadquery ? 2 : 0) + (has_build123d ? 1 : 0);
    if (has_paramak) s += prefer_paramak ? 10 : 3;
    if (has_parastell) s += prefer_parastell ? 10 : 3;
    return s;
  }
};

struct PythonCadImportOptions {
  std::string script_path;
  std::string python_executable;  // Empty = auto-discover best Python env
  std::string target_name;        // Empty = auto-detect Reactor/Assembly/Workplane/show_object
  std::string source_unit;        // Empty = Project working_unit ("cm")
  ProgressSink progress;
  CancelToken cancel;
};

// Probe candidate Python interpreters (explicit hint, env vars, Conda/Mamba/venv, PATH).
std::vector<PythonCadEnv> discover_cad_python_envs(std::string_view extra_hint = "");

// Probe a single Python executable for cadquery / paramak / build123d / parastell support.
PythonCadEnv inspect_cad_python_env(std::string_view python_executable,
                                    std::string_view work_dir = "");

// Return the highest-scoring Python interpreter path, or empty string if none found.
std::string find_best_cad_python(std::string_view hint = "",
                                 bool prefer_paramak = false,
                                 std::string_view work_dir = "",
                                 bool prefer_parastell = false);

// Execute a Python CadQuery/Paramak/build123d script out-of-process and import its solids,
// volume names, material tags, and colors into `project` via in-memory/streamed OCCT BREP.
Status import_python_cad_script(Project& project,
                              const PythonCadImportOptions& opts,
                              std::string* out_log = nullptr);

// Return true when `filepath` matches ParaStell's YAML config schema (not a MeshX recipe).
bool is_parastell_yaml_config(std::string_view filepath);

}  // namespace meshx::api
