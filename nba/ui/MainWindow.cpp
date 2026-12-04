#include "MainWindow.h"

#include <QAction>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMetaObject>
#include <QSettings>
#include <QStatusBar>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <cstddef>
#include <vector>

#include "FilterDialog.h"
#include "FrameTableModel.h"
#include "nba/io/trace_reader.h"
#include "nba/io/trace_writer.h"
#include "nba/replay/replay.h"
#include "simulation_driver.h"

#if defined(NBA_HAS_SOCKETCAN)
#include "nba/bus/can_driver.h"
#include "socketcan_driver.h"
#endif

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
  setWindowTitle(tr("Novo Bus Analyzer"));
  resize(1100, 700);

  createMenus();
  createCentralArea();
  createDocks();
  readSettings();

  statusBar()->showMessage(tr("Ready"));
  startSimulation();
}

MainWindow::~MainWindow() {
  writeSettings();
  stopActiveSource();
  stopLogging();
  stopReplay();
  if (m_simulation) {
    m_simulation->setFrameHandler(nullptr);
    m_simulation->close();
  }
#if defined(NBA_HAS_SOCKETCAN)
  if (m_socketcan) {
    m_socketcan->setFrameHandler(nullptr);
    m_socketcan->close();
    m_socketcan.reset();
  }
#endif
  QCoreApplication::removePostedEvents(this);
}

