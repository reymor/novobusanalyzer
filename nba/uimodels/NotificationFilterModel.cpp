#include "NotificationFilterModel.h"

NotificationFilterProxyModel::NotificationFilterProxyModel(QObject* parent)
    : QSortFilterProxyModel(parent) {}

void NotificationFilterProxyModel::setMinimumLevel(NotificationLevel level) {
  if (minimum_ == level) {
    return;
  }
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
  beginFilterChange();
  minimum_ = level;
  endFilterChange();
#else
  minimum_ = level;
  invalidateFilter();
#endif
}

bool NotificationFilterProxyModel::filterAcceptsRow(
    int source_row, const QModelIndex& source_parent) const {
  if (sourceModel() == nullptr) {
    return true;
  }
  const QModelIndex index =
      sourceModel()->index(source_row, 0, source_parent);
  const int level = index.data(NotificationModel::LevelRole).toInt();
  return level >= static_cast<int>(minimum_);
}
