#include "NotificationModel.h"

#include <QBrush>
#include <QColor>

NotificationModel::NotificationModel(QObject* parent)
    : QAbstractTableModel(parent) {}

int NotificationModel::rowCount(const QModelIndex& parent) const {
  if (parent.isValid()) {
    return 0;
  }
  return static_cast<int>(entries_.size());
}

int NotificationModel::columnCount(const QModelIndex& parent) const {
  if (parent.isValid()) {
    return 0;
  }
  return ColumnCount;
}

QVariant NotificationModel::headerData(int section, Qt::Orientation orientation,
                                       int role) const {
  if (role != Qt::DisplayRole || orientation != Qt::Horizontal) {
    return {};
  }
  switch (section) {
    case Time:
      return tr("Time");
    case Level:
      return tr("Level");
    case Message:
      return tr("Message");
    default:
      return {};
  }
}

QVariant NotificationModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 ||
      index.row() >= static_cast<int>(entries_.size())) {
    return {};
  }
  const NotificationEntry& entry = entries_[index.row()];

  if (role == LevelRole) {
    return static_cast<int>(entry.level);
  }

  if (role == Qt::DisplayRole) {
    switch (index.column()) {
      case Time:
        return entry.time.toString(QStringLiteral("HH:mm:ss.zzz"));
      case Level:
        switch (entry.level) {
          case NotificationLevel::Info:
            return tr("Info");
          case NotificationLevel::Warning:
            return tr("Warning");
          case NotificationLevel::Error:
            return tr("Error");
        }
        return {};
      case Message:
        return entry.text;
      default:
        return {};
    }
  }

  if (role == Qt::ForegroundRole) {
    if (entry.level == NotificationLevel::Error) {
      return QBrush(QColor(0xC0, 0x20, 0x20));
    }
    if (entry.level == NotificationLevel::Warning) {
      return QBrush(QColor(0xB0, 0x70, 0x00));
    }
  }

  if (role == Qt::ToolTipRole) {
    return entry.text;
  }

  return {};
}

void NotificationModel::append(NotificationLevel level, const QString& text) {
  const int row = static_cast<int>(entries_.size());
  beginInsertRows(QModelIndex(), row, row);
  NotificationEntry entry;
  entry.time = QDateTime::currentDateTime();
  entry.level = level;
  entry.text = text;
  entries_.push_back(std::move(entry));
  endInsertRows();

  if (entries_.size() > maximum_entries_) {
    beginRemoveRows(QModelIndex(), 0, 0);
    entries_.pop_front();
    endRemoveRows();
  }
}

void NotificationModel::clear() {
  beginResetModel();
  entries_.clear();
  endResetModel();
}