void MainWindow::createMenus() {
  QMenu* fileMenu = menuBar()->addMenu(tr("&File"));

  QAction* openDatabase = fileMenu->addAction(tr("Open &database..."));
  openDatabase->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_D));
  connect(openDatabase, &QAction::triggered, this, [this]() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open database"), m_lastDirectory,
        tr("BUSMASTER database (*.dbf);;All files (*)"));
    if (!path.isEmpty()) {
      openDatabaseFile(path);
    }
  });

  QAction* openTrace = fileMenu->addAction(tr("Open &trace..."));
  openTrace->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_O));
  connect(openTrace, &QAction::triggered, this, [this]() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open trace"), m_lastDirectory,
        tr("CAN traces (*.asc *.blf);;Vector ASCII (*.asc);;"
           "Vector binary (*.blf);;All files (*)"));
    if (!path.isEmpty()) {
      openTraceFile(path);
    }
  });

  m_recentMenu = fileMenu->addMenu(tr("Open &recent trace"));
  rebuildRecentMenu();

  fileMenu->addSeparator();
  QAction* quit = fileMenu->addAction(tr("E&xit"));
  quit->setShortcut(QKeySequence::Quit);
  connect(quit, &QAction::triggered, this, &QWidget::close);

  QMenu* replayMenu = menuBar()->addMenu(tr("&Replay"));
  QAction* stopReplayAction = replayMenu->addAction(tr("&Stop"));
  connect(stopReplayAction, &QAction::triggered, this,
          [this]() { stopReplay(); });
  QAction* pauseAction = replayMenu->addAction(tr("&Pause / Resume"));
  pauseAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Space));
  connect(pauseAction, &QAction::triggered, this,
          [this]() { pauseReplay(); });
  QAction* stepAction = replayMenu->addAction(tr("S&tep"));
  stepAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Right));
  connect(stepAction, &QAction::triggered, this, [this]() { stepReplay(); });
  QAction* skipAction = replayMenu->addAction(tr("S&kip"));
  skipAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Left));
  connect(skipAction, &QAction::triggered, this, [this]() { skipReplay(); });
  replayMenu->addSeparator();
  QMenu* speedMenu = replayMenu->addMenu(tr("&Speed"));
  for (double speed : {0.5, 1.0, 2.0, 5.0, 10.0}) {
    QAction* action = speedMenu->addAction(QStringLiteral("%1x").arg(speed));
    connect(action, &QAction::triggered, this,
            [this, speed]() { setReplaySpeed(speed); });
  }

  QMenu* busMenu = menuBar()->addMenu(tr("&Bus"));
  QAction* connectAction = busMenu->addAction(tr("Connect SocketCAN..."));
  connect(connectAction, &QAction::triggered, this, [this]() {
#if defined(NBA_HAS_SOCKETCAN)
    QStringList names;
    for (const auto& name : nba::bus::listCanInterfaces()) {
      names << QString::fromStdString(name);
    }
    if (names.isEmpty()) {
      appendNotification(tr("No CAN-capable interfaces found."),
                          NotificationLevel::Warning);
      return;
    }
    bool accepted = false;
    const QString choice = QInputDialog::getItem(
        this, tr("Connect SocketCAN"), tr("Interface:"), names, 0, false,
        &accepted);
    if (accepted && !choice.isEmpty()) {
      connectSocketCan(choice);
    }
#else
    appendNotification(tr("SocketCAN support is not built."),
                          NotificationLevel::Warning);
#endif
  });

  QAction* disconnect = busMenu->addAction(tr("Disconnect"));
  connect(disconnect, &QAction::triggered, this, [this]() {
#if defined(NBA_HAS_SOCKETCAN)
    if (m_socketcan) {
      m_socketcan->close();
      m_socketcan.reset();
      appendNotification(tr("Disconnected."));
    }
#endif
  });

  QMenu* simulationMenu = menuBar()->addMenu(tr("&Simulation"));
  QAction* sendFrame = simulationMenu->addAction(tr("Send test frame"));
  sendFrame->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_T));
  connect(sendFrame, &QAction::triggered, this, [this]() {
    if (!m_simulation || !m_simulation->isOpen()) {
      return;
    }
    nba::bus::CanFrame frame;
    frame.id = 0x100 + (m_demoCounter % 4);
    frame.dlc = 8;
    for (std::uint8_t i = 0; i < frame.dlc; ++i) {
      frame.data[i] = static_cast<std::uint8_t>((m_demoCounter * 7) + i);
    }
    m_simulation->send(frame);
    ++m_demoCounter;
  });

  QAction* clear = simulationMenu->addAction(tr("Clear frame view"));
  connect(clear, &QAction::triggered, this, [this]() {
    m_frameModel->clear();
    statusBar()->showMessage(tr("Frame view cleared"), 3000);
  });

  QMenu* viewMenu = menuBar()->addMenu(tr("&View"));
  QAction* filter = viewMenu->addAction(tr("Message &filter..."));
  connect(filter, &QAction::triggered, this,
          [this]() { openFilterDialog(); });
  QAction* clearFilter = viewMenu->addAction(tr("Clear filter"));
  connect(clearFilter, &QAction::triggered, this, [this]() {
    m_filter.clear();
    m_filterLogging = false;
    m_frameModel->clear();
    appendNotification(tr("Filter cleared."));
  });
  QAction* clearNotifications =
      viewMenu->addAction(tr("Clear notifications"));
  connect(clearNotifications, &QAction::triggered, this,
          [this]() { m_notificationModel->clear(); });

  QMenu* loggingMenu = menuBar()->addMenu(tr("&Logging"));
  QAction* startLog = loggingMenu->addAction(tr("&Start logging..."));
  connect(startLog, &QAction::triggered, this, [this]() {
    QString path = QFileDialog::getSaveFileName(
        this, tr("Start logging"), m_lastDirectory,
        tr("Vector ASCII (*.asc);;Vector binary (*.blf);;All files (*)"));
    if (path.isEmpty()) {
      return;
    }
    if (!path.endsWith(QStringLiteral(".asc"), Qt::CaseInsensitive) &&
        !path.endsWith(QStringLiteral(".blf"), Qt::CaseInsensitive)) {
      path += QStringLiteral(".asc");
    }
    startLogging(path);
  });
  QAction* stopLog = loggingMenu->addAction(tr("S&top logging"));
  connect(stopLog, &QAction::triggered, this, [this]() { stopLogging(); });

  QMenu* helpMenu = menuBar()->addMenu(tr("&Help"));
  QAction* about = helpMenu->addAction(tr("&About"));
  connect(about, &QAction::triggered, this, [this]() {
    appendNotification(tr("Novo Bus Analyzer - portable Qt shell"));
  });
}

void MainWindow::createCentralArea() {
  m_frameModel = new FrameTableModel(this);

  m_frameView = new QTableView(this);
  m_frameView->setModel(m_frameModel);
  m_frameView->setSelectionBehavior(QAbstractItemView::SelectRows);
  m_frameView->setAlternatingRowColors(true);
  m_frameView->horizontalHeader()->setStretchLastSection(false);
  m_frameView->horizontalHeader()->setSectionResizeMode(
      QHeaderView::ResizeToContents);
  m_frameView->horizontalHeader()->setSectionResizeMode(
      6, QHeaderView::Stretch);  // Signals
  setCentralWidget(m_frameView);
}

