// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/project_tree_model.hpp"

#include <QComboBox>
#include <QFont>
#include <QPainter>
#include <QPixmap>

#include <cstdint>
#include <functional>

#include "meshx/gui/design_tokens.hpp"

namespace meshx::gui {
namespace {

constexpr std::uintptr_t kTopLevelTag = ~static_cast<std::uintptr_t>(0);

QIcon swatch_icon_for(const std::string& mat,
                      const std::map<std::string, QColor>& custom) {
  constexpr qreal kDpr = 2.0;
  QPixmap pm(static_cast<int>(12 * kDpr), static_cast<int>(12 * kDpr));
  pm.setDevicePixelRatio(kDpr);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing, true);
  const Tokens& tok = active_tokens();
  if (mat.empty()) {
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(tok.border_strong), 1.2));
    p.drawRoundedRect(QRectF(2.0, 2.0, 8.0, 8.0), 2.5, 2.5);
  } else {
    QColor c = material_swatch_color(std::hash<std::string>{}(mat));
    if (auto it = custom.find(mat); it != custom.end()) c = it->second;
    p.setBrush(c);
    p.setPen(QPen(c.darker(125), 0.9));
    p.drawRoundedRect(QRectF(1.5, 1.5, 9.0, 9.0), 2.8, 2.8);
  }
  return QIcon(pm);
}

}  // namespace

ProjectTreeModel::ProjectTreeModel(QObject* parent) : QAbstractItemModel(parent) {
  set_snapshot(ProjectSnapshot{}, {});
}

void ProjectTreeModel::set_snapshot(const ProjectSnapshot& snap,
                                    const std::set<std::uint32_t>& hidden_vols,
                                    const std::set<std::uint32_t>& issue_ids,
                                    const std::map<std::string, QColor>& mat_colors) {
  beginResetModel();
  hidden_ = hidden_vols;
  issues_ = issue_ids;
  if (!mat_colors.empty()) mat_colors_ = mat_colors;

  rows_.clear();
  rows_.reserve(snap.volumes.size());
  std::map<std::uint32_t, std::size_t> vol_to_idx;
  QSet<QString> mats_set = {"steel", "water", "uo2", "zircaloy", "graphite",
                            "copper", "tungsten", "vacuum", "graveyard"};
  for (const auto& [m, _] : mat_colors_) mats_set.insert(QString::fromStdString(m));

  for (const auto& v : snap.volumes) {
    vol_to_idx[v.id] = rows_.size();
    rows_.push_back(VolRow{v, {}});
    if (!v.material.empty()) mats_set.insert(QString::fromStdString(v.material));
  }
  for (const auto& s : snap.surfaces) {
    const bool shared = (s.fwd_vol != 0 && s.rev_vol != 0);
    if (auto it = vol_to_idx.find(s.fwd_vol); it != vol_to_idx.end()) {
      rows_[it->second].surfaces.push_back(SurfRow{s, shared});
    }
    if (s.rev_vol != s.fwd_vol) {
      if (auto it = vol_to_idx.find(s.rev_vol); it != vol_to_idx.end()) {
        rows_[it->second].surfaces.push_back(SurfRow{s, shared});
      }
    }
  }
  known_materials_ = mats_set.values();
  known_materials_.sort(Qt::CaseInsensitive);
  endResetModel();
}

void ProjectTreeModel::set_hidden_volumes(const std::set<std::uint32_t>& hidden_vols) {
  if (hidden_ == hidden_vols) return;
  hidden_ = hidden_vols;
  if (!rows_.empty()) {
    emit dataChanged(index(0, 0), index(static_cast<int>(rows_.size()) - 1, 0),
                     {Qt::CheckStateRole, IsHiddenRole});
  }
}

void ProjectTreeModel::set_material_colors(const std::map<std::string, QColor>& mat_colors) {
  mat_colors_ = mat_colors;
  if (!rows_.empty()) {
    emit dataChanged(index(0, 2), index(static_cast<int>(rows_.size()) - 1, 2),
                     {Qt::DecorationRole});
  }
}

