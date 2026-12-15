// SPDX-License-Identifier: BSD-3-Clause
#include "meshx/gui/ui_components.hpp"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QSettings>
#include <QSizePolicy>
#include <QSpacerItem>
#include <QStyle>
#include <QTreeView>

#include <algorithm>
#include <cstring>

#include "meshx/gui/design_tokens.hpp"

namespace meshx::gui {

Badge::Badge(const QString& text, const char* role, QWidget* parent)
    : QLabel(text, parent) {
  set_status(text, role);
}

void Badge::set_status(const QString& text, const char* role) {
  QString prefix;
  if (std::strcmp(role, "pass") == 0) prefix = "✓ ";
  else if (std::strcmp(role, "warn") == 0) prefix = "⚠ ";
  else if (std::strcmp(role, "error") == 0) prefix = "✕ ";
  else if (std::strcmp(role, "info") == 0) prefix = "● ";
  const QString full = (!prefix.isEmpty() && !text.startsWith(prefix.trimmed())) ? (prefix + text) : text;
  setText(full);
  setProperty("role", role);
  style()->unpolish(this);
  style()->polish(this);
}

SegmentedControl::SegmentedControl(const QStringList& labels, QWidget* parent)
    : QFrame(parent) {
  auto* lay = new QHBoxLayout(this);
  lay->setContentsMargins(0, 0, 0, 0);
  lay->setSpacing(2);
  group_ = new QButtonGroup(this);
  group_->setExclusive(true);

  for (int i = 0; i < labels.size(); ++i) {
    auto* btn = new QToolButton(this);
    btn->setText(labels[i]);
    btn->setCheckable(true);
    btn->setChecked(i == 0);
    btn->setFixedHeight(24);
    group_->addButton(btn, i);
    lay->addWidget(btn);
  }
  connect(group_, &QButtonGroup::idClicked, this,
          &SegmentedControl::current_index_changed);
}

void SegmentedControl::set_current_index(int index) {
  if (auto* b = group_->button(index)) {
    group_->blockSignals(true);
    b->setChecked(true);
    group_->blockSignals(false);
  }
}

int SegmentedControl::current_index() const {
  return group_->checkedId();
}

DockTitleBar::DockTitleBar(const QString& title, QDockWidget* dock)
    : QFrame(dock) {
  setObjectName("DockTitleBar");
  auto* lay = new QHBoxLayout(this);
  lay->setContentsMargins(8, 3, 6, 3);
  lay->setSpacing(4);

  auto* lbl = new QLabel(title, this);
  lbl->setProperty("role", "group");
  lay->addWidget(lbl);
  lay->addStretch();

  auto* btn_hide = new QToolButton(this);
  btn_hide->setText("×");
  btn_hide->setToolTip(tr("Hide panel"));
  btn_hide->setAccessibleName(tr("Hide panel"));
  btn_hide->setFixedSize(20, 20);
  connect(btn_hide, &QToolButton::clicked, dock, &QDockWidget::close);
  lay->addWidget(btn_hide);
}

Toast::Toast(QWidget* parent) : QFrame(parent) {
  setObjectName("ToastBanner");
  setVisible(false);
  auto* lay = new QHBoxLayout(this);
  lay->setContentsMargins(12, 7, 12, 7);
  label_ = new QLabel(this);
  lay->addWidget(label_);
  timer_ = new QTimer(this);
  timer_->setSingleShot(true);
  connect(timer_, &QTimer::timeout, this, &QWidget::hide);
}

void Toast::show_message(const QString& text, bool is_error, int timeout_ms) {
  QString msg = is_error ? ("✕  " + text) : ("✓  " + text);
  if (parentWidget()) {
    const int max_text_w = std::max(140, parentWidget()->width() - 60);
    msg = label_->fontMetrics().elidedText(msg, Qt::ElideMiddle, max_text_w);
  }
  label_->setText(msg);
  label_->setProperty("role", is_error ? "error" : "pass");
  label_->style()->unpolish(label_);
  label_->style()->polish(label_);
  adjustSize();
  if (parentWidget()) {
    move(std::max(12, parentWidget()->width() - width() - 16),
         std::max(54, parentWidget()->height() - height() - 48));
    raise();
  }
  show();
  timer_->start(timeout_ms);
}

namespace {

QString initial_dialog_dir() {
  QSettings settings("meshx", "meshx");
  const QString saved = settings.value("lastDialogDir").toString();
  if (!saved.isEmpty() && QDir(saved).exists()) return saved;
  return QDir::currentPath();
}

void remember_dialog_dir(const QString& dir_path) {
  if (dir_path.isEmpty() || !QDir(dir_path).exists()) return;
  QSettings settings("meshx", "meshx");
  settings.setValue("lastDialogDir", dir_path);
}

QStringList run_file_dialog(QWidget* parent, const QString& title, QFileDialog::AcceptMode accept_mode,
                            QFileDialog::FileMode file_mode, const QString& filter,
                            const QString& default_name) {
  QFileDialog dlg(parent, title, initial_dialog_dir(), filter);
  dlg.setOption(QFileDialog::DontUseNativeDialog, true);
  dlg.setAcceptMode(accept_mode);
  dlg.setFileMode(file_mode);
  dlg.setViewMode(QFileDialog::Detail);
  if (accept_mode == QFileDialog::AcceptSave && !default_name.isEmpty()) {
    dlg.selectFile(default_name);
  }
  if (auto* lay = dlg.layout()) {
    lay->setContentsMargins(8, 8, 8, 8);
    lay->setSpacing(6);
  }
  if (auto* sidebar = dlg.findChild<QWidget*>("sidebar")) {
    sidebar->setMaximumWidth(135);
  }
  if (auto* tv = dlg.findChild<QTreeView*>()) {
    tv->header()->setStretchLastSection(true);
    tv->setColumnWidth(0, 200);
  }
  if (auto* bbox = dlg.findChild<QDialogButtonBox*>()) {
    for (auto role : {QDialogButtonBox::Open, QDialogButtonBox::Save}) {
      if (auto* btn = bbox->button(role)) {
        btn->setProperty("primary", true);
        btn->style()->unpolish(btn);
        btn->style()->polish(btn);
      }
    }
  }
  const int w = (file_mode == QFileDialog::Directory) ? 560 : 620;
  const int h = (file_mode == QFileDialog::Directory) ? 360 : 400;
  center_compact_dialog(dlg, parent, w, h);

  if (dlg.exec() != QDialog::Accepted) return {};
  const QStringList chosen = dlg.selectedFiles();
  if (!chosen.isEmpty()) {
    const QFileInfo fi(chosen.first());
    remember_dialog_dir(
        (file_mode == QFileDialog::Directory && fi.isDir()) ? fi.absoluteFilePath()
                                                            : dlg.directory().absolutePath());
  }
  return chosen;
}

}  // namespace

void center_compact_dialog(QDialog& dlg, QWidget* parent, int width, int height) {
  dlg.resize(width, height);
  if (parent && parent->window()) {
    const QRect host = parent->window()->frameGeometry();
    if (!host.isNull()) dlg.move(host.center() - QPoint(width / 2, height / 2));
  }
}

QStringList open_files_dialog(QWidget* parent, const QString& title, const QString& filter) {
  return run_file_dialog(parent, title, QFileDialog::AcceptOpen, QFileDialog::ExistingFiles,
                         filter, {});
}

QString open_file_dialog(QWidget* parent, const QString& title, const QString& filter) {
  const QStringList res = run_file_dialog(parent, title, QFileDialog::AcceptOpen,
                                          QFileDialog::ExistingFile, filter, {});
  return res.isEmpty() ? QString{} : res.first();
}

QString save_file_dialog(QWidget* parent, const QString& title, const QString& default_name,
                         const QString& filter) {
  const QStringList res = run_file_dialog(parent, title, QFileDialog::AcceptSave,
                                          QFileDialog::AnyFile, filter, default_name);
  return res.isEmpty() ? QString{} : res.first();
}

QString choose_dir_dialog(QWidget* parent, const QString& title) {
  const QStringList res =
      run_file_dialog(parent, title, QFileDialog::AcceptOpen, QFileDialog::Directory, {}, {});
  return res.isEmpty() ? QString{} : res.first();
}

std::unique_ptr<QMessageBox> create_unsaved_changes_dialog(QWidget* parent) {
  auto box = std::make_unique<QMessageBox>(
      QMessageBox::Question, QObject::tr("Unsaved Project Changes"),
      QObject::tr("Save changes to the current project before closing?"),
      QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, parent);
  box->setDefaultButton(QMessageBox::Save);
  box->ensurePolished();

  int total_btn_w = 0;
  for (QAbstractButton* btn : box->buttons()) {
    btn->ensurePolished();
    const int icon_w = btn->icon().isNull() ? 0 : btn->iconSize().width() + 8;
    const int text_w = btn->fontMetrics().horizontalAdvance(btn->text());
    const int needed = std::max({68, btn->sizeHint().width() + 4, text_w + icon_w + 24});
    btn->setMinimumWidth(needed);
    total_btn_w += needed;
  }
  const int n_btns = static_cast<int>(box->buttons().size());
  const int min_dialog_w = total_btn_w + std::max(0, n_btns - 1) * 8 + 24;
  if (auto* grid = qobject_cast<QGridLayout*>(box->layout())) {
    grid->addItem(new QSpacerItem(min_dialog_w, 0, QSizePolicy::Minimum, QSizePolicy::Expanding),
                  grid->rowCount(), 0, 1, grid->columnCount());
  }
  box->adjustSize();
  return box;
}

void configure_compact_combo(QComboBox* cb) {
  cb->setMinimumWidth(0);
  cb->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  cb->setMinimumContentsLength(6);
  cb->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void configure_field_spin(QAbstractSpinBox* sb) {
  sb->setMinimumWidth(0);
  sb->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

QFormLayout* make_compact_form_layout() {
  auto* f = new QFormLayout();
  f->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
  f->setSpacing(4);
  return f;
}

}  // namespace meshx::gui