void MainWindow::createDocks() {
  auto* dock = new QDockWidget(tr("Notifications"), this);
  dock->setObjectName(QStringLiteral("notificationsDock"));

  m_notificationModel = new NotificationModel(this);
  m_notificationProxy = new NotificationFilterProxyModel(this);
  m_notificationProxy->setSourceModel(m_notificationModel);

  m_notificationView = new QTableView(dock);
  m_notificationView->setModel(m_notificationProxy);
  m_notificationView->setSelectionBehavior(QAbstractItemView::SelectRows);
  m_notificationView->setAlternatingRowColors(true);
  m_notificationView->verticalHeader()->setVisible(false);
  m_notificationView->horizontalHeader()->setStretchLastSection(false);
  m_notificationView->horizontalHeader()->setSectionResizeMode(
      QHeaderView::ResizeToContents);
  m_notificationView->horizontalHeader()->setSectionResizeMode(
      NotificationModel::Message, QHeaderView::Stretch);

  auto* levelBox = new QComboBox(dock);
  levelBox->addItem(tr("All notifications"));
  levelBox->addItem(tr("Warnings and errors"));
  levelBox->addItem(tr("Errors only"));
  connect(levelBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int index) {
            if (index == 1) {
              m_notificationProxy->setMinimumLevel(NotificationLevel::Warning);
            } else if (index == 2) {
              m_notificationProxy->setMinimumLevel(NotificationLevel::Error);
            } else {
              m_notificationProxy->setMinimumLevel(NotificationLevel::Info);
            }
          });

  auto* container = new QWidget(dock);
  auto* layout = new QVBoxLayout(container);
  auto* top = new QHBoxLayout;
  top->addWidget(new QLabel(tr("Show:"), container));
  top->addWidget(levelBox);
  top->addStretch();
  layout->addLayout(top);
  layout->addWidget(m_notificationView);

  dock->setWidget(container);
  addDockWidget(Qt::BottomDockWidgetArea, dock);
}

void MainWindow::readSettings() {
  QSettings settings;
  const QByteArray geometry = settings.value(QStringLiteral("window/geometry"))
                                  .toByteArray();
  if (!geometry.isEmpty()) {
    restoreGeometry(geometry);
  }
  const QByteArray state = settings.value(QStringLiteral("window/state"))
                               .toByteArray();
  if (!state.isEmpty()) {
    restoreState(state);
  }
  m_lastDirectory =
      settings.value(QStringLiteral("paths/lastDirectory")).toString();
  const double speed =
      settings.value(QStringLiteral("replay/speed"), 1.0).toDouble();
  m_replaySpeed = speed > 0.0 ? speed : 1.0;
  m_recentTraces =
      settings.value(QStringLiteral("files/recentTraces")).toStringList();
  rebuildRecentMenu();
}

void MainWindow::writeSettings() {
  QSettings settings;
  settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
  settings.setValue(QStringLiteral("window/state"), saveState());
  settings.setValue(QStringLiteral("paths/lastDirectory"), m_lastDirectory);
  settings.setValue(QStringLiteral("replay/speed"), m_replaySpeed);
  settings.setValue(QStringLiteral("files/recentTraces"), m_recentTraces);
}

void MainWindow::addRecentTrace(const QString& path) {
  const QString absolute = QFileInfo(path).absoluteFilePath();
  m_recentTraces.removeAll(absolute);
  m_recentTraces.prepend(absolute);
  while (m_recentTraces.size() > 5) {
    m_recentTraces.removeLast();
  }
  m_lastDirectory = QFileInfo(absolute).absolutePath();
  rebuildRecentMenu();
}

void MainWindow::rebuildRecentMenu() {
  if (m_recentMenu == nullptr) {
    return;
  }
  m_recentMenu->clear();
  if (m_recentTraces.isEmpty()) {
    QAction* empty = m_recentMenu->addAction(tr("(empty)"));
    empty->setEnabled(false);
    return;
  }
  for (const QString& path : m_recentTraces) {
    QAction* action = m_recentMenu->addAction(path);
    connect(action, &QAction::triggered, this,
            [this, path]() { openTraceFile(path); });
  }
}

