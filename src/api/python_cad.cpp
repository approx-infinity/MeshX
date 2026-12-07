// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/api/python_cad.hpp"

#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "meshx/api/project.hpp"

namespace meshx::api {
namespace detail {
std::string build_cad_extractor_py();
}

namespace {

struct TempDirGuard {
  std::filesystem::path dir;
  ~TempDirGuard() {
    if (!dir.empty()) {
      std::error_code ec;
      std::filesystem::remove_all(dir, ec);
    }
  }
};

bool is_exec_file(const std::filesystem::path& p) {
  std::error_code ec;
  return !p.empty() && std::filesystem::is_regular_file(p, ec) && ::access(p.c_str(), X_OK) == 0;
}

std::vector<std::string> split_pipe(const std::string& line) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (true) {
    const std::size_t pos = line.find('|', start);
    if (pos == std::string::npos) {
      parts.push_back(line.substr(start));
      break;
    }
    parts.push_back(line.substr(start, pos - start));
    start = pos + 1;
  }
  return parts;
}

Status run_python_args(const std::string& py_bin,
                       const std::filesystem::path& work_dir,
                       const std::vector<std::string>& args,
                       const CancelToken& cancel,
                       std::string& out_log) {
  int pipefd[2]{-1, -1};
  if (::pipe(pipefd) != 0) return Status::err(ErrorCode::IoError, "Failed to create pipe for Python");
  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(pipefd[0]);
    ::close(pipefd[1]);
    return Status::err(ErrorCode::IoError, "Failed to fork Python CAD process");
  }
  if (pid == 0) {
    ::close(pipefd[0]);
    ::dup2(pipefd[1], STDOUT_FILENO);
    ::dup2(pipefd[1], STDERR_FILENO);
    ::close(pipefd[1]);
    if (!work_dir.empty() && ::chdir(work_dir.c_str()) != 0) _exit(127);
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(py_bin.c_str()));
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    ::execvp(py_bin.c_str(), argv.data());
    _exit(127);
  }
  ::close(pipefd[1]);
  ::fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
  int status = 0;
  char buf[2048];
  auto drain = [&] {
    for (ssize_t n = 0; (n = ::read(pipefd[0], buf, sizeof(buf))) > 0;) {
      out_log.append(buf, static_cast<std::size_t>(n));
    }
  };
  while (true) {
    drain();
    if (cancel.is_cancelled()) {
      ::kill(pid, SIGTERM);
      ::waitpid(pid, &status, 0);
      drain();
      ::close(pipefd[0]);
      return Status::err(ErrorCode::Cancelled, "Python CAD import cancelled");
    }
    if (::waitpid(pid, &status, WNOHANG) != 0) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  drain();
  ::close(pipefd[0]);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    return Status::err(ErrorCode::InternalError,
                       "Python CAD script failed: " + out_log);
  }
  return Status::ok();
}

const char* kProbeCode =
    "import importlib.util, sys\n"
    "h = lambda n: 1 if importlib.util.find_spec(n) is not None else 0\n"
    "print(f'MESHX_PROBE|{sys.version.split()[0]}|{h(\"cadquery\")}|{h(\"paramak\")}|{h(\"build123d\")}')\n";

}  // namespace

PythonCadEnv inspect_cad_python_env(std::string_view python_executable,
                                    std::string_view work_dir) {
  PythonCadEnv env;
  const std::filesystem::path py{std::string(python_executable)};
  if (!is_exec_file(py)) return env;
  env.python_path = py.string();

  std::string out;
  CancelToken never;
  const std::filesystem::path wd =
      work_dir.empty() ? std::filesystem::path{} : std::filesystem::path(std::string(work_dir));
  const Status st = run_python_args(env.python_path, wd, {"-c", kProbeCode}, never, out);
  if (st.is_err()) return env;

  std::istringstream iss(out);
  std::string line;
  while (std::getline(iss, line)) {
    if (line.rfind("MESHX_PROBE|", 0) == 0) {
      const auto f = split_pipe(line);
      if (f.size() >= 5) {
        env.version = f[1];
        env.has_cadquery = (f[2] == "1");
        env.has_paramak = (f[3] == "1");
        env.has_build123d = (f[4] == "1");
      }
      break;
    }
  }
  return env;
}

