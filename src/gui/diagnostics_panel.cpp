// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/diagnostics_panel.hpp"

#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSplitter>
#include <QStyle>
#include <QTextStream>
#include <QVBoxLayout>

#include <set>

#include "meshx/gui/design_tokens.hpp"
#include "meshx/gui/ui_components.hpp"

namespace meshx::gui {
namespace {

void set_label_role(QLabel* lbl, const char* role) {
  lbl->setProperty("role", role);
  lbl->style()->unpolish(lbl);
  lbl->style()->polish(lbl);
}

QLabel* make_kpi_card(const QString& title, QWidget* parent, QHBoxLayout* row) {
  auto* card = new QFrame(parent);
  card->setFrameShape(QFrame::StyledPanel);
  auto* lay = new QVBoxLayout(card);
  lay->setContentsMargins(8, 4, 8, 4);
  lay->setSpacing(1);

  auto* lbl_title = new QLabel(title, card);
  lbl_title->setProperty("role", "kpi-title");
  auto* lbl_val = new QLabel("—", card);
  lbl_val->setProperty("role", "kpi-val");
  lay->addWidget(lbl_title);
  lay->addWidget(lbl_val);
  row->addWidget(card);
  return lbl_val;
}

QString suggested_fix_for_code(const QString& code, std::uint32_t entity_id, QString& out_cmd) {
  const QString low = code.toLower();
  if (low == "poor_tet_quality" || low == "inverted_tets" || low == "cad_mesh_volume_error") {
    out_cmd = entity_id ? QString("fem_local_refine %1").arg(entity_id) : QString("fem_refine");
    if (!entity_id) return "Global Auto-Refine";
    return (low == "cad_mesh_volume_error") ? "Refine Block" : "Auto-Refine Block";
  }
  if (low == "missing_volume_tets" || low == "invalid_tet_node" ||
      low == "invalid_tet10_node" || low == "boundary_nonconformal" || low == "empty_mesh") {
    out_cmd = "fem_mesh";
    return "Remesh 3D FEM";
  }
  if (low == "thin_shell_aspect_ratio") {
    out_cmd.clear();
    return "Info Only";
  }
  if (low == "unset_block_id" || low == "duplicate_block_id" || low == "missing_sidesets" ||
      low == "empty_sideset" || low == "empty_nodeset" || low == "invalid_nodeset_node") {
    out_cmd = "fem_verify";
    return "Re-audit FEM";
  }
  if (low.contains("mat") || low.contains("unassigned")) {
    out_cmd = entity_id ? QString("material id %1 steel").arg(entity_id) : QString("material * steel");
    return "Assign default material";
  }
  if (low.contains("open") || low.contains("edge") || low.contains("watertight")) {
    out_cmd = "imprint";
    return "Run Imprint & Merge";
  }
  if (low.contains("overlap")) {
    out_cmd = "imprint 0 priority";
    return "Re-imprint (priority)";
  }
  out_cmd = "heal";
  return "Run Heal Geometry";
}

}  // namespace

DiagnosticsPanel::DiagnosticsPanel(QWidget* parent) : QWidget(parent) {
  setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  auto* lay = new QVBoxLayout(this);
  lay->setContentsMargins(4, 4, 4, 4);
  lay->setSpacing(4);

  auto* filter_bar = new QHBoxLayout();
  sev_filter_ = new QComboBox(this);
  sev_filter_->addItems({"All Severities", "Errors Only", "Warnings Only"});
  search_edit_ = new QLineEdit(this);
  search_edit_->setPlaceholderText("Filter problems by code, entity, or message...");
  filter_bar->addWidget(sev_filter_);
  filter_bar->addWidget(search_edit_, 1);
  fix_all_btn_ = new QPushButton("Fix All", this);
  fix_all_btn_->setProperty("primary", true);
  fix_all_btn_->setEnabled(false);
  fix_all_btn_->setToolTip("Batch-fix all actionable problems in one pass (skips info-only notices)");
  connect(fix_all_btn_, &QPushButton::clicked, this, [this] {
    const QStringList cmds = collect_fix_all_commands();
    if (!cmds.isEmpty()) emit fix_all_requested(cmds);
  });
  filter_bar->addWidget(fix_all_btn_);
  lay->addLayout(filter_bar);

  connect(sev_filter_, &QComboBox::currentIndexChanged, this, [this](int) { rebuild_table(); });
  connect(search_edit_, &QLineEdit::textChanged, this, [this](const QString&) { rebuild_table(); });

  table_ = new QTableWidget(0, 6, this);
  table_->setHorizontalHeaderLabels({"Severity", "Code", "Entity", "Location", "Message", "Quick Fix"});
  table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  table_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
  table_->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
  table_->verticalHeader()->setVisible(false);
  table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  table_->setEditTriggers(QAbstractItemView::NoEditTriggers);

  auto activate_row = [this](int row, int) {
    auto* item = table_->item(row, 0);
    if (!item) return;
    const int idx = item->data(Qt::UserRole).toInt();
    if (idx >= 0 && idx < static_cast<int>(issues_.size())) {
      emit issue_activated(issues_[static_cast<std::size_t>(idx)].entity_id,
                           issues_[static_cast<std::size_t>(idx)].location);
    }
  };
  connect(table_, &QTableWidget::cellClicked, this, activate_row);
  connect(table_, &QTableWidget::cellActivated, this, activate_row);
  lay->addWidget(table_, 1);
}

void DiagnosticsPanel::set_issues(const std::vector<api::IssueSummary>& issues) {
  issues_ = issues;
  rebuild_table();
}

QStringList DiagnosticsPanel::collect_fix_all_commands() const {
  bool need_heal = false, need_imprint_prio = false, need_imprint = false;
  bool need_fem_mesh = false, need_fem_refine_all = false, need_fem_verify = false;
  QStringList mat_cmds, fem_vol_ids;
  QSet<QString> seen_mats;
  QSet<std::uint32_t> seen_vols;
  for (const auto& iss : issues_) {
    QString cmd;
    suggested_fix_for_code(QString::fromStdString(iss.code), iss.entity_id, cmd);
    if (cmd.isEmpty()) continue;
    if (cmd == "heal") need_heal = true;
    else if (cmd == "imprint 0 priority") need_imprint_prio = true;
    else if (cmd == "imprint") need_imprint = true;
    else if (cmd == "fem_mesh") need_fem_mesh = true;
    else if (cmd == "fem_refine") need_fem_refine_all = true;
    else if (cmd == "fem_verify") need_fem_verify = true;
    else if (cmd.startsWith("fem_local_refine ") && iss.entity_id != 0) {
      if (!seen_vols.contains(iss.entity_id)) {
        seen_vols.insert(iss.entity_id);
        fem_vol_ids.append(QString::number(iss.entity_id));
      }
    } else if (!seen_mats.contains(cmd)) {
      seen_mats.insert(cmd);
      mat_cmds.append(cmd);
    }
  }
  QStringList out;
  if (need_heal) out.append("heal");
  if (need_imprint_prio) out.append("imprint 0 priority");
  else if (need_imprint) out.append("imprint");
  out.append(mat_cmds);
  if (need_fem_mesh) out.append("fem_mesh");
  if (need_fem_refine_all) out.append("fem_refine");
  else if (!fem_vol_ids.isEmpty()) out.append("fem_local_refine " + fem_vol_ids.join(' '));
  if (need_fem_verify && !need_fem_mesh && !need_fem_refine_all && fem_vol_ids.isEmpty()) {
    out.append("fem_verify");
  }
  return out;
}

void DiagnosticsPanel::rebuild_table() {
  if (fix_all_btn_) {
    int actionable = 0;
    for (const auto& iss : issues_) {
      QString cmd;
      suggested_fix_for_code(QString::fromStdString(iss.code), iss.entity_id, cmd);
      if (!cmd.isEmpty()) ++actionable;
    }
    fix_all_btn_->setEnabled(actionable > 0);
    fix_all_btn_->setText(actionable > 0 ? QString("Fix All (%1)").arg(actionable) : QString("Fix All"));
  }
  const int sev_idx = sev_filter_ ? sev_filter_->currentIndex() : 0;
  const QString q = search_edit_ ? search_edit_->text().trimmed() : QString();
  const Tokens& tok = active_tokens();

  table_->setRowCount(0);
  for (int i = 0; i < static_cast<int>(issues_.size()); ++i) {
    const auto& iss = issues_[static_cast<std::size_t>(i)];
    const QString sev = QString::fromStdString(iss.severity).toUpper();
    if (sev_idx == 1 && sev != "ERROR") continue;
    if (sev_idx == 2 && !sev.startsWith("WARN")) continue;

    const QString code = QString::fromStdString(iss.code);
    const QString msg = QString::fromStdString(iss.message);
    const QString ent = iss.entity_id ? QString("#%1").arg(iss.entity_id) : "—";
    if (!q.isEmpty() && !code.contains(q, Qt::CaseInsensitive) &&
        !msg.contains(q, Qt::CaseInsensitive) && !ent.contains(q, Qt::CaseInsensitive)) {
      continue;
    }

    const int row = table_->rowCount();
    table_->insertRow(row);
    const QString sev_lbl = (sev == "ERROR")
                                ? QString("✕ ERROR")
                                : (sev.startsWith("WARN") ? QString("⚠ WARN") : QString("ℹ INFO"));
    auto* sev_item = new QTableWidgetItem(sev_lbl);
    sev_item->setData(Qt::UserRole, i);
    if (sev == "ERROR") sev_item->setForeground(QColor(tok.status_error));
    else if (sev.startsWith("WARN")) sev_item->setForeground(QColor(tok.status_warn));
    else sev_item->setForeground(QColor(tok.status_info));

    table_->setItem(row, 0, sev_item);
    table_->setItem(row, 1, new QTableWidgetItem(code));
    table_->setItem(row, 2, new QTableWidgetItem(ent));
    table_->setItem(row, 3, new QTableWidgetItem(QString("(%1, %2, %3)")
                                                     .arg(iss.location.x, 0, 'g', 4)
                                                     .arg(iss.location.y, 0, 'g', 4)
                                                     .arg(iss.location.z, 0, 'g', 4)));
    table_->setItem(row, 4, new QTableWidgetItem(msg));

    QString fix_cmd;
    const QString fix_lbl = suggested_fix_for_code(code, iss.entity_id, fix_cmd);
    auto* fix_btn = new QPushButton(fix_lbl, table_);
    if (fix_cmd.isEmpty()) {
      fix_btn->setEnabled(false);
    } else {
      connect(fix_btn, &QPushButton::clicked, this,
              [this, fix_cmd] { emit fix_action_requested(fix_cmd); });
    }
    table_->setCellWidget(row, 5, fix_btn);
  }
}

ReportPanel::ReportPanel(QWidget* parent) : QWidget(parent) {
  setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  auto* lay = new QVBoxLayout(this);
  lay->setContentsMargins(4, 4, 4, 4);
  lay->setSpacing(6);

  auto* kpi_scroll = new QScrollArea(this);
  kpi_scroll->setFrameShape(QFrame::NoFrame);
  kpi_scroll->setWidgetResizable(true);
  kpi_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  kpi_scroll->setFixedHeight(56);
  auto* kpi_host = new QWidget(kpi_scroll);
  auto* kpi_row = new QHBoxLayout(kpi_host);
  kpi_row->setContentsMargins(0, 0, 0, 0);
  kpi_row->setSpacing(6);
  kpi_watertight_ = make_kpi_card("Watertight", kpi_host, kpi_row);
  kpi_vols_ = make_kpi_card("Volumes", kpi_host, kpi_row);
  kpi_surfs_ = make_kpi_card("Surfaces", kpi_host, kpi_row);
  kpi_tris_ = make_kpi_card("Triangles", kpi_host, kpi_row);
  kpi_open_ = make_kpi_card("Open Edges", kpi_host, kpi_row);
  kpi_leaks_ = make_kpi_card("Ray Leaks", kpi_host, kpi_row);
  kpi_overlaps_ = make_kpi_card("Overlaps", kpi_host, kpi_row);

  auto* btn_export = new QPushButton("Export Report...", kpi_host);
  btn_export->setToolTip("Export verification report (JSON, HTML, or TXT)");
  connect(btn_export, &QPushButton::clicked, this, &ReportPanel::export_json_or_html);
  kpi_row->addStretch();
  kpi_row->addWidget(btn_export);
  kpi_scroll->setWidget(kpi_host);
  lay->addWidget(kpi_scroll);

  auto* split = new QSplitter(Qt::Horizontal, this);
  vol_table_ = new QTableWidget(0, 5, split);
  vol_table_->setHorizontalHeaderLabels({"Vol ID", "Name", "Material", "Volume (cm³)", "Status"});
  vol_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  vol_table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  vol_table_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
  vol_table_->verticalHeader()->setVisible(false);
  vol_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);

