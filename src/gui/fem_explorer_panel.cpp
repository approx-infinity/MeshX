// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/fem_explorer_panel.hpp"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QSplitter>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <map>
#include <set>

#include "meshx/gui/design_tokens.hpp"
#include "meshx/gui/icons.hpp"

namespace meshx::gui {
namespace {

constexpr int kKindRole = Qt::UserRole;
constexpr int kIdRole = Qt::UserRole + 1;

}  // namespace

FemExplorerPanel::FemExplorerPanel(QWidget* parent) : QWidget(parent) {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(4, 4, 4, 4);
  root->setSpacing(4);

  // Top "Current View" bar (Blocks at top, no separate Volumes branch)
  auto* view_row = new QHBoxLayout();
  view_row->setSpacing(6);
  view_row->addWidget(new QLabel("Current View", this));
  view_mode_cb_ = new QComboBox(this);
  view_mode_cb_->addItems({"Full Tree", "Blocks", "Materials",
                           "Side Sets", "Node Sets", "Mesh Sizing"});
  connect(view_mode_cb_, &QComboBox::currentIndexChanged, this, [this] { apply_filter(); });
  view_row->addWidget(view_mode_cb_, 1);

  filter_ed_ = new QLineEdit(this);
  filter_ed_->setPlaceholderText("Filter Name or Id...");
  filter_ed_->setClearButtonEnabled(true);
  for (auto* tb : filter_ed_->findChildren<QToolButton*>()) {
    tb->setToolTip("Clear filter");
    tb->setAccessibleName("Clear filter");
  }
  connect(filter_ed_, &QLineEdit::textChanged, this, [this] { apply_filter(); });

  // 2-column (Name | Id) hierarchical FEM Model Tree
  model_tree_ = new QTreeWidget(this);
  model_tree_->setColumnCount(2);
  model_tree_->setHeaderLabels({"Name", "Id"});
  model_tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  model_tree_->setAlternatingRowColors(false);
  model_tree_->setRootIsDecorated(true);
  model_tree_->setUniformRowHeights(true);
  model_tree_->setContextMenuPolicy(Qt::CustomContextMenu);
  model_tree_->header()->setStretchLastSection(true);
  model_tree_->header()->setSectionResizeMode(0, QHeaderView::Interactive);
  model_tree_->header()->resizeSection(0, 175);

  connect(model_tree_, &QTreeWidget::itemSelectionChanged, this,
          &FemExplorerPanel::on_tree_selection_changed);
  connect(model_tree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* it, int col) {
    if (syncing_ || col != 0 || !it) return;
    if (it->data(0, kKindRole).toInt() != static_cast<int>(NodeKind::Volume)) return;
    const std::uint32_t vid = it->data(0, kIdRole).toUInt();
    emit volume_visibility_toggled(vid, it->checkState(0) == Qt::Checked);
  });
  connect(model_tree_, &QTreeWidget::customContextMenuRequested, this,
          &FemExplorerPanel::show_context_menu);

  // Compact bottom contextual editors
  editor_tabs_ = new QTabWidget(this);
  auto add_form_tab = [&](const char* title, auto*& out_w) -> QFormLayout* {
    out_w = new QWidget(editor_tabs_);
    auto* fl = new QFormLayout(out_w);
    fl->setContentsMargins(6, 6, 6, 6);
    fl->setSpacing(4);
    editor_tabs_->addTab(out_w, title);
    return fl;
  };

  QWidget *blk_w = nullptr, *set_w = nullptr, *fld_w = nullptr;
  auto* blk_form = add_form_tab("Block", blk_w);
  block_id_sb_ = new QSpinBox(blk_w);
  block_id_sb_->setRange(1, 999999);
  block_id_sb_->setValue(1);
  block_name_ed_ = new QLineEdit(blk_w);
  block_name_ed_->setPlaceholderText("e.g. fuel_block");
  auto* btn_apply_blk = new QPushButton("Assign Block to Selected Vol(s)", blk_w);
  connect(btn_apply_blk, &QPushButton::clicked, this, [this] {
    emit block_assign_requested(static_cast<std::uint32_t>(block_id_sb_->value()),
                                block_name_ed_->text().trimmed());
  });
  blk_form->addRow("Block ID:", block_id_sb_);
  blk_form->addRow("Name:", block_name_ed_);
  blk_form->addRow(btn_apply_blk);

