#ifndef NBA_UIMODELS_NOTIFICATIONFILTERMODEL_H_
#define NBA_UIMODELS_NOTIFICATIONFILTERMODEL_H_

#include <QSortFilterProxyModel>

#include "NotificationModel.h"

// Filters notifications by minimum severity.
class NotificationFilterProxyModel : public QSortFilterProxyModel {
  Q_OBJECT

 public:
  explicit NotificationFilterProxyModel(QObject* parent = nullptr);

  void setMinimumLevel(NotificationLevel level);
  NotificationLevel minimumLevel() const { return minimum_; }

 protected:
  bool filterAcceptsRow(int source_row,
                        const QModelIndex& source_parent) const override;

 private:
  NotificationLevel minimum_ = NotificationLevel::Info;
};

#endif  // NBA_UIMODELS_NOTIFICATIONFILTERMODEL_H_