QModelIndex ProjectTreeModel::index_for_volume(std::uint32_t vol_id) const {
  for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
    if (rows_[static_cast<std::size_t>(i)].summary.id == vol_id) return index(i, 0);
  }
  return {};
}

QModelIndex ProjectTreeModel::index_for_surface(std::uint32_t surf_id) const {
  for (int vi = 0; vi < static_cast<int>(rows_.size()); ++vi) {
    const auto& surfs = rows_[static_cast<std::size_t>(vi)].surfaces;
    for (int si = 0; si < static_cast<int>(surfs.size()); ++si) {
      if (surfs[static_cast<std::size_t>(si)].summary.id == surf_id) {
        return index(si, 0, index(vi, 0));
      }
    }
  }
  return {};
}

QModelIndex ProjectTreeModel::index(int row, int column, const QModelIndex& parent) const {
  if (row < 0 || column < 0 || column >= 3) return {};
  if (!parent.isValid()) {
    if (static_cast<std::size_t>(row) >= rows_.size()) return {};
    return createIndex(row, column, kTopLevelTag);
  }
  if (parent.internalId() == kTopLevelTag) {
    const std::size_t vi = static_cast<std::size_t>(parent.row());
    if (vi < rows_.size() && static_cast<std::size_t>(row) < rows_[vi].surfaces.size()) {
      return createIndex(row, column, static_cast<std::uintptr_t>(vi));
    }
  }
  return {};
}

QModelIndex ProjectTreeModel::parent(const QModelIndex& child) const {
  if (!child.isValid() || child.internalId() == kTopLevelTag) return {};
  const std::size_t vi = static_cast<std::size_t>(child.internalId());
  if (vi >= rows_.size()) return {};
  return createIndex(static_cast<int>(vi), 0, kTopLevelTag);
}

int ProjectTreeModel::rowCount(const QModelIndex& parent) const {
  if (!parent.isValid()) return static_cast<int>(rows_.size());
  if (parent.column() == 0 && parent.internalId() == kTopLevelTag) {
    const std::size_t vi = static_cast<std::size_t>(parent.row());
    if (vi < rows_.size()) return static_cast<int>(rows_[vi].surfaces.size());
  }
  return 0;
}

int ProjectTreeModel::columnCount(const QModelIndex&) const { return 3; }

QVariant ProjectTreeModel::headerData(int section, Qt::Orientation orientation, int role) const {
  if (orientation != Qt::Horizontal) return {};
  if (role == Qt::TextAlignmentRole) {
    return (section == 1) ? static_cast<int>(Qt::AlignCenter)
                          : static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter);
  }
  if (role != Qt::DisplayRole) return {};
  static const char* kHeaders[3] = {"Name", "ID", "Material / BC"};
  return (section >= 0 && section < 3) ? QString::fromLatin1(kHeaders[section]) : QVariant{};
}