  auto* set_form = add_form_tab("Sets", set_w);
  ss_name_ed_ = new QLineEdit(set_w);
  ss_name_ed_->setPlaceholderText("e.g. coolant_wall");
  auto* btn_row1 = new QHBoxLayout();
  auto* btn_ss_surf = new QPushButton("Sideset (Face)", set_w);
  auto* btn_ns_surf = new QPushButton("Nodeset (Face)", set_w);
  connect(btn_ss_surf, &QPushButton::clicked, this, [this] {
    emit sideset_from_surfaces_requested(ss_name_ed_->text().trimmed());
  });
  connect(btn_ns_surf, &QPushButton::clicked, this, [this] {
    emit nodeset_from_surfaces_requested(ss_name_ed_->text().trimmed());
  });
  btn_row1->addWidget(btn_ss_surf);
  btn_row1->addWidget(btn_ns_surf);

  auto* plane_row = new QHBoxLayout();
  plane_axis_cb_ = new QComboBox(set_w);
  plane_axis_cb_->addItems({"X =", "Y =", "Z ="});
  plane_off_sb_ = new QDoubleSpinBox(set_w);
  plane_off_sb_->setRange(-1e5, 1e5);
  plane_off_sb_->setDecimals(3);
  auto* btn_ss_plane = new QPushButton("By Plane", set_w);
  connect(btn_ss_plane, &QPushButton::clicked, this, [this] {
    emit sideset_from_plane_requested(plane_axis_cb_->currentIndex(), plane_off_sb_->value(),
                                      ss_name_ed_->text().trimmed());
  });
  plane_row->addWidget(plane_axis_cb_);
  plane_row->addWidget(plane_off_sb_, 1);
  plane_row->addWidget(btn_ss_plane);

  auto* btn_clear_sets = new QPushButton("Clear Sets", set_w);
  connect(btn_clear_sets, &QPushButton::clicked, this, &FemExplorerPanel::clear_fem_sets_requested);
  set_form->addRow("Name:", ss_name_ed_);
  set_form->addRow(btn_row1);
  set_form->addRow("Plane:", plane_row);
  set_form->addRow(btn_clear_sets);

  auto* fld_form = add_form_tab("Sizing", fld_w);
  field_kind_cb_ = new QComboBox(fld_w);
  field_kind_cb_->addItems({"Volume", "Surface", "Curve"});
  field_id_sb_ = new QSpinBox(fld_w);
  field_id_sb_->setRange(1, 999999);
  auto* id_row = new QHBoxLayout();
  id_row->addWidget(field_kind_cb_, 1);
  id_row->addWidget(field_id_sb_, 1);
  field_min_sb_ = new QDoubleSpinBox(fld_w);
  field_min_sb_->setRange(0.0, 1e5);
  field_min_sb_->setDecimals(4);
  field_max_sb_ = new QDoubleSpinBox(fld_w);
  field_max_sb_->setRange(0.0, 1e5);
  field_max_sb_->setDecimals(4);
  field_max_sb_->setValue(0.5);
  field_max_elems_sb_ = new QSpinBox(fld_w);
  field_max_elems_sb_->setRange(0, 50000000);
  field_max_elems_sb_->setSingleStep(5000);
  field_max_elems_sb_->setSpecialValueText("Auto");
  auto* sz_row = new QHBoxLayout();
  sz_row->addWidget(field_min_sb_, 1);
  sz_row->addWidget(field_max_sb_, 1);
  auto* fld_btns = new QHBoxLayout();
  auto* btn_add_fld = new QPushButton("Apply Field", fld_w);
  auto* btn_loc_ref = new QPushButton("Local Refine", fld_w);
  auto* btn_clr_fld = new QPushButton("Clear", fld_w);
  connect(btn_add_fld, &QPushButton::clicked, this, [this] {
    emit sizing_field_requested(field_kind_cb_->currentText(),
                                static_cast<std::uint32_t>(field_id_sb_->value()),
                                field_min_sb_->value(), field_max_sb_->value(),
                                static_cast<std::size_t>(field_max_elems_sb_->value()));
  });
  connect(btn_loc_ref, &QPushButton::clicked, this, &FemExplorerPanel::local_refine_requested);
  connect(btn_clr_fld, &QPushButton::clicked, this, &FemExplorerPanel::clear_sizing_fields_requested);
  fld_btns->addWidget(btn_add_fld);
  fld_btns->addWidget(btn_loc_ref);
  fld_btns->addWidget(btn_clr_fld);
  fld_form->addRow("Entity / ID:", id_row);
  fld_form->addRow("Min / Max:", sz_row);
  fld_form->addRow("Max Elems:", field_max_elems_sb_);
  fld_form->addRow(fld_btns);

