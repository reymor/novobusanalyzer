#include <QApplication>
#include <QPixmap>
#include <QStandardPaths>
#include <QString>
#include <QTimer>

#include <cstdlib>
#include <cstring>

#include "MainWindow.h"

int main(int argc, char* argv[]) {
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("NovoBusAnalyzer"));
  QApplication::setOrganizationName(QStringLiteral("NovoBusAnalyzer"));

  bool selfTest = false;
  int frameTarget = 0;
  QString screenshotPath;
  QString tracePath;
  QString databasePath;
  QString interfaceName;
  QString logPath;
  double replaySpeed = 1.0;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--self-test") == 0) {
      selfTest = true;
    } else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
      frameTarget = std::atoi(argv[++i]);
    } else if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) {
      screenshotPath = QString::fromLocal8Bit(argv[++i]);
    } else if (std::strcmp(argv[i], "--trace") == 0 && i + 1 < argc) {
      tracePath = QString::fromLocal8Bit(argv[++i]);
    } else if (std::strcmp(argv[i], "--database") == 0 && i + 1 < argc) {
      databasePath = QString::fromLocal8Bit(argv[++i]);
    } else if (std::strcmp(argv[i], "--interface") == 0 && i + 1 < argc) {
      interfaceName = QString::fromLocal8Bit(argv[++i]);
    } else if (std::strcmp(argv[i], "--log") == 0 && i + 1 < argc) {
      logPath = QString::fromLocal8Bit(argv[++i]);
    } else if (std::strcmp(argv[i], "--speed") == 0 && i + 1 < argc) {
      replaySpeed = std::atof(argv[++i]);
    }
  }

  if (selfTest || frameTarget > 0 || !screenshotPath.isEmpty()) {
    // Keep CTest runs away from the user's real settings.
    QStandardPaths::setTestModeEnabled(true);
  }

  MainWindow window;
  window.show();
  if (!databasePath.isEmpty()) {
    window.openDatabaseFile(databasePath);
  }
  if (!logPath.isEmpty()) {
    window.startLogging(logPath);
  }
  if (!tracePath.isEmpty()) {
    window.openTraceFile(tracePath, replaySpeed);
  }
  if (!interfaceName.isEmpty()) {
    window.connectSocketCan(interfaceName);
  }

  if (!screenshotPath.isEmpty()) {
    // Let the simulation deliver a few frames before capturing.
    QTimer::singleShot(1200, &app, [&]() {
      if (!window.grab().save(screenshotPath)) {
        app.exit(1);
        return;
      }
      app.exit(0);
    });
    return app.exec();
  }

  if (selfTest) {
    // Used by CTest with the offscreen platform plugin: construct, show and
    // process events once, then exit successfully.
    app.processEvents();
    return 0;
  }

  if (frameTarget > 0) {
    // Headless end-to-end check: wait until the simulation driver has
    // delivered `frameTarget` frames to the model, then exit.
    QTimer poll;
    poll.setInterval(50);
    QObject::connect(&poll, &QTimer::timeout, &app, [&]() {
      if (window.frameCount() >= frameTarget) {
        app.exit(0);
      }
    });
    QTimer::singleShot(5000, &app, [&]() { app.exit(1); });
    poll.start();
    return app.exec();
  }

  return app.exec();
}
