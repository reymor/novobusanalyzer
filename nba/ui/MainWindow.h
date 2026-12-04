#ifndef NBA_UI_MAINWINDOW_H_
#define NBA_UI_MAINWINDOW_H_

#include <QMainWindow>
#include <QStringList>

#include <cstdint>
#include <memory>

#include "FrameTableModel.h"
#include "NotificationFilterModel.h"
#include "NotificationModel.h"
#include "nba/bus/can_frame.h"
#include "nba/bus/frame_source.h"
#include "nba/filter/can_filter.h"

class QCloseEvent;
class QMenu;
class QTableView;
class QTimer;

namespace nba::drivers {
class SimulationDriver;
#if defined(NBA_HAS_SOCKETCAN)
class SocketCanDriver;
#endif
}

namespace nba::io {
class ITraceWriter;
}

namespace nba::replay {
class Replay;
}

// Minimal application shell. The real windows (frame view, notification view,
// replay controls, ...) are added in later milestones.
class MainWindow : public QMainWindow {
  Q_OBJECT

 public:
  explicit MainWindow(QWidget* parent = nullptr);
  ~MainWindow() override;

  int frameCount() const {
    return m_frameModel != nullptr
               ? static_cast<int>(m_frameModel->totalFrames())
               : 0;
  }

  // Load a database without a file dialog. Returns false on failure.
  bool openDatabaseFile(const QString& path);
  // Load and replay a trace without a file dialog. Returns false on failure.
  bool openTraceFile(const QString& path, double speed = 1.0);
  // Change the speed of an active replay.
  void setReplaySpeed(double speed);
  // Pause or resume an active replay.
  void pauseReplay();
  // Deliver one frame while paused.
  void stepReplay();
  // Drop the next frame.
  void skipReplay();
  // Connect to a SocketCAN interface. Returns false on failure.
  bool connectSocketCan(const QString& interface);
  // Start logging frames to a Vector ASCII file. Returns false on failure.
  bool startLogging(const QString& path);
  void stopLogging();

 protected:
  void closeEvent(QCloseEvent* event) override;

 private:
  void createMenus();
  void createCentralArea();
  void createDocks();
  void readSettings();
  void writeSettings();
  void addRecentTrace(const QString& path);
  void rebuildRecentMenu();
  void startSimulation();
  void stopReplay();
  void stopActiveSource();
  void openFilterDialog();
  void appendFrame(const nba::bus::CanFrame& frame);
  void appendNotification(const QString& text,
                          NotificationLevel level = NotificationLevel::Info);

  FrameTableModel* m_frameModel = nullptr;
  QTableView* m_frameView = nullptr;
  NotificationModel* m_notificationModel = nullptr;
  NotificationFilterProxyModel* m_notificationProxy = nullptr;
  QTableView* m_notificationView = nullptr;

  std::unique_ptr<nba::db::Database> m_database;
  std::unique_ptr<nba::drivers::SimulationDriver> m_simulation;
  std::unique_ptr<nba::replay::Replay> m_replay;
  std::unique_ptr<nba::io::ITraceWriter> m_logger;
  nba::filter::CanFilter m_filter;
  bool m_filterLogging = false;
  nba::bus::IFrameSource* m_activeSource = nullptr;
  double m_replaySpeed = 1.0;
#if defined(NBA_HAS_SOCKETCAN)
  std::unique_ptr<nba::drivers::SocketCanDriver> m_socketcan;
#endif
  QTimer* m_demoTimer = nullptr;
  std::uint32_t m_demoCounter = 0;

  QMenu* m_recentMenu = nullptr;
  QString m_lastDirectory;
  QStringList m_recentTraces;
};

#endif  // NBA_UI_MAINWINDOW_H_