  auto* split = new QSplitter(Qt::Vertical, this);
  split->addWidget(model_tree_);
  split->addWidget(editor_tabs_);
  split->setStretchFactor(0, 4);
  split->setStretchFactor(1, 1);

  root->addLayout(view_row);
  root->addWidget(filter_ed_);
  root->addWidget(split, 1);
}

void FemExplorerPanel::refresh(const ProjectSnapshot& snap,
                               const std::set<std::uint32_t>& hidden_volumes) {
  std::set<std::uint32_t> exp_blks;
  bool blk_exp = true;
  if (blocks_root_) {
    blk_exp = blocks_root_->isExpanded();
    for (int i = 0; i < blocks_root_->childCount(); ++i) {
      if (blocks_root_->child(i)->isExpanded()) {
        exp_blks.insert(blocks_root_->child(i)->data(0, kIdRole).toUInt());
      }
    }
  }
  const bool mat_exp = materials_root_ && materials_root_->isExpanded();
  const bool ss_exp = sidesets_root_ && sidesets_root_->isExpanded();
  const bool ns_exp = nodesets_root_ && nodesets_root_->isExpanded();
  const bool fld_exp = fields_root_ && fields_root_->isExpanded();

  std::map<std::uint32_t, std::vector<const api::SurfaceSummary*>> vol_surfs;
  for (const auto& s : snap.surfaces) {
    if (s.fwd_vol != 0) vol_surfs[s.fwd_vol].push_back(&s);
    if (s.rev_vol != 0 && s.rev_vol != s.fwd_vol) vol_surfs[s.rev_vol].push_back(&s);
  }

  syncing_ = true;
  model_tree_->blockSignals(true);
  model_tree_->clear();

  const QColor fg(active_tokens().text_primary);
  const QIcon ic_blk = make_icon(IconId::FemBlocks, fg, 16);
  const QIcon ic_mat = make_icon(IconId::FemMaterials, fg, 16);
  const QIcon ic_ss = make_icon(IconId::FemSideSets, fg, 16);
  const QIcon ic_ns = make_icon(IconId::FemNodeSets, fg, 16);
  const QIcon ic_sz = make_icon(IconId::FemSizing, fg, 16);
  const QIcon ic_sf = make_icon(IconId::FemSurface, fg, 16);

  auto make_cat = [&](const QString& title, const QIcon& ic, bool expanded) {
    auto* cat = new QTreeWidgetItem(model_tree_, {title, ""});
    cat->setData(0, kKindRole, static_cast<int>(NodeKind::Category));
    cat->setIcon(0, ic);
    cat->setExpanded(expanded);
    return cat;
  };
  auto add_node = [](QTreeWidgetItem* parent, NodeKind kind, std::uint32_t id,
                     const QString& name, const QString& id_str, const QIcon& ic) {
    auto* item = new QTreeWidgetItem(parent, {name, id_str});
    item->setData(0, kKindRole, static_cast<int>(kind));
    item->setData(0, kIdRole, id);
    if (!ic.isNull()) item->setIcon(0, ic);
    return item;
  };

  blocks_root_ = make_cat("Blocks", ic_blk, blk_exp);
  materials_root_ = make_cat("Materials", ic_mat, mat_exp);
  sidesets_root_ = make_cat("Side Sets", ic_ss, ss_exp);
  nodesets_root_ = make_cat("Node Sets", ic_ns, ns_exp);
  fields_root_ = make_cat("Mesh Sizing", ic_sz, fld_exp);

  std::map<QString, QTreeWidgetItem*> mat_groups;
  for (const auto& v : snap.volumes) {
    const QString vname = QString::fromStdString(
        v.name.empty() ? ("Volume " + std::to_string(v.id)) : v.name);
    const auto& surfs = vol_surfs[v.id];
    const auto chk = hidden_volumes.count(v.id) == 0 ? Qt::Checked : Qt::Unchecked;

    // 1. Blocks (top-level) -> Block/Volume -> Bounding Surface children
    auto bit = snap.fem_blocks.find(v.id);
    const std::uint32_t bid =
        (bit != snap.fem_blocks.end() && bit->second.block_id != 0) ? bit->second.block_id : v.id;
    const QString bname = (bit != snap.fem_blocks.end() && !bit->second.name.empty())
                              ? QString::fromStdString(bit->second.name) : vname;
    auto* bitem = add_node(blocks_root_, NodeKind::Volume, v.id, bname, QString::number(bid), ic_blk);
    bitem->setFlags(bitem->flags() | Qt::ItemIsUserCheckable);
    bitem->setCheckState(0, chk);
    bitem->setExpanded(exp_blks.count(v.id) != 0);
    for (const api::SurfaceSummary* sp : surfs) {
      add_node(bitem, NodeKind::Surface, sp->id, QString("Surface %1").arg(sp->id),
               QString::number(sp->id), ic_sf);
    }

    // 2. Materials -> Material -> Block/Volume
    if (!v.material.empty()) {
      const QString mname = QString::fromStdString(v.material);
      auto*& mgrp = mat_groups[mname];
      if (!mgrp) mgrp = add_node(materials_root_, NodeKind::Material, 0, mname, "", ic_mat);
      add_node(mgrp, NodeKind::Volume, v.id, bname, QString::number(bid), ic_blk);
    }
  }

  // 3. Side Sets
  for (const auto& ss : snap.sidesets) {
    const QString sname = QString::fromStdString(ss.name.empty() ? ("SideSet " + std::to_string(ss.id)) : ss.name);
    auto* sitem = add_node(sidesets_root_, NodeKind::Sideset, ss.id, sname, QString::number(ss.id), ic_ss);
    for (std::uint32_t sid : ss.surface_ids) {
      add_node(sitem, NodeKind::Surface, sid, QString("Surface %1").arg(sid), QString::number(sid), ic_sf);
    }
  }

  // 4. Node Sets
  for (const auto& ns : snap.nodesets) {
    const QString nname = QString::fromStdString(ns.name.empty() ? ("NodeSet " + std::to_string(ns.id)) : ns.name);
    auto* nitem = add_node(nodesets_root_, NodeKind::Nodeset, ns.id, nname, QString::number(ns.id), ic_ns);
    for (std::uint32_t sid : ns.surface_ids) {
      add_node(nitem, NodeKind::Surface, sid, QString("Surface %1").arg(sid), QString::number(sid), ic_sf);
    }
  }

  // 5. Mesh Sizing
  auto add_fields = [&](const char* kind, const std::map<std::uint32_t, api::MeshSizeOverride>& m,
                        const std::map<std::uint32_t, std::size_t>& caps,
                        const std::set<std::uint32_t>& pending) {
    for (const auto& [eid, ov] : m) {
      QString label = QString("%1 (%2..%3)")
                          .arg(kind).arg(ov.min_size, 0, 'g', 3).arg(ov.max_size, 0, 'g', 3);
      if (auto cit = caps.find(eid); cit != caps.end() && cit->second > 0) {
        label += QString(" <=%1").arg(cit->second);
      }
      if (pending.count(eid) != 0) label += " [pending]";
      auto* f = add_node(fields_root_, NodeKind::Field, eid, label, QString::number(eid), ic_sz);
      f->setData(1, kKindRole, QString::fromLatin1(kind));
      f->setData(0, Qt::UserRole + 2, ov.min_size);
      f->setData(0, Qt::UserRole + 3, ov.max_size);
    }
  };
  add_fields("Volume", snap.vol_mesh_sizes, snap.vol_max_elements, snap.pending_local_vols);
  add_fields("Surface", snap.surf_mesh_sizes, snap.surf_max_elements, snap.pending_local_surfs);
  add_fields("Curve", snap.curve_mesh_sizes, {}, {});

  model_tree_->blockSignals(false);
  syncing_ = false;
  apply_filter();
}