  report_text_ = new QPlainTextEdit(split);
  report_text_->setReadOnly(true);
  report_text_->setPlaceholderText("Run Verify to populate the verification report...");
  split->addWidget(vol_table_);
  split->addWidget(report_text_);
  split->setStretchFactor(0, 3);
  split->setStretchFactor(1, 2);
  lay->addWidget(split, 1);
}

void ReportPanel::set_report(const api::VerifySummary& s,
                             const std::vector<api::VolumeSummary>& volumes) {
  last_summary_ = s;
  last_volumes_ = volumes;
  kpi_watertight_->setText(s.watertight ? "YES" : "NO");
  set_label_role(kpi_watertight_, s.watertight ? "pass" : "error");
  kpi_vols_->setText(QString::number(s.total_volumes));
  kpi_surfs_->setText(QString::number(s.total_surfaces));
  kpi_tris_->setText(QString::number(s.total_triangles));
  kpi_open_->setText(QString::number(s.total_open_edges));
  set_label_role(kpi_open_, s.total_open_edges == 0 ? "pass" : "error");
  kpi_leaks_->setText(QString::number(s.total_ray_leaks));
  kpi_overlaps_->setText(QString::number(s.total_faceted_overlaps));
  report_text_->setPlainText(QString::fromStdString(s.text_report));

  std::set<std::uint32_t> issue_ids;
  for (const auto& iss : s.issues) {
    if (iss.entity_id != 0) issue_ids.insert(iss.entity_id);
  }
  const Tokens& tok = active_tokens();
  vol_table_->setRowCount(static_cast<int>(volumes.size()));
  for (int i = 0; i < static_cast<int>(volumes.size()); ++i) {
    const auto& v = volumes[static_cast<std::size_t>(i)];
    vol_table_->setItem(i, 0, new QTableWidgetItem(QString("#%1").arg(v.id)));
    vol_table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(v.name)));
    vol_table_->setItem(
        i, 2,
        new QTableWidgetItem(v.material.empty() ? "<unassigned>" : QString::fromStdString(v.material)));
    vol_table_->setItem(i, 3, new QTableWidgetItem(QString::number(v.volume, 'g', 5)));
    const bool has_err = (issue_ids.count(v.id) != 0) || !s.watertight;
    const bool no_mat = v.material.empty();
    auto* st = new QTableWidgetItem(has_err ? "✕ Issue" : (no_mat ? "⚠ No Mat" : "✓ Ready"));
    st->setForeground(QColor(has_err ? tok.status_error : (no_mat ? tok.status_warn : tok.status_pass)));
    vol_table_->setItem(i, 4, st);
  }
}

