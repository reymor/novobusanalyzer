#ifndef NBA_UI_FRAMETABLEMODEL_H_
#define NBA_UI_FRAMETABLEMODEL_H_

#include <QAbstractTableModel>

#include <cstddef>
#include <deque>

#include "nba/bus/can_frame.h"
#include "nba/db/database.h"

// Table model for captured frames.
//
// Frames are stored in a ring buffer so long captures do not grow without
// bound. Formatting and signal decoding happen lazily in data(), which keeps
// appends cheap even at high frame rates.
class FrameTableModel : public QAbstractTableModel {
  Q_OBJECT

 public:
  enum Column {
    Time = 0,
    Channel,
    Identifier,
    Name,
    Dlc,
    Data,
    Signals,
    Direction,
    ColumnCount,
  };

  explicit FrameTableModel(QObject* parent = nullptr);

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  int columnCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index,
                int role = Qt::DisplayRole) const override;
  QVariant headerData(int section, Qt::Orientation orientation,
                      int role = Qt::DisplayRole) const override;

  void appendFrame(const nba::bus::CanFrame& frame);
  void clear();

  void setDatabase(const nba::db::Database* database);

  std::size_t totalFrames() const { return total_frames_; }
  void setMaximumRows(std::size_t maximum) { maximum_rows_ = maximum; }

 private:
  QString formatData(const nba::bus::CanFrame& frame) const;
  QString formatSignals(const nba::bus::CanFrame& frame) const;

  std::deque<nba::bus::CanFrame> frames_;
  const nba::db::Database* database_ = nullptr;
  std::size_t maximum_rows_ = 5000;
  std::size_t total_frames_ = 0;
};

#endif  // NBA_UI_FRAMETABLEMODEL_H_
