// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTableWidget>
#include <QWidget>

#include <cstdint>
#include <vector>

#include "meshx/api/project.hpp"

class QPushButton;

namespace meshx::gui {

// Filterable Problems table with severity icons, entity selection, and one-click fixes (GUI-5.3).
class DiagnosticsPanel : public QWidget {
  Q_OBJECT
 public:
  explicit DiagnosticsPanel(QWidget* parent = nullptr);

  void set_issues(const std::vector<api::IssueSummary>& issues);
  QStringList collect_fix_all_commands() const;

 signals:
  void issue_activated(std::uint32_t entity_id, Vec3 location);
  void select_entity_requested(std::uint32_t entity_id);
  void fix_action_requested(const QString& command);
  void fix_all_requested(const QStringList& commands);

 private:
  void rebuild_table();

  std::vector<api::IssueSummary> issues_;
  QComboBox* sev_filter_ = nullptr;
  QLineEdit* search_edit_ = nullptr;
  QPushButton* fix_all_btn_ = nullptr;
  QTableWidget* table_ = nullptr;
};

// Executive KPI Verification Report dashboard + per-volume breakdown table + JSON/HTML export (GUI-5.4).
class ReportPanel : public QWidget {
  Q_OBJECT
 public:
  explicit ReportPanel(QWidget* parent = nullptr);

  void set_report(const api::VerifySummary& summary,
                  const std::vector<api::VolumeSummary>& volumes = {});

 private:
  void export_json_or_html();

  api::VerifySummary last_summary_;
  std::vector<api::VolumeSummary> last_volumes_;
  QLabel* kpi_watertight_ = nullptr;
  QLabel* kpi_vols_ = nullptr;
  QLabel* kpi_surfs_ = nullptr;
  QLabel* kpi_tris_ = nullptr;
  QLabel* kpi_open_ = nullptr;
  QLabel* kpi_leaks_ = nullptr;
  QLabel* kpi_overlaps_ = nullptr;
  QTableWidget* vol_table_ = nullptr;
  QPlainTextEdit* report_text_ = nullptr;
};

}  // namespace meshx::gui