void MainWindow::closeEvent(QCloseEvent* event) {
  writeSettings();
  QMainWindow::closeEvent(event);
}

bool MainWindow::openDatabaseFile(const QString& path) {
  auto database = std::make_unique<nba::db::Database>();
  std::string error;
  if (!nba::db::loadDbf(path.toStdString(), *database, &error)) {
    appendNotification(
        tr("Database error: %1").arg(QString::fromStdString(error)),
        NotificationLevel::Error);
    return false;
  }

  const std::size_t message_count = database->messages.size();
  m_database = std::move(database);
  m_frameModel->setDatabase(m_database.get());
  m_lastDirectory = QFileInfo(path).absolutePath();
  appendNotification(
      tr("Loaded database %1 (%2 messages)")
          .arg(path)
          .arg(static_cast<qulonglong>(message_count)));
  return true;
}

bool MainWindow::openTraceFile(const QString& path, double speed) {
  stopActiveSource();
  stopReplay();
  if (m_demoTimer != nullptr) {
    m_demoTimer->stop();
  }
#if defined(NBA_HAS_SOCKETCAN)
  if (m_socketcan) {
    m_socketcan->close();
    m_socketcan.reset();
  }
#endif

  std::vector<nba::bus::CanFrame> frames;
  std::string error;
  if (!nba::io::loadTrace(path.toStdString(), frames, &error)) {
    appendNotification(
        tr("Trace error: %1").arg(QString::fromStdString(error)),
        NotificationLevel::Error);
    return false;
  }
  if (frames.empty()) {
    appendNotification(tr("Trace contains no frames: %1").arg(path),
                           NotificationLevel::Warning);
    return false;
  }

  const std::size_t frame_count = frames.size();
  addRecentTrace(path);
  m_replaySpeed = speed > 0.0 ? speed : 1.0;
  m_replay = std::make_unique<nba::replay::Replay>(std::move(frames));
  m_replay->setSpeed(m_replaySpeed);
  m_replay->setFrameHandler([this](const nba::bus::CanFrame& frame) {
    QMetaObject::invokeMethod(
        this, [this, frame]() { appendFrame(frame); }, Qt::QueuedConnection);
  });
  m_replay->setFinishedHandler([this]() {
    QMetaObject::invokeMethod(
        this, [this]() { appendNotification(tr("Replay finished.")); },
        Qt::QueuedConnection);
  });

  appendNotification(tr("Replaying %1 (%2 frames)")
                         .arg(path)
                         .arg(static_cast<qulonglong>(frame_count)));
  m_replay->play();
  if (m_replay->isRunning()) {
    m_activeSource = m_replay.get();
  }
  return true;
}

void MainWindow::stopReplay() {
  if (m_replay) {
    if (m_activeSource == m_replay.get()) {
      m_activeSource = nullptr;
    }
    m_replay->stop();
    m_replay.reset();
  }
}

void MainWindow::setReplaySpeed(double speed) {
  m_replaySpeed = speed > 0.0 ? speed : 1.0;
  if (m_replay) {
    m_replay->setSpeed(m_replaySpeed);
  }
}

void MainWindow::pauseReplay() {
  if (!m_replay) {
    return;
  }
  if (m_replay->isPaused()) {
    m_replay->resume();
    appendNotification(tr("Replay resumed."));
  } else {
    m_replay->pause();
    appendNotification(tr("Replay paused."));
  }
}

void MainWindow::stepReplay() {
  if (m_replay) {
    m_replay->step();
  }
}

void MainWindow::skipReplay() {
  if (m_replay) {
    m_replay->skip();
  }
}

void MainWindow::stopActiveSource() {
  if (m_activeSource != nullptr) {
    m_activeSource->stop();
    m_activeSource = nullptr;
  }
}

