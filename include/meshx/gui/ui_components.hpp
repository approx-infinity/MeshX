// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QButtonGroup>
#include <QDockWidget>
#include <QFrame>
#include <QLabel>
#include <QMessageBox>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QWidget>

#include <memory>

class QAbstractSpinBox;
class QComboBox;
class QFormLayout;

namespace meshx::gui {

// Status chip with icon prefix + label + semantic role (never color-only — GUI-1.4).
class Badge : public QLabel {
  Q_OBJECT
 public:
  explicit Badge(const QString& text = QString(),
                 const char* role = "muted",
                 QWidget* parent = nullptr);
  void set_status(const QString& text, const char* role);
};

// Compact pill button group replacing dropdowns in the Viewport HUD (GUI-1.4).
class SegmentedControl : public QFrame {
  Q_OBJECT
 public:
  explicit SegmentedControl(const QStringList& labels, QWidget* parent = nullptr);
  void set_current_index(int index);
  int current_index() const;

 signals:
  void current_index_changed(int index);

 private:
  QButtonGroup* group_ = nullptr;
};

// Custom dock title bar with title, collapse chevron, and close toggle (GUI-1.5).
class DockTitleBar : public QFrame {
  Q_OBJECT
 public:
  explicit DockTitleBar(const QString& title, QDockWidget* dock);
};

// Non-blocking floating notification banner in the top-right of the workspace (GUI-1.4).
class Toast : public QFrame {
  Q_OBJECT
 public:
  explicit Toast(QWidget* parent = nullptr);
  void show_message(const QString& text, bool is_error = false, int timeout_ms = 3500);

 private:
  QLabel* label_ = nullptr;
  QTimer* timer_ = nullptr;
};

// Shared compact, themed floating dialog helpers (non-native QFileDialog styled via app.qss).
QStringList open_files_dialog(QWidget* parent, const QString& title, const QString& filter);
QString open_file_dialog(QWidget* parent, const QString& title, const QString& filter);
QString save_file_dialog(QWidget* parent, const QString& title, const QString& default_name,
                         const QString& filter);
QString choose_dir_dialog(QWidget* parent, const QString& title);
void center_compact_dialog(class QDialog& dlg, QWidget* parent, int width, int height);
std::unique_ptr<QMessageBox> create_unsaved_changes_dialog(QWidget* parent);

// Shared compact form-field sizing helpers for 295px pipeline docks.
void configure_compact_combo(QComboBox* cb);
void configure_field_spin(QAbstractSpinBox* sb);
QFormLayout* make_compact_form_layout();

}  // namespace meshx::gui
