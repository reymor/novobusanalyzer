#ifndef NBA_UI_FILTERDIALOG_H_
#define NBA_UI_FILTERDIALOG_H_

#include <QDialog>

#include "nba/filter/can_filter.h"

class QCheckBox;
class QComboBox;
class QLineEdit;

// Simple editor for the CAN identifier filter.
class FilterDialog : public QDialog {
  Q_OBJECT

 public:
  explicit FilterDialog(QWidget* parent = nullptr);

  void setFilter(const nba::filter::CanFilter& filter, bool applyToLogging);
  nba::filter::CanFilter filter() const;
  bool applyToLogging() const;

 private:
  QComboBox* m_mode = nullptr;
  QLineEdit* m_ids = nullptr;
  QCheckBox* m_applyToLogging = nullptr;
};

#endif  // NBA_UI_FILTERDIALOG_H_
