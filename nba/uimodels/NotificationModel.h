#ifndef NBA_UIMODELS_NOTIFICATIONMODEL_H_
#define NBA_UIMODELS_NOTIFICATIONMODEL_H_

#include <QAbstractTableModel>
#include <QDateTime>
#include <QString>

#include <cstddef>
#include <deque>

enum class NotificationLevel {
  Info = 0,
  Warning,
  Error,
};

struct NotificationEntry {
  QDateTime time;
  NotificationLevel level = NotificationLevel::Info;
  QString text;
};

// Table model for application and bus notifications.
class NotificationModel : public QAbstractTableModel {
  Q_OBJECT

 public:
  enum Column {
    Time = 0,
    Level,
    Message,
    ColumnCount,
  };

  enum Role {
    LevelRole = Qt::UserRole + 1,
  };

  explicit NotificationModel(QObject* parent = nullptr);

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  int columnCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index,
                int role = Qt::DisplayRole) const override;
  QVariant headerData(int section, Qt::Orientation orientation,
                      int role = Qt::DisplayRole) const override;

  void append(NotificationLevel level, const QString& text);
  void clear();

 private:
  std::deque<NotificationEntry> entries_;
  std::size_t maximum_entries_ = 2000;
};

#endif  // NBA_UIMODELS_NOTIFICATIONMODEL_H_