void FemExplorerPanel::sync_selection(const std::set<std::uint32_t>& vol_ids,
                                      std::uint32_t surf_id) {
  if (!model_tree_ || !blocks_root_) return;
  syncing_ = true;
  model_tree_->blockSignals(true);
  model_tree_->clearSelection();

  for (int i = 0; i < blocks_root_->childCount(); ++i) {
    QTreeWidgetItem* vitem = blocks_root_->child(i);
    const std::uint32_t vid = vitem->data(0, kIdRole).toUInt();
    if (surf_id == 0 && vol_ids.count(vid) != 0) {
      vitem->setSelected(true);
      block_id_sb_->setValue(vitem->text(1).toInt());
      block_name_ed_->setText(vitem->text(0));
    }
    if (surf_id != 0) {
      for (int j = 0; j < vitem->childCount(); ++j) {
        QTreeWidgetItem* sitem = vitem->child(j);
        if (sitem->data(0, kIdRole).toUInt() == surf_id) sitem->setSelected(true);
      }
    }
  }
  if (editor_tabs_) {
    if (surf_id != 0) editor_tabs_->setCurrentIndex(1);
    else if (!vol_ids.empty() && editor_tabs_->currentIndex() == 1) editor_tabs_->setCurrentIndex(0);
  }
  model_tree_->blockSignals(false);
  syncing_ = false;
}

