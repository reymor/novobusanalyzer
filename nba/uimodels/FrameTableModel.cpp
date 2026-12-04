#include "FrameTableModel.h"

#include <QStringList>

namespace {
QString formatPhysical(double value) {
  return QString::number(value, 'g', 9);
}
}  // namespace

FrameTableModel::FrameTableModel(QObject* parent) : QAbstractTableModel(parent) {}

int FrameTableModel::rowCount(const QModelIndex& parent) const {
  if (parent.isValid()) {
    return 0;
  }
  return static_cast<int>(frames_.size());
}

int FrameTableModel::columnCount(const QModelIndex& parent) const {
  if (parent.isValid()) {
    return 0;
  }
  return ColumnCount;
}

QVariant FrameTableModel::headerData(int section, Qt::Orientation orientation,
                                     int role) const {
  if (role != Qt::DisplayRole || orientation != Qt::Horizontal) {
    return {};
  }
  switch (section) {
    case Time:
      return tr("Time");
    case Channel:
      return tr("Channel");
    case Identifier:
      return tr("ID");
    case Name:
      return tr("Name");
    case Dlc:
      return tr("DLC");
    case Data:
      return tr("Data");
    case Signals:
      return tr("Signals");
    case Direction:
      return tr("Dir");
    default:
      return {};
  }
}

QVariant FrameTableModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 ||
      index.row() >= static_cast<int>(frames_.size())) {
    return {};
  }
  if (role != Qt::DisplayRole) {
    return {};
  }

  const nba::bus::CanFrame& frame = frames_[index.row()];
  switch (index.column()) {
    case Time:
      return QString::number(
          static_cast<double>(frame.timestamp_ns) / 1000000000.0, 'f', 6);
    case Channel:
      return frame.channel;
    case Identifier:
      return QStringLiteral("0x%1")
          .arg(frame.id, frame.isExtended() ? 8 : 3, 16, QLatin1Char('0'))
          .toUpper();
    case Name:
      if (database_ != nullptr) {
        if (const auto* message =
                database_->findById(frame.id, frame.isExtended())) {
          return QString::fromStdString(message->name);
        }
      }
      return {};
    case Dlc:
      return frame.dlc;
    case Data:
      return formatData(frame);
    case Signals:
      return formatSignals(frame);
    case Direction:
      return frame.direction == nba::bus::CanDirection::Tx ? tr("Tx")
                                                           : tr("Rx");
    default:
      return {};
  }
}

void FrameTableModel::appendFrame(const nba::bus::CanFrame& frame) {
  const int row = static_cast<int>(frames_.size());
  beginInsertRows(QModelIndex(), row, row);
  frames_.push_back(frame);
  endInsertRows();
  ++total_frames_;

  if (frames_.size() > maximum_rows_) {
    beginRemoveRows(QModelIndex(), 0, 0);
    frames_.pop_front();
    endRemoveRows();
  }
}

void FrameTableModel::clear() {
  beginResetModel();
  frames_.clear();
  total_frames_ = 0;
  endResetModel();
}

void FrameTableModel::setDatabase(const nba::db::Database* database) {
  if (database_ == database) {
    return;
  }
  beginResetModel();
  database_ = database;
  endResetModel();
}

QString FrameTableModel::formatData(const nba::bus::CanFrame& frame) const {
  QString text;
  for (std::uint8_t i = 0; i < frame.length(); ++i) {
    if (i != 0) {
      text += QLatin1Char(' ');
    }
    text += QStringLiteral("%1")
                .arg(frame.data[i], 2, 16, QLatin1Char('0'))
                .toUpper();
  }
  return text;
}

QString FrameTableModel::formatSignals(const nba::bus::CanFrame& frame) const {
  if (database_ == nullptr) {
    return {};
  }
  const nba::db::Message* message =
      database_->findById(frame.id, frame.isExtended());
  if (message == nullptr) {
    return {};
  }

  QStringList parts;
  for (const auto& signal : message->signal_list) {
    std::uint64_t raw = 0;
    double physical = 0.0;
    if (!nba::db::decodeSignal(signal, frame, &raw, &physical)) {
      continue;
    }
    QString part = QStringLiteral("%1=%2")
                       .arg(QString::fromStdString(signal.name),
                            formatPhysical(physical));
    if (!signal.unit.empty()) {
      part += QLatin1Char(' ');
      part += QString::fromStdString(signal.unit);
    }
    parts << part;
  }
  return parts.join(QStringLiteral(", "));
}
