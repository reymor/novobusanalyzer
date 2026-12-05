#ifndef NBA_IMGUI_APP_APP_H_
#define NBA_IMGUI_APP_APP_H_

#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "FileDialog.h"
#include "nba/bus/frame_source.h"
#include "nba/db/database.h"
#include "nba/filter/can_filter.h"
#include "nba/ig/ig.h"
#include "nba/io/trace_writer.h"
#include "nba/project/project.h"
#include "nba/trace/frame_store.h"
#include "nba/uds/uds.h"

union SDL_Event;

namespace nba::drivers {
class SimulationDriver;
#if defined(NBA_HAS_SOCKETCAN)
class SocketCanDriver;
#endif
}  // namespace nba::drivers

namespace nba::bus {
class ICanDriver;
}

namespace nba::replay {
class Replay;
}

enum class NotificationLevel {
  Info = 0,
  Warning,
  Error,
};

struct Notification {
  std::string time;
  NotificationLevel level = NotificationLevel::Info;
  std::string text;
};

class App {
 public:
  App();
  ~App();

  App(const App&) = delete;
  App& operator=(const App&) = delete;

  void handleEvent(const SDL_Event& event);
  void draw();

  bool quitRequested() const { return quit_; }

  void loadDatabase(const std::string& path);
  void loadTrace(const std::string& path, double speed = 1.0);
  void connectSocketCan(const std::string& interface);
  void startSimulation();
  bool startLogging(const std::string& path);
  void stopLogging();
  void setGraphVisible(bool visible) { show_graph_ = visible; }
  void setIgVisible(bool visible) { show_ig_ = visible; }
  void setDiagnosticsVisible(bool visible) { show_diagnostics_ = visible; }
  void sendRawDiagnostic(const std::string& hex);
  void addDatabaseMessageToIg(int index);
  void enableLastIgMessage();
  void saveProject(const std::string& path);
  void loadProject(const std::string& path);
  void expandAllMessages();

 private:
  struct Config {
    std::string last_directory;
    std::vector<std::string> recent_traces;
    double replay_speed = 1.0;
  };

  void loadConfig();
  void saveConfig();
  std::string configPath() const;

  void drawMenuBar();
  void drawMainArea();
  void drawFrameTable();
  void drawNotifications();
  void drawSignalGraph();
  void drawIgWindow();
  void drawDiagnostics();
  void drawFilterDialog();
  void drawAboutDialog();
  void drawDemoTraffic();

  void stopActiveSource();
  void stopReplay();
  void addRecentTrace(const std::string& path);
  void notify(NotificationLevel level, const std::string& text);
  void drainNotifications();

  void openDatabaseDialog();
  void openTraceDialog();
  void startLoggingDialog();
  void openProjectDialog();
  void saveProjectDialog();
  void applyFilter();
  void rebuildVisibleFrames();
  void rebuildDisplayRows(bool filters_active);
  void rebuildGraph();
  void sendIgMessage(nba::ig::Message& message);

  struct DiagItem {
    std::string group;
    std::string name;
    std::vector<std::uint8_t> request;
    std::string value;
    std::string unit;
    int cycle_ms = 0;
    bool cycle = false;
    std::uint64_t last_send_ms = 0;
  };
  struct DiagTrace {
    std::string time;
    std::string feature;
    std::string message;
    std::string content;
  };

  void initDiagnostics();
  void sendDiagItem(int index);
  void handleUdsResponse(const nba::uds::Response& response);
  void addDiagTrace(const std::string& feature, const std::string& message,
                    const std::string& content);
  void selectDiagItem(int index);
  nba::project::Project currentProject() const;
  void applyProject(const nba::project::Project& project);

  nba::trace::FrameStore frames_;
  nba::db::Database database_;
  bool has_database_ = false;
  std::string database_name_;

  std::unique_ptr<nba::drivers::SimulationDriver> simulation_;
#if defined(NBA_HAS_SOCKETCAN)
  std::unique_ptr<nba::drivers::SocketCanDriver> socketcan_;
#endif
  std::unique_ptr<nba::replay::Replay> replay_;
  nba::bus::IFrameSource* active_source_ = nullptr;
  std::unique_ptr<nba::io::ITraceWriter> logger_;
  std::string log_path_;

  nba::filter::CanFilter filter_;
  bool filter_logging_ = false;
  char filter_text_[256] = {};
  int filter_mode_ = 0;
  int filter_revision_ = 0;
  std::string filter_cache_;
  std::vector<std::size_t> visible_;

  std::set<std::uint64_t> expanded_;
  std::vector<std::pair<std::size_t, int>> display_rows_;
  std::string rows_cache_;
  std::uint64_t rows_rebuild_ticks_ = 0;

  std::mutex notifications_mutex_;
  std::deque<Notification> pending_notifications_;
  std::deque<Notification> notifications_;
  int notification_level_filter_ = 0;

  Config config_;
  FileDialog file_dialog_;

  std::string source_name_ = "none";
  std::string database_path_;
  std::string trace_path_;
  std::string interface_name_;
  std::string project_path_;
  nba::bus::ICanDriver* tx_driver_ = nullptr;
  std::vector<nba::ig::Message> ig_messages_;
  int ig_selected_ = -1;
  int ig_add_index_ = 0;
  bool show_diagnostics_ = false;
  nba::uds::Client uds_;
  std::vector<DiagItem> diag_items_;
  std::deque<DiagTrace> diag_trace_;
  int diag_selected_ = -1;
  int diag_pending_item_ = -1;
  char diag_request_edit_[512] = {};
  int diag_req_id_ = 0x7E0;
  int diag_resp_id_ = 0x7E8;
  bool diag_extended_id_ = false;
  int diag_p2_ms_ = 1000;
  int diag_stmin_ms_ = 0;
  int diag_block_size_ = 0;
  bool diag_tester_present_ = false;
  bool quit_ = false;
  bool show_about_ = false;
  bool show_filter_ = false;
  bool show_graph_ = false;
  bool show_ig_ = false;
  bool auto_scroll_ = true;

  std::uint64_t last_filter_rebuild_ticks_ = 0;
  std::uint64_t last_demo_ticks_ = 0;
  std::uint32_t demo_counter_ = 0;

  int graph_message_index_ = -1;
  int graph_signal_index_ = -1;
  std::vector<std::pair<double, double>> graph_points_;
  std::string graph_cache_;
  std::uint64_t graph_rebuild_ticks_ = 0;
  std::uint64_t graph_total_ = 0;
};

#endif  // NBA_IMGUI_APP_APP_H_
