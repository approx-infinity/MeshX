// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/command_exec.hpp"

#include <QDir>
#include <QElapsedTimer>
#include <QStatusBar>

#include <memory>
#include <vector>

#include "meshx/gui/main_window.hpp"

namespace meshx::gui {

namespace {

// Single table-driven command registry (GUI-2.3 / I20).
struct CommandEntry { const char* name; const char* usage; const char* summary; bool mutates_project; };

constexpr CommandEntry kCommands[] = {
    {"import", "import <path> [var] [unit]", "Import CAD/DAGMC/Python/ParaStell-YAML (STEP/IGES/BREP/PY/YAML/H5M/MSH/VTK/STL)", true},
    {"py", "py <code>", "Execute inline CadQuery/Paramak/ParaStell Python code and render solids", true},
    {"heal", "heal [tol]", "Heal geometry (default tol from PipelineSettings)", true},
    {"imprint", "imprint [fuzzy] [policy]", "Imprint & merge (policy: error|priority|split|ignore)", true},
    {"material", "material <glob|id> [id] <mat>", "Assign material by volume name glob or volume ID", true},
    {"bc", "bc plane <px> <py> <pz> <nx> <ny> <nz> <kind>", "Assign BC to surfaces on a plane", true},
    {"graveyard", "graveyard [margin] [thickness]", "Enable graveyard bounding shell", true},
    {"meshsize", "meshsize <min> <max> | vol|surf|curve <id> <min> <max> | clear", "Set global or local mesh size", true},
    {"mesher", "mesher <occt|gmsh>", "Select mesher backend (OCCT TKMesh or Gmsh)", true},
    {"gmshalgo", "gmshalgo <2d> [3d]", "Set Gmsh 2D/3D algorithms (2D: 1,2,5,6,7; 3D: 1,4,7,9,10)", true},
    {"volumemesh", "volumemesh <on|off>", "Toggle 3D conformal tetrahedral volume mesh (Gmsh)", true},
    {"facet", "facet [defl] [ang] [min] [max] [mesher] [tet|surf]", "Run shared-edge watertight faceting", true},
    {"verify", "verify [ray_samples]", "Run watertight/overlap/ray verification", true},
    {"verify_openmc", "verify_openmc [particles] [vol_samples] [python]", "Run OpenMC dummy-material volume + transport check", true},
    {"fem_mesh", "fem_mesh", "Generate conformal FEM 3D tetrahedral mesh", true},
    {"fem_refine", "fem_refine", "Run global FEM adaptive auto-refinement", true},
    {"fem_local_refine", "fem_local_refine [vol_id...]", "Run local FEM auto-refinement on specified/selected volumes", true},
    {"fem_verify", "fem_verify", "Run FEM mesh quality & Exodus conformity audit", false},
    {"export", "export <path.h5m> [--vtk v] [--msh m] [--tet-h5m t]", "Export DAGMC .h5m (plus .vtk/.msh/volumetric .h5m)", true},
    {"exportmesh", "exportmesh <path.msh|path.h5m|path.vtk>", "Export conformal .msh, volumetric .h5m, or .vtk mesh", true},
    {"run_all", "run_all", "Run heal -> imprint -> facet -> verify", true},
    {"volumes", "volumes", "List volumes, materials, and volumes", false},
    {"surfaces", "surfaces", "List surface count and boundary conditions", false},
    {"fit", "fit", "Fit 3D camera to model", false},
    {"wireframe", "wireframe [on|off]", "Toggle wireframe rendering", false},
    {"xray", "xray [on|off]", "Toggle X-ray transparency", false},
    {"voledges", "voledges [on|off]", "Toggle 3D volume tet mesh edges", false},
    {"view", "view <iso|front|back|left|right|top|bottom>", "Set standard camera view", false},
    {"colorby", "colorby <volume|material|status|bc>", "Color mesh by volume, material, status, or BC", false},
    {"clip", "clip <off|xy|yz|zx|view> [0..1]", "Toggle dynamic section/clipping plane", false},
    {"grid", "grid [on|off]", "Toggle ground reference grid", false},
    {"ortho", "ortho [on|off]", "Toggle orthographic projection", false},
    {"select", "select <id...>", "Select volumes by ID", false},
    {"delete", "delete [id...]", "Delete selected or specified volumes", true},
    {"hide", "hide [id...]", "Hide selected or specified volumes", false},
    {"isolate", "isolate [id]", "Isolate selected or specified volume", false},
    {"show", "show [all]", "Show all volumes", false},
    {"theme", "theme <light|dark>", "Switch Light/Dark UI theme", false},
    {"bgcolor", "bgcolor <auto|cad|studio|white|slate|ocean|twilight|obsidian|carbon|sand|#hex>", "Set 3D viewport background color", false},
    {"clear", "clear", "Clear console output", false},
    {"pwd", "pwd", "Print current working directory", false},
    {"cd", "cd <dir>", "Change current working directory", false},
    {"help", "help", "Show this command reference", false},
};

}  // namespace

QStringList split_command_tokens(const QString& line) {
  QStringList tokens;
  QString cur;
  QChar quote;
  bool in_token = false;
  for (int i = 0; i < line.size(); ++i) {
    const QChar ch = line[i];
    if (!quote.isNull()) { if (ch == quote) quote = QChar(); else cur.append(ch); continue; }
    if (ch == '"' || ch == '\'') { quote = ch; in_token = true; continue; }
    if (ch.isSpace()) { if (in_token) { tokens.append(cur); cur.clear(); in_token = false; } continue; }
    cur.append(ch); in_token = true;
  }
  if (in_token) tokens.append(cur);
  return tokens;
}

QString quote_command_arg(const QString& arg) {
  return (arg.isEmpty() || arg.contains(' ') || arg.contains('\t')) ? ("\"" + arg + "\"") : arg;
}

QString command_help_text() {
  QString out = "meshx> Commands:";
  for (const auto& c : kCommands) out += QString("\n  %1  —  %2").arg(QString::fromLatin1(c.usage), -46).arg(c.summary);
  return out;
}

QStringList known_command_names() {
  QStringList names;
  for (const auto& c : kCommands) names.append(QString::fromLatin1(c.name));
  return names;
}

bool is_mutating_command(const QString& cmd_name) {
  const QString low = cmd_name.toLower();
  for (const auto& c : kCommands) if (low == QLatin1String(c.name)) return c.mutates_project;
  return false;
}

void MainWindow::execute_command(const QString& raw, bool from_console) {
  const QString trimmed = raw.trimmed();
  if (trimmed.isEmpty() || trimmed.startsWith('#')) return;

  const QStringList toks = split_command_tokens(trimmed);
  if (toks.isEmpty()) return;
  const QString cmd = toks[0].toLower();

  if (worker_ && is_mutating_command(cmd)) {
    command_dock_->log_error("Busy: wait for the current operation to finish before running '" + cmd + "'.");
    return;
  }

  auto finish_sync = [&](bool ok, const QString& info = QString()) {
    if (!info.isEmpty()) { if (ok) command_dock_->log_info(info); else command_dock_->log_error(info); }
    if (!from_console) command_dock_->echo_command(trimmed, ok);
  };
  if (try_execute_fem_command(cmd, toks, trimmed, from_console)) return;
  if (cmd == "help") { finish_sync(true, command_help_text()); return; }
  if (cmd == "clear") { command_dock_->clear_console(); return; }
  if (cmd == "pwd") { finish_sync(true, QDir::currentPath()); return; }
  if (cmd == "cd") {
    const QString target = (toks.size() >= 2) ? toks[1] : QDir::homePath();
    if (QDir::setCurrent(target)) { update_cwd_indicator(); finish_sync(true, "Working directory: " + QDir::currentPath()); }
    else finish_sync(false, "Directory not found: " + target);
    return;
  }
  if (cmd == "fit") { viewport_->fit_view(); finish_sync(true); return; }
  if (cmd == "wireframe" || cmd == "xray" || cmd == "voledges") {
    QAction* act = (cmd == "wireframe") ? act_wire_ : ((cmd == "xray") ? act_xray_ : act_vol_edges_);
    const bool on = (toks.size() >= 2) ? (toks[1].toLower() == "on" || toks[1] == "1") : !act->isChecked();
    act->blockSignals(true); act->setChecked(on); act->blockSignals(false);
    if (cmd == "wireframe") viewport_->set_wireframe(on);
    else if (cmd == "xray") viewport_->set_xray(on);
    else viewport_->set_show_volume_edges(on);
    finish_sync(true); return;
  }
  if (cmd == "view") {
    const QString v = (toks.size() >= 2) ? toks[1].toLower() : "iso";
    static const struct { const char* k; float az, el; } kV[] = {
        {"iso", -45, 30}, {"front", -90, 0}, {"back", 90, 0}, {"left", 180, 0}, {"right", 0, 0}, {"top", -90, 89}, {"bottom", -90, -89}};
    for (const auto& e : kV) if (v == e.k) { viewport_->set_standard_view(e.az, e.el); finish_sync(true); return; }
    finish_sync(false, "Unknown view: " + v); return;
  }
  if (cmd == "theme") {
    const QString t = (toks.size() >= 2) ? toks[1].toLower() : "";
    if (t == "light" || t == "dark") { apply_theme(t == "dark" ? ThemeMode::Dark : ThemeMode::Light); finish_sync(true); }
    else finish_sync(false, "Usage: theme <light|dark>");
    return;
  }
  if (cmd == "bgcolor") { set_bgcolor_cmd(toks, trimmed, from_console); return; }
  if (cmd == "colorby") {
    const QString m = (toks.size() >= 2) ? toks[1].toLower() : "";
    static const struct { const char* k; ColorByMode mode; } kM[] = {
        {"volume", ColorByMode::Volume}, {"material", ColorByMode::Material}, {"status", ColorByMode::Status},
        {"bc", ColorByMode::BoundaryCondition}, {"cad", ColorByMode::CadColor}, {"quality", ColorByMode::QualityHeatmap}};
    for (const auto& e : kM) if (m == e.k) { viewport_->set_color_by(e.mode); finish_sync(true); return; }
    finish_sync(false, "Usage: colorby <volume|material|status|bc|cad|quality>"); return;
  }
  if (cmd == "clip") {
    const QString ax = (toks.size() >= 2) ? toks[1].toLower() : "off";
    const float pos = (toks.size() >= 3) ? toks[2].toFloat() : 0.5f;
    static const struct { const char* k; ClipAxis a; } kA[] = {
        {"off", ClipAxis::None}, {"none", ClipAxis::None}, {"xy", ClipAxis::Z}, {"yz", ClipAxis::X}, {"zx", ClipAxis::Y},
        {"xz", ClipAxis::Y}, {"x", ClipAxis::X}, {"y", ClipAxis::Y}, {"z", ClipAxis::Z}, {"view", ClipAxis::View}, {"camera", ClipAxis::View}};
    for (const auto& e : kA) if (ax == e.k) { viewport_->set_clip_plane(e.a, pos); finish_sync(true); return; }
    finish_sync(false, "Usage: clip <off|xy|yz|zx|view> [0..1]"); return;
  }
  if (cmd == "grid" || cmd == "ortho") {
    const bool on = (toks.size() >= 2) ? (toks[1].toLower() == "on" || toks[1] == "1") : true;
    if (cmd == "grid") viewport_->set_show_grid(on); else viewport_->set_orthographic(on);
    finish_sync(true); return;
  }
  if (cmd == "select") {
    std::set<std::uint32_t> sel; for (int i = 1; i < toks.size(); ++i) sel.insert(toks[i].toUInt());
    app_state_.select_volumes(sel); finish_sync(true); return;
  }
  if (cmd == "hide") {
    if (toks.size() >= 2) {
      auto hidden = app_state_.selection().hidden;
      for (int i = 1; i < toks.size(); ++i) hidden.insert(toks[i].toUInt());
      app_state_.set_hidden(hidden);
    } else viewport_->hide_selected();
    finish_sync(true); return;
  }
  if (cmd == "isolate") { if (toks.size() >= 2) app_state_.select_volumes({toks[1].toUInt()}); viewport_->isolate_selected(); finish_sync(true); return; }
  if (cmd == "show") { app_state_.set_hidden({}); finish_sync(true); return; }
  if (cmd == "delete") { delete_volumes_cmd(toks, trimmed, from_console); return; }
  if (cmd == "volumes") {
    QString out = QString("Volumes (%1):").arg(snapshot_.volumes.size());
    for (const auto& v : snapshot_.volumes)
      out += QString("\n  #%1  %2  mat=%3  vol=%4").arg(v.id).arg(QString::fromStdString(v.name))
                 .arg(v.material.empty() ? "<unassigned>" : QString::fromStdString(v.material)).arg(v.volume, 0, 'g', 5);
    finish_sync(true, out); return;
  }
  if (cmd == "surfaces") {
    int with_bc = 0; for (const auto& s : snapshot_.surfaces) if (!s.bc.empty()) ++with_bc;
    finish_sync(true, QString("Surfaces: %1 total (%2 with boundary conditions)").arg(snapshot_.surfaces.size()).arg(with_bc)); return;
  }
  if (cmd == "material") {
    std::map<std::uint32_t, std::string> before; for (const auto& v : snapshot_.volumes) before[v.id] = v.material;
    auto record_mat_undo = [&](const QString& label) {
      std::map<std::uint32_t, std::string> after; for (const auto& v : snapshot_.volumes) after[v.id] = v.material;
      if (before == after) return;
      auto apply_mats = [this](const std::map<std::uint32_t, std::string>& mp) {
        for (const auto& [id, m] : mp) project_.assign_material({id}, m, true);
        on_settings_changed(pipeline_state_, StepId::Materials); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
      };
      push_metadata_undo(label, [apply_mats, before] { apply_mats(before); }, [apply_mats, after] { apply_mats(after); });
    };
    auto finish_mat = [&](bool ok, const QString& label, const QString& msg) {
      on_settings_changed(pipeline_state_, StepId::Materials);
      mark_dirty(); refresh_snapshot(); refresh_volume_tree(); refresh_viewport_colors();
      record_mat_undo(label);
      finish_sync(ok, msg);
    };
    if (toks.size() >= 4 && toks[1].toLower() == "id") {
      const std::uint32_t vid = toks[2].toUInt();
      const std::size_t n = project_.assign_material({vid}, toks[3].toStdString(), true);
      finish_mat(n > 0, tr("Assign Material"), QString("Assigned '%1' to volume #%2.").arg(toks[3]).arg(vid)); return;
    }
    if (toks.size() >= 3) {
      const std::size_t n = project_.assign_material_by_glob(toks[1].toStdString(), toks[2].toStdString(), true);
      finish_mat(true, tr("Assign Material by Glob"), QString("Assigned '%1' to %2 volume(s).").arg(toks[2]).arg(n)); return;
    }
    finish_sync(false, "Usage: material <glob> <mat>  OR  material id <id> <mat>"); return;
  }
  if (cmd == "bc") {
    if (toks.size() >= 9 && toks[1].toLower() == "plane") {
      const Vec3 pt{toks[2].toDouble(), toks[3].toDouble(), toks[4].toDouble()};
      const Vec3 nm{toks[5].toDouble(), toks[6].toDouble(), toks[7].toDouble()};
      const std::size_t n = project_.assign_bc_by_plane(pt, nm, toks[8].toStdString());
      on_settings_changed(pipeline_state_, StepId::Materials);
      mark_dirty(); refresh_snapshot(); refresh_viewport_colors();
      finish_sync(true, QString("Assigned BC '%1' to %2 surface(s).").arg(toks[8]).arg(n)); return;
    }
    finish_sync(false, "Usage: bc plane <px> <py> <pz> <nx> <ny> <nz> <kind>"); return;
  }
  if (cmd == "graveyard") {
    settings_.graveyard = true;
    settings_.gy_margin = (toks.size() >= 2) ? toks[1].toDouble() : settings_.gy_margin;
    settings_.gy_thickness = (toks.size() >= 3) ? toks[2].toDouble() : settings_.gy_thickness;
    project_.enable_graveyard(settings_.gy_margin, 0.0, settings_.gy_thickness);
    sync_widgets_from_settings();
    viewport_->set_graveyard_preview(true, settings_.gy_margin, settings_.gy_thickness);
    on_settings_changed(pipeline_state_, StepId::Materials);
    refresh_pipeline_cards(); mark_dirty();
    finish_sync(true, QString("Graveyard enabled (margin=%1, thickness=%2).")
                          .arg(settings_.gy_margin).arg(settings_.gy_thickness));
    return;
  }
  if (cmd == "py" || trimmed.startsWith("from cadquery") || trimmed.startsWith("from paramak") ||
      trimmed.startsWith("from parastell") ||
      (cmd == "import" && toks.size() >= 3 && (toks[2] == "as" || toks[1] == "cadquery" || toks[1] == "paramak" || toks[1] == "parastell"))) {
    const QString code = (cmd == "py") ? trimmed.mid(2).trimmed() : trimmed;
    if (code.isEmpty()) { finish_sync(false, "Usage: py <code>"); return; }
    if (!code.contains('\n') && !code.contains(';') && !code.contains('=') &&
        (code.startsWith("import ") || code.startsWith("from "))) {
      finish_sync(false, "Paste multi-line Python code in the 'Script' tab and click Run Script."); return;
    }
    run_python_cad_code(code); return;
  }
  if (cmd == "import") {
    if (toks.size() < 2) { finish_sync(false, "Usage: import <path> [var] [unit]"); return; }
    if (toks[1].endsWith(".py", Qt::CaseInsensitive) || toks[1].endsWith(".yaml", Qt::CaseInsensitive) || toks[1].endsWith(".yml", Qt::CaseInsensitive)) open_python_cad_file(toks[1], toks.size() >= 3 ? toks[2] : QString(), toks.size() >= 4 ? toks[3] : QString());
    else open_cad_file(toks[1], toks.size() >= 4 ? toks[3] : (toks.size() >= 3 ? toks[2] : QString()));
    return;
  }
  if (cmd == "heal") {
    if (toks.size() >= 2) settings_.heal_tol = toks[1].toDouble();
    sync_widgets_from_settings();
    const double tol = settings_.heal_tol;
    on_step_started(pipeline_state_, StepId::Heal); refresh_pipeline_cards();
    auto timer = std::make_shared<QElapsedTimer>(); timer->start();
    run_async_task("Healing geometry...", [this, tol](ProgressSink, CancelToken) -> Status { return project_.heal(tol); },
        [this, trimmed, from_console, timer](bool ok, const QString& err) {
          on_step_finished(pipeline_state_, StepId::Heal, ok, static_cast<double>(timer->elapsed()) / 1000.0, ok ? "Geometry healed" : err.toStdString());
          if (!ok) command_dock_->log_error("Heal failed: " + err);
          else { mark_dirty(); refresh_volume_tree(); command_dock_->log_info("Heal complete."); }
          if (!from_console) command_dock_->echo_command(trimmed, ok);
        });
    return;
  }
  if (cmd == "imprint") {
    if (toks.size() >= 2) settings_.imprint_fuzzy = toks[1].toDouble();
    if (toks.size() >= 3) settings_.overlaps = toks[2].toStdString();
    sync_widgets_from_settings();
    const double fuzzy = settings_.imprint_fuzzy; const std::string policy = settings_.overlaps;
    on_step_started(pipeline_state_, StepId::Imprint); refresh_pipeline_cards();
    auto timer = std::make_shared<QElapsedTimer>(); timer->start();
    run_async_task("Imprinting & merging...",
        [this, fuzzy, policy](ProgressSink sink, CancelToken cancel) -> Status { return project_.imprint(fuzzy, policy, sink, cancel); },
        [this, trimmed, from_console, timer](bool ok, const QString& err) {
          const double secs = static_cast<double>(timer->elapsed()) / 1000.0;
          on_step_finished(pipeline_state_, StepId::Imprint, ok, secs, ok ? std::to_string(snapshot_.surfaces.size()) + " surfaces merged" : err.toStdString());
          if (!ok) command_dock_->log_error("Imprint failed: " + err);
          else { mark_dirty(); refresh_volume_tree(); command_dock_->log_info(QString("Imprint & merge complete (%1 surfaces).").arg(snapshot_.surfaces.size())); }
          if (!from_console) command_dock_->echo_command(trimmed, ok);
        }, true, true);
    return;
  }
  if (cmd == "meshsize") {
    if (toks.size() >= 2 && toks[1].toLower() == "clear") {
      project_.clear_mesh_size_overrides();
      on_settings_changed(pipeline_state_, StepId::Facet);
      mark_dirty(); refresh_snapshot(); refresh_fem_views();
      finish_sync(true, "Cleared all local mesh size overrides.");
      return;
    }
    if (toks.size() >= 5 && (toks[1].toLower() == "vol" || toks[1].toLower() == "surf" || toks[1].toLower() == "curve")) {
      const std::uint32_t id = toks[2].toUInt();
      const double mn = toks[3].toDouble(), mx = toks[4].toDouble();
      if (toks[1].toLower() == "vol") project_.set_volume_mesh_size(id, mn, mx);
      else if (toks[1].toLower() == "surf") project_.set_surface_mesh_size(id, mn, mx);
      else project_.set_curve_mesh_size(id, mn, mx);
      on_settings_changed(pipeline_state_, StepId::Facet);
      mark_dirty(); refresh_snapshot(); refresh_fem_views();
      finish_sync(true, QString("Set local mesh size on %1 #%2 (min=%3, max=%4).")
                            .arg(toks[1]).arg(id).arg(mn).arg(mx));
      return;
    }
    if (toks.size() >= 3) {
      settings_.min_size = toks[1].toDouble(); settings_.max_size = toks[2].toDouble();
      sync_widgets_from_settings(); on_settings_changed(pipeline_state_, StepId::Facet);
      refresh_pipeline_cards(); mark_dirty();
      finish_sync(true, QString("Set global mesh size (min=%1, max=%2).")
                            .arg(settings_.min_size).arg(settings_.max_size));
      return;
    }
    finish_sync(false, "Usage: meshsize <min> <max> | meshsize vol|surf <id> <min> <max> | meshsize clear");
    return;
  }
  if (cmd == "mesher") {
    const QString m = (toks.size() >= 2) ? toks[1].toLower() : "";
    if (m != "occt" && m != "gmsh") { finish_sync(false, "Usage: mesher <occt|gmsh>"); return; }
    settings_.mesher = m.toStdString();
    if (m != "gmsh") settings_.volume_tets = false;
    sync_widgets_from_settings(); on_settings_changed(pipeline_state_, StepId::Facet);
    refresh_pipeline_cards(); mark_dirty(); finish_sync(true, "Mesher backend set to '" + m + "'."); return;
  }
  if (cmd == "gmshalgo") {
    const int a2 = (toks.size() >= 2) ? toks[1].toInt() : 0;
    if (a2 <= 0) { finish_sync(false, "Usage: gmshalgo <2d_id> [3d_id]"); return; }
    settings_.gmsh_algo_2d = a2;
    if (toks.size() >= 3 && toks[2].toInt() > 0) settings_.gmsh_algo_3d = toks[2].toInt();
    sync_widgets_from_settings(); on_settings_changed(pipeline_state_, StepId::Facet);
    refresh_pipeline_cards(); mark_dirty();
    finish_sync(true, QString("Gmsh algorithms: 2D=%1, 3D=%2.").arg(settings_.gmsh_algo_2d).arg(settings_.gmsh_algo_3d));
    return;
  }
  if (cmd == "gmshthreads") {
    const int threads = (toks.size() >= 2) ? toks[1].toInt() : 0;
    if (threads < 1 || threads > 64) { finish_sync(false, "Usage: gmshthreads <1..64>"); return; }
    settings_.gmsh_threads = threads;
    sync_widgets_from_settings(); on_settings_changed(pipeline_state_, StepId::Facet);
    refresh_pipeline_cards(); mark_dirty();
    finish_sync(true, QString("Gmsh threads set to %1.").arg(threads));
    return;
  }
  if (cmd == "volumemesh") {
    const QString v = (toks.size() >= 2) ? toks[1].toLower() : "";
    if (v != "on" && v != "off") { finish_sync(false, "Usage: volumemesh <on|off>"); return; }
    settings_.volume_tets = (v == "on");
    if (settings_.volume_tets) settings_.mesher = "gmsh";
    sync_widgets_from_settings(); on_settings_changed(pipeline_state_, StepId::Facet);
    refresh_pipeline_cards(); mark_dirty(); finish_sync(true, "3D volume tet mesh: " + v + "."); return;
  }
  if (cmd == "facet") {
    const bool is_prev = next_facet_is_preview_; next_facet_is_preview_ = false;
    if (toks.size() >= 2) settings_.deflection = toks[1].toDouble();
    if (toks.size() >= 3) settings_.angular_deg = toks[2].toDouble();
    if (toks.size() >= 4) settings_.min_size = toks[3].toDouble();
    if (toks.size() >= 5) settings_.max_size = toks[4].toDouble();
    if (toks.size() >= 6) settings_.mesher = (toks[5].toLower() == "gmsh") ? "gmsh" : "occt";
    if (toks.size() >= 7) { settings_.volume_tets = (toks[6].toLower() == "tet"); if (settings_.volume_tets) settings_.mesher = "gmsh"; }
    if (toks.size() >= 8) {
      const int threads = toks[7].toInt();
      if (threads < 1 || threads > 64) { finish_sync(false, "Gmsh thread count must be in [1, 64]."); return; }
      settings_.gmsh_threads = threads;
    }
    sync_widgets_from_settings();
    const double defl = is_prev ? 0.0 : settings_.deflection;
    const double ang = is_prev ? std::max(settings_.angular_deg, 15.0) : settings_.angular_deg;
    const double mn = is_prev ? 0.0 : settings_.min_size, mx = is_prev ? 0.0 : settings_.max_size;
    const std::string backend = is_prev ? "occt" : settings_.mesher;
    const bool do_tets = is_prev ? false : settings_.volume_tets;
    const int a2d = settings_.gmsh_algo_2d, a3d = settings_.gmsh_algo_3d, threads = settings_.gmsh_threads;
    on_step_started(pipeline_state_, StepId::Facet); refresh_pipeline_cards();
    auto timer = std::make_shared<QElapsedTimer>(); timer->start();
    run_async_task(
        is_prev ? "Generating 3D preview mesh..." : QString("Faceting (%1)...").arg(QString::fromStdString(backend)),
        [this, defl, ang, mn, mx, backend, do_tets, a2d, a3d, threads](ProgressSink sink, CancelToken cancel) -> Status {
          return project_.facet(defl, ang, sink, cancel, mn, mx, backend, do_tets, a2d, a3d, threads);
        },
        [this, trimmed, from_console, is_prev, timer](bool ok, const QString& err) {
          const double secs = static_cast<double>(timer->elapsed()) / 1000.0;
          if (!ok) {
            on_step_finished(pipeline_state_, StepId::Facet, false, secs, err.toStdString());
            command_dock_->log_error("Facet failed: " + err);
            if (!from_console) command_dock_->echo_command(trimmed, false);
            return;
          }
          on_step_finished(pipeline_state_, StepId::Facet, true, secs,
                           std::to_string(snapshot_.triangle_count) + (is_prev ? " tris (preview)" : " triangles"), false, is_prev);
          mark_dirty(); refresh_viewport(is_prev);
          command_dock_->log_info(QString("Faceting complete (%1 triangles).").arg(snapshot_.triangle_count));
          if (!from_console) command_dock_->echo_command(trimmed, true);
        }, true, true);
    return;
  }
  if (cmd == "verify") {
    if (toks.size() >= 2) { settings_.ray_samples = static_cast<std::size_t>(toks[1].toULongLong()); sync_widgets_from_settings(); }
    const std::size_t rays = settings_.ray_samples;
    on_step_started(pipeline_state_, StepId::Verify); refresh_pipeline_cards();
    auto timer = std::make_shared<QElapsedTimer>(); timer->start();
    auto summary_holder = std::make_shared<api::VerifySummary>();
    run_async_task(
        "Verifying DAGMC model...",
        [this, rays, summary_holder](ProgressSink, CancelToken) -> Status {
          auto res = project_.verify(rays, 500, /*require_materials=*/false);
          if (res.is_err()) return Status::err(res.error().code, res.error().message, res.error().entity_id);
          *summary_holder = std::move(res.value());
          return Status::ok();
        },
        [this, trimmed, from_console, summary_holder, timer](bool ok, const QString& err) {
          const double secs = static_cast<double>(timer->elapsed()) / 1000.0;
          if (!ok) {
            on_step_finished(pipeline_state_, StepId::Verify, false, secs, err.toStdString());
            command_dock_->log_error("Verify failed: " + err);
            if (!from_console) command_dock_->echo_command(trimmed, false);
            return;
          }
          int errs = 0, warns = 0; issue_entities_.clear();
          for (const auto& d : summary_holder->issues) {
            if (d.entity_id != 0) issue_entities_.insert(d.entity_id);
            if (d.severity == "error") ++errs; else ++warns;
          }
          problem_errors_ = errs; problem_warnings_ = warns;
          watertight_state_ = summary_holder->watertight ? 1 : 0;
          on_step_finished(pipeline_state_, StepId::Verify, true, secs,
                           summary_holder->watertight ? "Watertight: YES" : "Issues found", !summary_holder->watertight);
          if (!summary_holder->watertight || summary_holder->total_faceted_overlaps > 0) {
            viewport_->set_color_by(ColorByMode::Status);
          }
          update_status_badges(); refresh_volume_tree(); refresh_viewport(false);
          command_dock_->set_verify_summary(*summary_holder, snapshot_.volumes);
          command_dock_->log_info(QString::fromStdString(summary_holder->text_report));
          if (cmd_dock_) cmd_dock_->show();
          if (toast_) toast_->show_message(summary_holder->watertight ? "Verification passed: Watertight" : "Verification found issues — check Diagnostics", !summary_holder->watertight);
          if (!from_console) command_dock_->echo_command(trimmed, true);
        });
    return;
  }
  if (cmd == "verify_openmc") {
    const std::size_t parts = (toks.size() >= 2) ? static_cast<std::size_t>(toks[1].toULongLong()) : 10000ULL;
    const std::size_t vsamp = (toks.size() >= 3) ? static_cast<std::size_t>(toks[2].toULongLong()) : 50000ULL;
    const QString py_hint = (toks.size() >= 4) ? toks[3] : QString();
    run_openmc_verify_cmd(parts, vsamp, py_hint, trimmed, from_console);
    return;
  }
  if (cmd == "export" || cmd == "exportmesh") {
    if (toks.size() < 2) { finish_sync(false, "Usage: export <path.h5m> [--vtk v] [--msh m] [--tet-h5m t]"); return; }
    QString h5m_p, vtk_p, msh_p, tet_p;
    if (cmd == "exportmesh") {
      if (toks[1].endsWith(".vtk", Qt::CaseInsensitive)) vtk_p = toks[1];
      else if (toks[1].endsWith(".h5m", Qt::CaseInsensitive)) tet_p = toks[1];
      else msh_p = toks[1];
    } else {
      h5m_p = toks[1];
      for (int i = 2; i < toks.size(); ++i) {
        if (toks[i] == "--vtk" && i + 1 < toks.size()) vtk_p = toks[++i];
        else if (toks[i] == "--msh" && i + 1 < toks.size()) msh_p = toks[++i];
        else if (toks[i] == "--tet-h5m" && i + 1 < toks.size()) tet_p = toks[++i];
      }
    }
    const QString primary = !h5m_p.isEmpty() ? h5m_p : (!msh_p.isEmpty() ? msh_p : (!tet_p.isEmpty() ? tet_p : vtk_p));
    on_step_started(pipeline_state_, StepId::Export); refresh_pipeline_cards();
    auto timer = std::make_shared<QElapsedTimer>(); timer->start();
    run_async_task("Exporting " + primary + "...",
        [this, h = h5m_p.toStdString(), v = vtk_p.toStdString(), m = msh_p.toStdString(), t = tet_p.toStdString()](ProgressSink, CancelToken) -> Status {
          return project_.export_dagmc(h, v, "", m, t);
        },
        [this, trimmed, from_console, primary, timer](bool ok, const QString& err) {
          on_step_finished(pipeline_state_, StepId::Export, ok, static_cast<double>(timer->elapsed()) / 1000.0, ok ? primary.toStdString() : err.toStdString());
          if (!ok) command_dock_->log_error("Export failed: " + err);
          else { command_dock_->log_info("Exported: " + primary); if (toast_) toast_->show_message("Exported " + primary, false); show_status_text("Exported " + primary); }
          if (!from_console) command_dock_->echo_command(trimmed, ok);
        });
    return;
  }
  if (cmd == "run_all") { enqueue_commands({"heal", "imprint", "facet", "verify"}); return; }
  finish_sync(false, "Unknown command: '" + cmd + "'. Type 'help' for available commands.");
}

}  // namespace meshx::gui
