// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/main_window.hpp"

#include "meshx/gui/command_dock.hpp"
#include "meshx/gui/fem_pipeline_panel.hpp"

namespace meshx::gui {

bool MainWindow::try_execute_fem_command(const QString& cmd,
                                         const QStringList& toks,
                                         const QString& raw_cmd,
                                         bool from_console) {
  auto echo = [&](bool ok) {
    if (!from_console) command_dock_->echo_command(raw_cmd, ok);
  };

  if (cmd == "fem_mesh") {
    echo(project_.has_geometry());
    on_fem_mesh();
    return true;
  }
  if (cmd == "fem_refine") {
    echo(project_.has_geometry());
    on_fem_auto_refine();
    return true;
  }
  if (cmd == "fem_verify") {
    echo(project_.has_facets());
    on_fem_verify();
    return true;
  }
  if (cmd == "fem_local_refine") {
    if (!project_.has_geometry()) {
      command_dock_->log_error("Import CAD geometry first.");
      echo(false);
      return true;
    }
    std::vector<std::uint32_t> target_vols;
    for (int i = 1; i < toks.size(); ++i) {
      bool ok_id = false;
      const std::uint32_t id = toks[i].toUInt(&ok_id);
      if (ok_id && id > 0) target_vols.push_back(id);
    }
    if (target_vols.empty()) {
      echo(true);
      on_fem_local_refine();
      return true;
    }
    const api::FemAutoRefineSpec spec =
        fem_pipeline_ ? fem_pipeline_->current_refine_spec() : api::FemAutoRefineSpec{};
    run_async_task("Local auto-refining FEM target...",
        [this, spec, target_vols](ProgressSink p, CancelToken c) {
          return project_.local_auto_refine_fem(spec, target_vols, {}, std::move(p), std::move(c));
        },
        [this, raw_cmd, from_console](bool ok, const QString& err) {
          if (!ok) {
            command_dock_->log_error("Local auto-refine failed: " + err);
            if (!from_console) command_dock_->echo_command(raw_cmd, false);
            return;
          }
          mark_dirty();
          refresh_snapshot();
          refresh_volume_tree();
          refresh_viewport(false);
          command_dock_->log_info(
              QString("FEM local auto-refine completed (%1 tets).").arg(snapshot_.tet_count));
          if (!from_console) command_dock_->echo_command(raw_cmd, true);
          on_fem_verify();
        },
        true, true);
    return true;
  }
  return false;
}

}  // namespace meshx::gui