void ReportPanel::export_json_or_html() {
  const QString path = save_file_dialog(
      this, "Export Verification Report", "verify_report.json",
      "JSON Report (*.json);;HTML Report (*.html);;Text Report (*.txt)");
  if (path.isEmpty()) return;
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return;
  QTextStream out(&f);
  if (path.endsWith(".json", Qt::CaseInsensitive)) {
    out << "{\n  \"watertight\": " << (last_summary_.watertight ? "true" : "false")
        << ",\n  \"volumes\": " << last_summary_.total_volumes
        << ",\n  \"surfaces\": " << last_summary_.total_surfaces
        << ",\n  \"triangles\": " << last_summary_.total_triangles
        << ",\n  \"open_edges\": " << last_summary_.total_open_edges
        << ",\n  \"ray_leaks\": " << last_summary_.total_ray_leaks
        << ",\n  \"overlaps\": " << last_summary_.total_faceted_overlaps << "\n}\n";
  } else if (path.endsWith(".html", Qt::CaseInsensitive)) {
    out << "<html><body><h1>MeshX Verification Report</h1><pre>"
        << report_text_->toPlainText().toHtmlEscaped() << "</pre></body></html>\n";
  } else {
    out << report_text_->toPlainText();
  }
}

}  // namespace meshx::gui