void FemExplorerPanel::on_tree_selection_changed() {
  if (syncing_) return;
  const QList<QTreeWidgetItem*> sel = model_tree_->selectedItems();
  if (sel.isEmpty()) return;

  std::set<std::uint32_t> vols;
  std::uint32_t surf_id = 0;
  std::uint32_t ss_id = 0;
  std::uint32_t ns_id = 0;
  int target_tab = -1;
  for (QTreeWidgetItem* it : sel) {
    const int k = it->data(0, kKindRole).toInt();
    const std::uint32_t id = it->data(0, kIdRole).toUInt();
    if (k == static_cast<int>(NodeKind::Surface)) {
      surf_id = id;
      target_tab = 1;
    } else if (k == static_cast<int>(NodeKind::Volume)) {
      vols.insert(id);
      block_id_sb_->setValue(it->text(1).toInt());
      block_name_ed_->setText(it->text(0));
      if (target_tab == -1) target_tab = 0;
    } else if (k == static_cast<int>(NodeKind::Field)) {
      const QString fk = it->data(1, kKindRole).toString();
      field_kind_cb_->setCurrentText(fk);
      field_id_sb_->setValue(static_cast<int>(id));
      field_min_sb_->setValue(it->data(0, Qt::UserRole + 2).toDouble());
      field_max_sb_->setValue(it->data(0, Qt::UserRole + 3).toDouble());
      if (fk == "Volume") vols.insert(id);
      else if (fk == "Surface") surf_id = id;
      target_tab = 2;
    } else if (k == static_cast<int>(NodeKind::Sideset)) {
      ss_id = id;
      target_tab = 1;
    } else if (k == static_cast<int>(NodeKind::Nodeset)) {
      ns_id = id;
      target_tab = 1;
    } else if (k == static_cast<int>(NodeKind::Category)) {
      if (it == blocks_root_) target_tab = 0;
      else if (it == sidesets_root_ || it == nodesets_root_) target_tab = 1;
      else if (it == fields_root_) target_tab = 2;
    }
  }

  if (editor_tabs_ && target_tab >= 0) editor_tabs_->setCurrentIndex(target_tab);

  if (ns_id != 0) {
    emit nodeset_selected(ns_id);
  } else if (ss_id != 0) {
    emit sideset_selected(ss_id);
  } else if (surf_id != 0) {
    if (target_tab != 2) {
      field_kind_cb_->setCurrentText("Surface");
      field_id_sb_->setValue(static_cast<int>(surf_id));
    }
    emit surface_selected(surf_id);
  } else if (!vols.empty()) {
    if (target_tab != 2) {
      field_kind_cb_->setCurrentText("Volume");
      field_id_sb_->setValue(static_cast<int>(*vols.begin()));
    }
    emit volumes_selected(vols);
  }
}