bool MainWindow::connectSocketCan(const QString& interface) {
#if defined(NBA_HAS_SOCKETCAN)
  stopActiveSource();
  stopReplay();
  if (m_demoTimer != nullptr) {
    m_demoTimer->stop();
  }
  if (m_socketcan) {
    m_socketcan->close();
    m_socketcan.reset();
  }

  auto driver = std::make_unique<nba::drivers::SocketCanDriver>();
  driver->setFrameHandler([this](const nba::bus::CanFrame& frame) {
    QMetaObject::invokeMethod(
        this, [this, frame]() { appendFrame(frame); }, Qt::QueuedConnection);
  });

  nba::bus::CanChannelConfig config;
  config.interface_name = interface.toStdString();
  config.receive_own_messages = true;
  if (!driver->open(config)) {
    appendNotification(
        tr("SocketCAN error on %1: %2")
            .arg(interface, QString::fromStdString(driver->lastError())),
        NotificationLevel::Error);
    return false;
  }

  m_socketcan = std::move(driver);
  m_activeSource = m_socketcan.get();
  appendNotification(tr("Connected to %1.").arg(interface));
  return true;
#else
  Q_UNUSED(interface);
  appendNotification(tr("SocketCAN support is not built."),
                          NotificationLevel::Warning);
  return false;
#endif
}

bool MainWindow::startLogging(const QString& path) {
  stopLogging();
  auto writer = nba::io::createTraceWriter(path.toStdString());
  std::string error;
  if (!writer->start(path.toStdString(), &error)) {
    appendNotification(
        tr("Logging error: %1").arg(QString::fromStdString(error)),
        NotificationLevel::Error);
    return false;
  }
  m_logger = std::move(writer);
  appendNotification(tr("Logging to %1.").arg(path));
  return true;
}

void MainWindow::stopLogging() {
  if (!m_logger) {
    return;
  }
  const std::uint64_t count = m_logger->frameCount();
  m_logger->stop();
  m_logger.reset();
  appendNotification(
      tr("Logging stopped (%1 frames).").arg(static_cast<qulonglong>(count)));
}

void MainWindow::openFilterDialog() {
  FilterDialog dialog(this);
  dialog.setFilter(m_filter, m_filterLogging);
  if (dialog.exec() != QDialog::Accepted) {
    return;
  }
  m_filter = dialog.filter();
  m_filterLogging = dialog.applyToLogging();
  m_frameModel->clear();
  appendNotification(m_filter.isActive()
                         ? tr("Filter applied; frame view cleared.")
                         : tr("Filter disabled; frame view cleared."));
}

void MainWindow::startSimulation() {
  m_simulation = std::make_unique<nba::drivers::SimulationDriver>();
  m_simulation->setFrameHandler([this](const nba::bus::CanFrame& frame) {
    // The driver calls this from its own thread; hop to the GUI thread.
    QMetaObject::invokeMethod(
        this, [this, frame]() { appendFrame(frame); }, Qt::QueuedConnection);
  });

  nba::bus::CanChannelConfig config;
  config.interface_name = "simulation";
  if (!m_simulation->open(config)) {
    appendNotification(
        tr("Simulation failed: %1")
            .arg(QString::fromStdString(m_simulation->lastError())),
        NotificationLevel::Error);
    return;
  }

  m_activeSource = m_simulation.get();
  m_demoTimer = new QTimer(this);
  m_demoTimer->setInterval(500);
  connect(m_demoTimer, &QTimer::timeout, this, [this]() {
    nba::bus::CanFrame frame;
    frame.id = 0x100 + (m_demoCounter % 4);
    frame.dlc = 8;
    for (std::uint8_t i = 0; i < frame.dlc; ++i) {
      frame.data[i] = static_cast<std::uint8_t>((m_demoCounter * 7) + i);
    }
    m_simulation->send(frame);
    ++m_demoCounter;
  });
  m_demoTimer->start();

  appendNotification(tr("Simulation bus started."));
}

void MainWindow::appendFrame(const nba::bus::CanFrame& frame) {
  const bool accepted = m_filter.accepts(frame);

  if (m_logger && (!m_filterLogging || accepted)) {
    std::string error;
    if (!m_logger->write(frame, &error)) {
      appendNotification(
          tr("Logging error: %1").arg(QString::fromStdString(error)),
          NotificationLevel::Error);
      stopLogging();
    }
  }

  if (!accepted) {
    return;
  }

  m_frameModel->appendFrame(frame);
  m_frameView->scrollToBottom();
  statusBar()->showMessage(
      tr("%1 frames").arg(static_cast<qulonglong>(m_frameModel->totalFrames())));
}

void MainWindow::appendNotification(const QString& text,
                                    NotificationLevel level) {
  m_notificationModel->append(level, text);
  m_notificationView->scrollToBottom();
}
