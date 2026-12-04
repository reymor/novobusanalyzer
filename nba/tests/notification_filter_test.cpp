// Verify severity filtering of the notification proxy.

#include <QCoreApplication>

#include "NotificationFilterModel.h"
#include "NotificationModel.h"

int main(int argc, char* argv[]) {
  QCoreApplication app(argc, argv);

  NotificationModel model;
  model.append(NotificationLevel::Info, QStringLiteral("info"));
  model.append(NotificationLevel::Warning, QStringLiteral("warning"));
  model.append(NotificationLevel::Error, QStringLiteral("error"));

  NotificationFilterProxyModel proxy;
  proxy.setSourceModel(&model);

  if (proxy.rowCount() != 3) {
    return 1;
  }

  proxy.setMinimumLevel(NotificationLevel::Warning);
  if (proxy.rowCount() != 2) {
    return 2;
  }

  proxy.setMinimumLevel(NotificationLevel::Error);
  if (proxy.rowCount() != 1) {
    return 3;
  }
  if (proxy.index(0, NotificationModel::Message).data().toString() !=
      QStringLiteral("error")) {
    return 4;
  }

  proxy.setMinimumLevel(NotificationLevel::Info);
  if (proxy.rowCount() != 3) {
    return 5;
  }

  return 0;
}