void FemExplorerPanel::apply_filter() {
  const QString view = view_mode_cb_ ? view_mode_cb_->currentText() : "Full Tree";
  const QString q = filter_ed_ ? filter_ed_->text().trimmed() : QString();

  for (int c = 0; c < model_tree_->topLevelItemCount(); ++c) {
    QTreeWidgetItem* cat = model_tree_->topLevelItem(c);
    const bool cat_view_ok = (view == "Full Tree") || (cat->text(0) == view);
    if (!cat_view_ok) {
      cat->setHidden(true);
      continue;
    }
    cat->setHidden(false);
    if (view != "Full Tree") cat->setExpanded(true);

    for (int i = 0; i < cat->childCount(); ++i) {
      QTreeWidgetItem* item = cat->child(i);
      const bool self_ok = q.isEmpty() || item->text(0).contains(q, Qt::CaseInsensitive) ||
                           item->text(1).contains(q, Qt::CaseInsensitive);
      int vis_children = 0;
      for (int j = 0; j < item->childCount(); ++j) {
        QTreeWidgetItem* sub = item->child(j);
        const bool sub_ok = q.isEmpty() || self_ok ||
                            sub->text(0).contains(q, Qt::CaseInsensitive) ||
                            sub->text(1).contains(q, Qt::CaseInsensitive);
        sub->setHidden(!sub_ok);
        if (sub_ok) ++vis_children;
      }
      item->setHidden(!(self_ok || vis_children > 0));
      if (!q.isEmpty() && vis_children > 0) item->setExpanded(true);
    }
  }
}

void FemExplorerPanel::show_context_menu(const QPoint& pos) {
  QTreeWidgetItem* it = model_tree_->itemAt(pos);
  QMenu menu(this);
  if (it && it->data(0, kKindRole).toInt() == static_cast<int>(NodeKind::Surface)) {
    const std::uint32_t sid = it->data(0, kIdRole).toUInt();
    menu.addAction(QString("Select Surface #%1 in Viewport").arg(sid), this,
                   [this, sid] { emit surface_selected(sid); });
    menu.addAction("Create Sideset from Surface...", this, [this, sid] {
      emit surface_selected(sid);
      if (editor_tabs_) editor_tabs_->setCurrentIndex(1);
      if (ss_name_ed_) ss_name_ed_->setFocus();
    });
    menu.addAction("Set Local Mesh Size...", this, [this, sid] {
      field_kind_cb_->setCurrentText("Surface");
      field_id_sb_->setValue(static_cast<int>(sid));
      if (editor_tabs_) editor_tabs_->setCurrentIndex(2);
    });
    menu.addSeparator();
  }
  menu.addAction("Fit View (F)", this, [this] { emit command_requested("fit"); });
  menu.addAction("Isolate Selected (I)", this, [this] { emit command_requested("isolate"); });
  menu.addAction("Hide Selected (H)", this, [this] { emit command_requested("hide"); });
  menu.addAction("Show All (Shift+H)", this, [this] { emit command_requested("show all"); });
  menu.addSeparator();
  menu.addAction("Delete Selected (Del)", this, [this] { emit command_requested("delete"); });
  menu.exec(model_tree_->viewport()->mapToGlobal(pos));
}

}  // namespace meshx::gui
