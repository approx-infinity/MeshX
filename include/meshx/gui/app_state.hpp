// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QObject>

#include <cstdint>
#include <set>

namespace meshx::gui {

enum class WorkbenchMode {
  Dagmc = 0,
  Fem = 1,
};

// Single source of truth for selection, hover, and visibility (GUI-2.1 / I6, A8).
struct SelectionState {
  std::set<std::uint32_t> volumes;
  std::set<std::uint32_t> surfaces;
  std::set<std::uint32_t> edges;
  std::uint32_t hovered_volume = 0;
  std::set<std::uint32_t> hidden;
};

class AppState : public QObject {
  Q_OBJECT
 public:
  explicit AppState(QObject* parent = nullptr) : QObject(parent) {}

  const SelectionState& selection() const { return sel_; }

  void select_volumes(const std::set<std::uint32_t>& vols) {
    if (sel_.volumes == vols && sel_.surfaces.empty() && sel_.edges.empty()) return;
    sel_.volumes = vols;
    sel_.surfaces.clear();
    sel_.edges.clear();
    emit selection_changed(sel_);
  }

  void select_surface(std::uint32_t surf_id) {
    std::set<std::uint32_t> next;
    if (surf_id != 0) next.insert(surf_id);
    if (sel_.surfaces == next && sel_.volumes.empty() && sel_.edges.empty()) return;
    sel_.surfaces = std::move(next);
    sel_.volumes.clear();
    sel_.edges.clear();
    emit selection_changed(sel_);
  }

  void select_edge(std::uint32_t edge_id) {
    std::set<std::uint32_t> next;
    if (edge_id != 0) next.insert(edge_id);
    if (sel_.edges == next && sel_.volumes.empty() && sel_.surfaces.empty()) return;
    sel_.edges = std::move(next);
    sel_.volumes.clear();
    sel_.surfaces.clear();
    emit selection_changed(sel_);
  }

  void clear_selection() {
    if (sel_.volumes.empty() && sel_.surfaces.empty() && sel_.edges.empty()) return;
    sel_.volumes.clear();
    sel_.surfaces.clear();
    sel_.edges.clear();
    emit selection_changed(sel_);
  }

  void set_hidden(const std::set<std::uint32_t>& hidden) {
    if (sel_.hidden == hidden) return;
    sel_.hidden = hidden;
    emit visibility_changed(sel_.hidden);
  }

  WorkbenchMode workbench() const { return workbench_; }

  void set_workbench(WorkbenchMode mode) {
    if (workbench_ == mode) return;
    workbench_ = mode;
    emit workbench_changed(workbench_);
  }

 signals:
  void selection_changed(const SelectionState& state);
  void visibility_changed(const std::set<std::uint32_t>& hidden_volumes);
  void workbench_changed(WorkbenchMode mode);

 private:
  SelectionState sel_;
  WorkbenchMode workbench_ = WorkbenchMode::Dagmc;
};

}  // namespace meshx::gui