std::vector<PythonCadEnv> discover_cad_python_envs(std::string_view extra_hint) {
  std::vector<std::string> candidates;
  std::set<std::string> seen;
  auto push_if = [&](const std::filesystem::path& p) {
    if (p.empty() || !is_exec_file(p)) return;
    const std::string key = p.lexically_normal().string();
    if (seen.insert(key).second) candidates.push_back(p.string());
  };

  if (!extra_hint.empty()) push_if(std::filesystem::path(std::string(extra_hint)));
  for (const char* ev : {"MESHX_CAD_PYTHON", "MESHX_PYTHON"}) {
    if (const char* v = std::getenv(ev); v && *v) push_if(std::filesystem::path(v));
  }
  for (const char* ev : {"VIRTUAL_ENV", "CONDA_PREFIX"}) {
    if (const char* v = std::getenv(ev); v && *v) {
      push_if(std::filesystem::path(v) / "bin" / "python");
      push_if(std::filesystem::path(v) / "bin" / "python3");
    }
  }
  if (const char* path_env = std::getenv("PATH")) {
    std::stringstream ss(path_env);
    std::string dir;
    while (std::getline(ss, dir, ':')) {
      push_if(std::filesystem::path(dir) / "python3");
      push_if(std::filesystem::path(dir) / "python");
    }
  }

  std::vector<std::filesystem::path> base_roots = {
      "/opt/conda", "/opt/miniforge3", "/opt/mambaforge"};
  if (const char* home = std::getenv("HOME")) {
    const std::filesystem::path h(home);
    for (const char* sub : {"miniforge3", "mambaforge", "miniconda3", "anaconda3",
                            "micromamba", ".conda", ".local/share/mamba"}) {
      base_roots.push_back(h / sub);
    }
    push_if(h / ".venv" / "bin" / "python");
    push_if(h / "venv" / "bin" / "python");
  }
  std::error_code ec;
  push_if(std::filesystem::current_path(ec) / ".venv" / "bin" / "python");
  push_if(std::filesystem::current_path(ec) / "venv" / "bin" / "python");

  for (const auto& root : base_roots) {
    push_if(root / "bin" / "python");
    const std::filesystem::path envs_dir = root / "envs";
    if (!std::filesystem::is_directory(envs_dir, ec)) continue;
    for (const auto& entry : std::filesystem::directory_iterator(envs_dir, ec)) {
      if (entry.is_directory(ec)) {
        push_if(entry.path() / "bin" / "python");
        push_if(entry.path() / "bin" / "python3");
      }
    }
  }

  std::vector<PythonCadEnv> out;
  for (const std::string& cand : candidates) {
    PythonCadEnv env = inspect_cad_python_env(cand);
    if (env.usable()) out.push_back(std::move(env));
  }
  return out;
}

std::string find_best_cad_python(std::string_view hint,
                                 bool prefer_paramak,
                                 std::string_view work_dir) {
  if (!hint.empty()) {
    PythonCadEnv env = inspect_cad_python_env(hint, work_dir);
    if (env.usable()) return env.python_path;
    return {};
  }
  const auto envs = discover_cad_python_envs();
  int best_score = 0;
  std::string best_path;
  for (const auto& e : envs) {
    const int sc = e.capability_score(prefer_paramak);
    if (sc > best_score) {
      best_score = sc;
      best_path = e.python_path;
    }
  }
  return best_path;
}

