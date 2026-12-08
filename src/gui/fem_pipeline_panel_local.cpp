// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/fem_pipeline_panel.hpp"

#include <set>

#include <QRegularExpression>

namespace meshx::gui {
namespace {

std::vector<std::uint32_t> parse_id_list(const QString& text) {
  std::vector<std::uint32_t> ids;
  std::set<std::uint32_t> seen;
  const QStringList parts = text.split(QRegularExpression("[,;\\s]+"), Qt::SkipEmptyParts);
  for (const QString& p : parts) {
    bool ok = false;
    const std::uint32_t v = p.toUInt(&ok);
    if (ok && v > 0 && seen.insert(v).second) ids.push_back(v);
  }
  return ids;
}

QString format_id_list(const std::set<std::uint32_t>& ids) {
  QStringList parts;
  for (std::uint32_t id : ids) parts.push_back(QString::number(id));
  return parts.join(", ");
}

}  // namespace

FemPipelinePanel::LocalTargetInput FemPipelinePanel::local_target_input() const {
  LocalTargetInput in;
  if (local_kind_cb_) in.kind = local_kind_cb_->currentText();
  if (local_ids_ed_) in.ids = parse_id_list(local_ids_ed_->text());
  if (local_min_size_sb_) in.min_size = local_min_size_sb_->value();
  if (local_max_size_sb_) in.max_size = local_max_size_sb_->value();
  if (local_max_elems_sb_) in.max_elements = static_cast<std::size_t>(local_max_elems_sb_->value());
  return in;
}

void FemPipelinePanel::set_local_selection(const std::set<std::uint32_t>& vol_ids,
                                           const std::set<std::uint32_t>& surf_ids,
                                           const ProjectSnapshot& snap) {
  if (!local_kind_cb_ || !local_ids_ed_) return;
  const bool use_surfs = !surf_ids.empty();
  const auto& ids = use_surfs ? surf_ids : vol_ids;
  if (ids.empty()) return;
  local_kind_cb_->setCurrentText(use_surfs ? "Surface" : "Volume");
  local_ids_ed_->setText(format_id_list(ids));
  if (ids.size() == 1) {
    const std::uint32_t eid = *ids.begin();
    const auto& sz_map = use_surfs ? snap.surf_mesh_sizes : snap.vol_mesh_sizes;
    const auto& cap_map = use_surfs ? snap.surf_max_elements : snap.vol_max_elements;
    if (auto it = sz_map.find(eid); it != sz_map.end()) {
      local_min_size_sb_->setValue(it->second.min_size);
      local_max_size_sb_->setValue(it->second.max_size);
    }
    auto cit = cap_map.find(eid);
    local_max_elems_sb_->setValue(cit != cap_map.end() ? static_cast<int>(cit->second) : 0);
  }
  refresh_local_element_count();
}

void FemPipelinePanel::refresh_local_element_count() {
  if (!local_cur_elems_lbl_ || !local_kind_cb_ || !local_ids_ed_) return;
  const auto ids = parse_id_list(local_ids_ed_->text());
  if (ids.empty()) {
    local_cur_elems_lbl_->setText("—");
    return;
  }
  const bool is_surf = (local_kind_cb_->currentText() == "Surface");
  if (is_surf) {
    std::size_t tris = 0;
    for (std::uint32_t id : ids) {
      if (auto it = surf_tri_counts_.find(id); it != surf_tri_counts_.end()) tris += it->second;
    }
    local_cur_elems_lbl_->setText(
        ids.size() > 1
            ? QString("%L1 tris (%2 surfs)").arg(static_cast<qulonglong>(tris)).arg(ids.size())
            : QString("%L1 tris").arg(static_cast<qulonglong>(tris)));
    return;
  }

  std::size_t tets = 0;
  std::size_t tris = 0;
  for (std::uint32_t id : ids) {
    if (auto it = vol_tet_counts_.find(id); it != vol_tet_counts_.end()) tets += it->second;
    if (auto it = vol_tri_counts_.find(id); it != vol_tri_counts_.end()) tris += it->second;
  }
  if (tets == 0 && tris > 0) {
    local_cur_elems_lbl_->setText(
        ids.size() > 1
            ? QString("%L1 tris (%2 vols)").arg(static_cast<qulonglong>(tris)).arg(ids.size())
            : QString("%L1 tris").arg(static_cast<qulonglong>(tris)));
  } else {
    local_cur_elems_lbl_->setText(
        ids.size() > 1
            ? QString("%L1 tets (%2 vols)").arg(static_cast<qulonglong>(tets)).arg(ids.size())
            : QString("%L1 tets").arg(static_cast<qulonglong>(tets)));
  }
}

void FemPipelinePanel::update_local_status(const ProjectSnapshot& snap) {
  vol_tet_counts_ = snap.vol_tet_counts;
  surf_tri_counts_ = snap.surf_tri_counts;
  vol_tri_counts_.clear();
  for (const auto& s : snap.surfaces) {
    auto it = snap.surf_tri_counts.find(s.id);
    if (it == snap.surf_tri_counts.end()) continue;
    if (s.fwd_vol != 0) vol_tri_counts_[s.fwd_vol] += it->second;
    if (s.rev_vol != 0 && s.rev_vol != s.fwd_vol) vol_tri_counts_[s.rev_vol] += it->second;
  }
  refresh_local_element_count();
  if (region_widget_) region_widget_->refresh_regions(snap);

  if (!local_status_lbl_) return;
  const std::size_t n_cfg = snap.vol_mesh_sizes.size() + snap.surf_mesh_sizes.size();
  const std::size_t n_pend = snap.pending_local_vols.size() + snap.pending_local_surfs.size() +
                             snap.pending_local_regions.size();
  if (n_cfg == 0 && n_pend == 0) {
    local_status_lbl_->setText("Select Volume/Surface or enter IDs.");
    return;
  }
  QStringList pend_parts;
  for (std::uint32_t v : snap.pending_local_vols) pend_parts << QString("V%1").arg(v);
  for (std::uint32_t s : snap.pending_local_surfs) pend_parts << QString("S%1").arg(s);
  local_status_lbl_->setText(
      n_pend > 0
          ? QString("Pending: %1 (Configured: %2)").arg(pend_parts.join(", ")).arg(n_cfg)
          : QString("Configured: %1 | All up to date").arg(n_cfg));
}

void FemPipelinePanel::refresh_icons(const QColor& color) {
  if (region_widget_) region_widget_->refresh_icons(color);
}

}  // namespace meshx::gui