QVariant ProjectTreeModel::data(const QModelIndex& idx, int role) const {
  if (!idx.isValid()) return {};
  const Tokens& tok = active_tokens();
  const bool is_vol = (idx.internalId() == kTopLevelTag);
  if (is_vol) {
    const auto& v = rows_[static_cast<std::size_t>(idx.row())].summary;
    const bool is_hidden = (hidden_.count(v.id) != 0);
    const bool has_issue = (issues_.count(v.id) != 0);
    if (role == KindRole) return static_cast<int>(TreeItemKind::Volume);
    if (role == EntityIdRole) return v.id;
    if (role == MaterialOrBcRole) return QString::fromStdString(v.material);
    if (role == HasIssueRole) return has_issue;
    if (role == IsHiddenRole) return is_hidden;
    if (role == Qt::TextAlignmentRole && idx.column() == 1) {
      return static_cast<int>(Qt::AlignCenter);
    }
    if (role == Qt::CheckStateRole && idx.column() == 0) {
      return is_hidden ? Qt::Unchecked : Qt::Checked;
    }
    if (role == Qt::DecorationRole && idx.column() == 2) {
      return swatch_icon_for(v.material, mat_colors_);
    }
    if (role == Qt::DisplayRole || role == Qt::EditRole) {
      if (idx.column() == 0) return QString::fromStdString(v.name);
      if (idx.column() == 1) return QString::number(v.id);
      if (idx.column() == 2) {
        return v.material.empty() ? QString("<unassigned>") : QString::fromStdString(v.material);
      }
    }
    if (role == Qt::FontRole && idx.column() == 2 && v.material.empty()) {
      QFont f;
      f.setItalic(true);
      return f;
    }
    if (role == Qt::ForegroundRole) {
      if (idx.column() == 0) {
        if (has_issue) return QColor(tok.status_error);
        if (is_hidden) return QColor(tok.text_muted);
      } else if (idx.column() == 1) {
        return QColor(tok.text_muted);
      } else if (idx.column() == 2 && v.material.empty()) {
        return QColor(tok.text_muted);
      }
    }
    return {};
  }

  const std::size_t vi = static_cast<std::size_t>(idx.internalId());
  const auto& sr = rows_[vi].surfaces[static_cast<std::size_t>(idx.row())];
  const auto& s = sr.summary;
  if (role == KindRole) return static_cast<int>(TreeItemKind::Surface);
  if (role == EntityIdRole) return s.id;
  if (role == MaterialOrBcRole) return QString::fromStdString(s.bc);
  if (role == HasIssueRole) return (issues_.count(s.id) != 0);
  if (role == IsHiddenRole) return false;
  if (role == Qt::TextAlignmentRole && idx.column() == 1) {
    return static_cast<int>(Qt::AlignCenter);
  }
  if (role == Qt::DisplayRole || role == Qt::EditRole) {
    if (idx.column() == 0) {
      return sr.shared ? QString("Surface #%1 (shared)").arg(s.id)
                       : QString("Surface #%1").arg(s.id);
    }
    if (idx.column() == 1) return QString::number(s.id);
    if (idx.column() == 2) return s.bc.empty() ? QString("—") : QString::fromStdString(s.bc);
  }
  if (role == Qt::ForegroundRole && (idx.column() == 1 || (idx.column() == 2 && s.bc.empty()))) {
    return QColor(tok.text_muted);
  }
  return {};
}

Qt::ItemFlags ProjectTreeModel::flags(const QModelIndex& idx) const {
  if (!idx.isValid()) return Qt::NoItemFlags;
  Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
  if (idx.internalId() == kTopLevelTag && idx.column() == 0) f |= Qt::ItemIsUserCheckable;
  if (idx.column() == 2) f |= Qt::ItemIsEditable;
  return f;
}

bool ProjectTreeModel::setData(const QModelIndex& idx, const QVariant& value, int role) {
  if (!idx.isValid()) return false;
  const bool is_vol = (idx.internalId() == kTopLevelTag);
  if (is_vol && idx.column() == 0 && role == Qt::CheckStateRole) {
    const std::uint32_t vid = rows_[static_cast<std::size_t>(idx.row())].summary.id;
    const bool visible = (value.toInt() == Qt::Checked);
    if (visible) hidden_.erase(vid);
    else hidden_.insert(vid);
    emit dataChanged(idx, idx, {Qt::CheckStateRole, IsHiddenRole});
    emit volume_visibility_toggled(vid, visible);
    return true;
  }
  if (idx.column() == 2 && role == Qt::EditRole) {
    const QString text = value.toString().trimmed();
    if (is_vol) {
      if (text.toUtf8().size() > 27 || text == "<unassigned>") return false;
      auto& v = rows_[static_cast<std::size_t>(idx.row())].summary;
      v.material = text.toStdString();
      emit dataChanged(idx, idx);
      emit volume_material_edited(v.id, text);
      return true;
    } else {
      const std::size_t vi = static_cast<std::size_t>(idx.internalId());
      auto& s = rows_[vi].surfaces[static_cast<std::size_t>(idx.row())].summary;
      s.bc = (text == "none") ? "" : text.toStdString();
      emit dataChanged(idx, idx);
      emit surface_bc_edited(s.id, QString::fromStdString(s.bc));
      return true;
    }
  }
  return false;
}