Status import_python_cad_script(Project& project,
                                const PythonCadImportOptions& opts,
                                std::string* out_log) {
  namespace fs = std::filesystem;
  const fs::path script_p(opts.script_path);
  if (!fs::exists(script_p)) {
    return Status::err(ErrorCode::IoError, "Python script not found: " + opts.script_path);
  }

  bool mentions_paramak = false;
  {
    std::ifstream sin(script_p);
    std::string line;
    while (std::getline(sin, line)) {
      if (line.find("paramak") != std::string::npos) {
        mentions_paramak = true;
        break;
      }
    }
  }

  const std::string script_dir = script_p.parent_path().string();
  const std::string py_bin =
      find_best_cad_python(opts.python_executable, mentions_paramak, script_dir);
  if (py_bin.empty()) {
    return Status::err(
        ErrorCode::InternalError,
        "No Python environment with CadQuery / Paramak / build123d was found. "
        "Install cadquery/paramak in Conda/venv and configure it in Edit -> Preferences -> Python CAD "
        "(or set MESHX_CAD_PYTHON).");
  }
  if (mentions_paramak) {
    const PythonCadEnv env = inspect_cad_python_env(py_bin, script_dir);
    if (!env.has_paramak) {
      return Status::err(
          ErrorCode::InternalError,
          "Script imports 'paramak', but selected Python (" + py_bin +
              ") does not have paramak installed.");
    }
  }

  if (opts.progress) opts.progress(0.15, "Executing Python CAD script...");

  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  TempDirGuard tmp{fs::temp_directory_path() /
                   ("meshx_pycad_" + std::to_string(::getpid()) + "_" + std::to_string(stamp))};
  std::error_code ec;
  fs::create_directories(tmp.dir, ec);
  if (ec) return Status::err(ErrorCode::IoError, "Failed to create Python CAD temp dir");

  const fs::path helper_py = tmp.dir / "extract_cad.py";
  {
    std::ofstream hout(helper_py);
    if (!hout) return Status::err(ErrorCode::IoError, "Failed to write Python extractor script");
    hout << detail::build_cad_extractor_py();
  }

  std::string raw_log;
  const fs::path abs_script = fs::weakly_canonical(script_p, ec);
  const std::string script_arg = ec ? opts.script_path : abs_script.string();
  const Status rst = run_python_args(
      py_bin, script_p.parent_path(),
      {helper_py.string(), script_arg, tmp.dir.string(), opts.target_name},
      opts.cancel, raw_log);
  if (out_log) *out_log = raw_log;
  if (rst.is_err()) return rst;

  if (opts.progress) opts.progress(0.75, "Loading BREP geometry from Python...");

  const fs::path brep_path = tmp.dir / "model.brep";
  const fs::path step_path = tmp.dir / "model.step";
  const fs::path manifest_path = tmp.dir / "manifest.txt";
  Status ist = Status::ok();
  const std::string py_unit = opts.source_unit.empty() ? "cm" : opts.source_unit;
  if (fs::exists(step_path) && !fs::exists(brep_path)) {
    ist = project.import_cad(step_path.string(), py_unit);
    if (ist.is_err()) return ist;
  } else {
    std::ifstream bin(brep_path, std::ios::binary);
    if (!bin) {
      return Status::err(ErrorCode::IoError, "Python extractor did not produce model.brep");
    }
    std::ostringstream bbuf;
    bbuf << bin.rdbuf();
    const std::string brep_bytes = bbuf.str();

    ist = project.import_brep_bytes(brep_bytes, opts.source_unit);
    if (ist.is_err()) {
      // Fallback to STEP if Python's OCP wrote a newer BREP version than system OCCT reads.
      std::string step_log;
      const Status s_rst = run_python_args(
          py_bin, script_p.parent_path(),
          {helper_py.string(), script_arg, tmp.dir.string(), opts.target_name, "--step"},
          opts.cancel, step_log);
      if (s_rst.is_ok() && fs::exists(step_path)) {
        ist = project.import_cad(step_path.string(), py_unit);
      }
      if (ist.is_err()) return ist;
    }
  }

  std::ifstream min(manifest_path);
  if (min) {
    const auto vols = project.volumes();
    std::string line;
    while (std::getline(min, line)) {
      const auto f = split_pipe(line);
      if (f.size() < 8 || f[0] != "VOL") continue;
      const std::size_t idx = std::stoull(f[1]);
      if (idx == 0 || idx > vols.size()) continue;
      const std::uint32_t vid = vols[idx - 1].id;
      if (!f[2].empty()) project.rename_volume(vid, f[2]);
      if (!f[3].empty()) project.assign_material({vid}, f[3], true);
      if (f[7] == "1") {
        project.set_volume_color(vid, Rgb{std::stof(f[4]), std::stof(f[5]), std::stof(f[6])});
      }
    }
  }
  project.assign_from_cad_names();
  if (opts.progress) opts.progress(1.0, "Python CAD import complete");
  return Status::ok();
}

}  // namespace meshx::api