ProjectTreeFilterProxy::ProjectTreeFilterProxy(QObject* parent)
    : QSortFilterProxyModel(parent) {}

void ProjectTreeFilterProxy::set_search_text(const QString& text) {
  search_text_ = text.trimmed();
  invalidateFilter();
}

void ProjectTreeFilterProxy::set_pill_mode(int mode) {
  pill_mode_ = mode;
  invalidateFilter();
}

bool ProjectTreeFilterProxy::filterAcceptsRow(int source_row,
                                              const QModelIndex& source_parent) const {
  if (source_parent.isValid()) return true;  // Always accept surface children of accepted volumes
  const QModelIndex idx0 = sourceModel()->index(source_row, 0, source_parent);
  const QModelIndex idx1 = sourceModel()->index(source_row, 1, source_parent);
  const QModelIndex idx2 = sourceModel()->index(source_row, 2, source_parent);

  const QString name = sourceModel()->data(idx0, Qt::DisplayRole).toString();
  const QString mat = sourceModel()->data(idx0, MaterialOrBcRole).toString();
  const QString id_str = sourceModel()->data(idx1, Qt::DisplayRole).toString();

  if (!search_text_.isEmpty()) {
    const bool match = name.contains(search_text_, Qt::CaseInsensitive) ||
                       mat.contains(search_text_, Qt::CaseInsensitive) ||
                       id_str.contains(search_text_, Qt::CaseInsensitive) ||
                       sourceModel()->data(idx2, Qt::DisplayRole)
                           .toString()
                           .contains(search_text_, Qt::CaseInsensitive);
    if (!match) return false;
  }
  if (pill_mode_ == 1) return mat.trimmed().isEmpty();
  if (pill_mode_ == 2) {
    return sourceModel()->data(idx0, HasIssueRole).toBool() || mat.trimmed().isEmpty();
  }
  if (pill_mode_ == 3) return sourceModel()->data(idx0, IsHiddenRole).toBool();
  return true;
}

MaterialComboDelegate::MaterialComboDelegate(const ProjectTreeModel* source_model,
                                             QObject* parent)
    : QStyledItemDelegate(parent), source_model_(source_model) {}

QWidget* MaterialComboDelegate::createEditor(QWidget* parent,
                                             const QStyleOptionViewItem&,
                                             const QModelIndex& index) const {
  auto* cb = new QComboBox(parent);
  const int kind = index.data(KindRole).toInt();
  if (kind == static_cast<int>(TreeItemKind::Volume)) {
    cb->setEditable(true);
    if (source_model_) cb->addItems(source_model_->known_materials());
  } else {
    cb->setEditable(false);
    cb->addItems({"none", "reflecting", "vacuum", "white"});
  }
  return cb;
}

void MaterialComboDelegate::setEditorData(QWidget* editor,
                                          const QModelIndex& index) const {
  auto* cb = qobject_cast<QComboBox*>(editor);
  if (!cb) return;
  const QString cur = index.data(MaterialOrBcRole).toString();
  cb->setCurrentText(cur.isEmpty() ? "none" : cur);
}

void MaterialComboDelegate::setModelData(QWidget* editor,
                                         QAbstractItemModel* model,
                                         const QModelIndex& index) const {
  auto* cb = qobject_cast<QComboBox*>(editor);
  if (!cb) return;
  model->setData(index, cb->currentText().trimmed(), Qt::EditRole);
}

}  // namespace meshx::gui
