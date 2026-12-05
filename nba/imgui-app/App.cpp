#include "App.h"

#include <SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "nba/bus/can_driver.h"
#include "nba/io/trace_reader.h"
#include "nba/replay/replay.h"
#include "simulation_driver.h"

#if defined(NBA_HAS_SOCKETCAN)
#include "socketcan_driver.h"
#endif

namespace {

std::string nowTime() {
  std::time_t now = std::time(nullptr);
  std::tm local {};
#if defined(_WIN32)
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  char buffer[16] = {};
  std::strftime(buffer, sizeof(buffer), "%H:%M:%S", &local);
  return buffer;
}

std::string filenameOf(const std::string& path) {
  return std::filesystem::path(path).filename().string();
}

std::string parentOf(const std::string& path) {
  return std::filesystem::path(path).parent_path().string();
}

std::string uppercase(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) {
                   return static_cast<char>(std::toupper(c));
                 });
  return text;
}

std::string frameIdText(const nba::bus::CanFrame& frame) {
  char buffer[24];
  std::snprintf(buffer, sizeof(buffer), "0x%0*X",
                frame.isExtended() ? 8 : 3, frame.id);
  return buffer;
}

bool idMatches(const nba::bus::CanFrame& frame, const std::string& filter) {
  if (filter.empty()) {
    return true;
  }
  return uppercase(frameIdText(frame)).find(uppercase(filter)) !=
         std::string::npos;
}

std::vector<std::string> splitTokens(const std::string& text) {
  std::vector<std::string> tokens;
  std::string current;
  for (char character : text) {
    if (character == ',' || character == ';' ||
        std::isspace(static_cast<unsigned char>(character)) != 0) {
      if (!current.empty()) {
        tokens.push_back(current);
        current.clear();
      }
    } else {
      current.push_back(character);
    }
  }
  if (!current.empty()) {
    tokens.push_back(current);
  }
  return tokens;
}

std::vector<nba::filter::CanFilterRule> parseFilterRules(
    const std::string& text) {
  std::vector<nba::filter::CanFilterRule> rules;
  for (std::string token : splitTokens(text)) {
    bool extended = !token.empty() &&
                    (token.back() == 'x' || token.back() == 'X');
    if (extended) {
      token.pop_back();
    }
    if (token.size() > 2 && token[0] == '0' &&
        (token[1] == 'x' || token[1] == 'X')) {
      token.erase(0, 2);
    }
    if (token.empty()) {
      continue;
    }
    char* end = nullptr;
    const unsigned long id = std::strtoul(token.c_str(), &end, 16);
    if (end == nullptr || *end != '\0') {
      continue;
    }
    if (id > 0x7FFU) {
      extended = true;
    }
    nba::filter::CanFilterRule rule;
    rule.id = static_cast<std::uint32_t>(id);
    rule.extended = extended;
    rule.mask = extended ? 0x1FFFFFFFU : 0x7FFU;
    rules.push_back(rule);
  }
  return rules;
}

const char* levelName(NotificationLevel level) {
  switch (level) {
    case NotificationLevel::Info:
      return "Info";
    case NotificationLevel::Warning:
      return "Warning";
    case NotificationLevel::Error:
      return "Error";
  }
  return "Info";
}

ImVec4 levelColor(NotificationLevel level) {
  switch (level) {
    case NotificationLevel::Info:
      return ImVec4(0.85F, 0.85F, 0.85F, 1.0F);
    case NotificationLevel::Warning:
      return ImVec4(0.90F, 0.65F, 0.15F, 1.0F);
    case NotificationLevel::Error:
      return ImVec4(0.90F, 0.30F, 0.30F, 1.0F);
  }
  return ImVec4(1, 1, 1, 1);
}

}  // namespace

App::App() {
  loadConfig();
  frames_.setMaximumRows(200000);
  startSimulation();
  notify(NotificationLevel::Info, "Novo Bus Analyzer started.");
}

App::~App() {
  stopLogging();
  stopActiveSource();
  stopReplay();
  saveConfig();
}

void App::handleEvent(const SDL_Event& event) {
  if (event.type == SDL_QUIT) {
    quit_ = true;
  } else if (event.type == SDL_WINDOWEVENT &&
             event.window.event == SDL_WINDOWEVENT_CLOSE) {
    quit_ = true;
  }
}

std::string App::configPath() const {
  char* pref = SDL_GetPrefPath("NovoBusAnalyzer", "NovoBusAnalyzer");
  std::string directory = pref != nullptr ? pref : "./";
  if (pref != nullptr) {
    SDL_free(pref);
  }
  return directory + "config.ini";
}

void App::loadConfig() {
  std::ifstream file(configPath());
  if (!file.is_open()) {
    return;
  }
  std::string line;
  while (std::getline(file, line)) {
    const std::size_t equals = line.find('=');
    if (equals == std::string::npos) {
      continue;
    }
    const std::string key = line.substr(0, equals);
    const std::string value = line.substr(equals + 1);
    if (key == "last_directory") {
      config_.last_directory = value;
    } else if (key == "replay_speed") {
      const double speed = std::atof(value.c_str());
      config_.replay_speed = speed > 0.0 ? speed : 1.0;
    } else if (key == "recent" && !value.empty() &&
               config_.recent_traces.size() < 5) {
      config_.recent_traces.push_back(value);
    }
  }
}

void App::saveConfig() {
  std::ofstream file(configPath());
  if (!file.is_open()) {
    return;
  }
  file << "last_directory=" << config_.last_directory << '\n';
  file << "replay_speed=" << config_.replay_speed << '\n';
  for (const auto& path : config_.recent_traces) {
    file << "recent=" << path << '\n';
  }
}

void App::notify(NotificationLevel level, const std::string& text) {
  Notification notification;
  notification.time = nowTime();
  notification.level = level;
  notification.text = text;
  std::lock_guard<std::mutex> lock(notifications_mutex_);
  pending_notifications_.push_back(std::move(notification));
}

void App::drainNotifications() {
  std::deque<Notification> batch;
  {
    std::lock_guard<std::mutex> lock(notifications_mutex_);
    batch.swap(pending_notifications_);
  }
  for (auto& notification : batch) {
    notifications_.push_back(std::move(notification));
  }
  while (notifications_.size() > 2000) {
    notifications_.pop_front();
  }
}

void App::stopActiveSource() {
  if (active_source_ != nullptr) {
    active_source_->stop();
    active_source_ = nullptr;
  }
  source_name_ = "none";
}

void App::stopReplay() {
  if (replay_) {
    if (active_source_ == replay_.get()) {
      active_source_ = nullptr;
    }
    replay_->stop();
    replay_.reset();
  }
}

void App::startSimulation() {
  stopActiveSource();
  stopReplay();
  if (simulation_) {
    simulation_->close();
    simulation_.reset();
  }

  simulation_ = std::make_unique<nba::drivers::SimulationDriver>();
  simulation_->setFrameHandler(
      [this](const nba::bus::CanFrame& frame) { frames_.push(frame); });

  nba::bus::CanChannelConfig config;
  config.interface_name = "simulation";
  if (!simulation_->open(config)) {
    notify(NotificationLevel::Error,
           "Simulation failed: " + simulation_->lastError());
    simulation_.reset();
    return;
  }

  active_source_ = simulation_.get();
  source_name_ = "simulation";
  last_demo_ticks_ = SDL_GetTicks64();
  notify(NotificationLevel::Info, "Simulation bus started.");
}

void App::loadDatabase(const std::string& path) {
  nba::db::Database database;
  std::string error;
  if (!nba::db::loadDbf(path, database, &error)) {
    notify(NotificationLevel::Error, "Database error: " + error);
    return;
  }
  database_ = std::move(database);
  has_database_ = true;
  frames_.setDatabase(&database_);
  database_name_ = filenameOf(path);
  config_.last_directory = parentOf(path);
  saveConfig();
  notify(NotificationLevel::Info,
         "Loaded database " + database_name_ + " (" +
             std::to_string(database_.messages.size()) + " messages).");
}

void App::addRecentTrace(const std::string& path) {
  const std::string absolute = std::filesystem::absolute(path).string();
  auto& recent = config_.recent_traces;
  recent.erase(std::remove(recent.begin(), recent.end(), absolute),
               recent.end());
  recent.insert(recent.begin(), absolute);
  if (recent.size() > 5) {
    recent.resize(5);
  }
  config_.last_directory = parentOf(absolute);
  saveConfig();
}

void App::loadTrace(const std::string& path, double speed) {
  std::vector<nba::bus::CanFrame> loaded;
  std::string error;
  if (!nba::io::loadTrace(path, loaded, &error)) {
    notify(NotificationLevel::Error, "Trace error: " + error);
    return;
  }
  if (loaded.empty()) {
    notify(NotificationLevel::Warning, "Trace contains no frames.");
    return;
  }

  stopActiveSource();
  stopReplay();
  frames_.clear();
  visible_.clear();
  filter_cache_.clear();

  replay_ = std::make_unique<nba::replay::Replay>(std::move(loaded));
  const double use_speed = speed > 0.0 ? speed : config_.replay_speed;
  replay_->setSpeed(use_speed);
  replay_->setFrameHandler(
      [this](const nba::bus::CanFrame& frame) { frames_.push(frame); });
  replay_->setFinishedHandler([this]() {
    notify(NotificationLevel::Info, "Replay finished.");
  });
  if (!replay_->play()) {
    notify(NotificationLevel::Error, "Cannot start replay.");
    replay_.reset();
    return;
  }

  active_source_ = replay_.get();
  source_name_ = "replay";
  config_.replay_speed = use_speed;
  addRecentTrace(path);
  notify(NotificationLevel::Info, "Replaying " + filenameOf(path));
}

void App::connectSocketCan(const std::string& interface) {
#if defined(NBA_HAS_SOCKETCAN)
  stopActiveSource();
  stopReplay();
  if (socketcan_) {
    socketcan_->close();
    socketcan_.reset();
  }

  auto driver = std::make_unique<nba::drivers::SocketCanDriver>();
  driver->setFrameHandler(
      [this](const nba::bus::CanFrame& frame) { frames_.push(frame); });

  nba::bus::CanChannelConfig config;
  config.interface_name = interface;
  config.loopback = true;
  config.receive_own_messages = true;
  if (!driver->open(config)) {
    notify(NotificationLevel::Error,
           "SocketCAN error on " + interface + ": " + driver->lastError());
    return;
  }

  socketcan_ = std::move(driver);
  active_source_ = socketcan_.get();
  source_name_ = "socketcan:" + interface;
  notify(NotificationLevel::Info, "Connected to " + interface + ".");
#else
  (void)interface;
  notify(NotificationLevel::Warning, "SocketCAN support is not built.");
#endif
}

bool App::startLogging(const std::string& path) {
  stopLogging();
  auto writer = nba::io::createTraceWriter(path);
  std::string error;
  if (!writer->start(path, &error)) {
    notify(NotificationLevel::Error, "Logging error: " + error);
    return false;
  }
  logger_ = std::move(writer);
  log_path_ = path;
  config_.last_directory = parentOf(path);
  saveConfig();
  notify(NotificationLevel::Info, "Logging to " + filenameOf(path) + ".");
  return true;
}

void App::stopLogging() {
  if (!logger_) {
    return;
  }
  const std::uint64_t count = logger_->frameCount();
  logger_->stop();
  logger_.reset();
  notify(NotificationLevel::Info,
         "Logging stopped (" + std::to_string(count) + " frames).");
}

void App::openDatabaseDialog() {
  file_dialog_.open(
      "Open database", false, {".dbf"}, config_.last_directory,
      [this](const std::string& path) { loadDatabase(path); });
}

void App::openTraceDialog() {
  file_dialog_.open(
      "Open trace", false, {".asc", ".blf"}, config_.last_directory,
      [this](const std::string& path) {
        loadTrace(path, config_.replay_speed);
      });
}

void App::startLoggingDialog() {
  file_dialog_.open(
      "Start logging", true, {".asc", ".blf"}, config_.last_directory,
      [this](const std::string& path) { startLogging(path); });
}

void App::applyFilter() {
  if (filter_mode_ == 0) {
    filter_.clear();
  } else {
    filter_.setMode(filter_mode_ == 1
                        ? nba::filter::CanFilter::Mode::Include
                        : nba::filter::CanFilter::Mode::Exclude);
    filter_.setRules(parseFilterRules(filter_text_));
  }
  ++filter_revision_;
  filter_cache_.clear();
  visible_.clear();
}

void App::rebuildVisibleFrames() {
  const std::string cache = std::string(filter_text_) + "|" +
                            std::to_string(filter_revision_) + "|" +
                            std::to_string(frames_.totalFrames());
  if (cache == filter_cache_) {
    return;
  }
  filter_cache_ = cache;
  visible_.clear();
  for (std::size_t i = 0; i < frames_.size(); ++i) {
    const auto& frame = frames_.at(i);
    if (!filter_.accepts(frame) || !idMatches(frame, filter_text_)) {
      continue;
    }
    visible_.push_back(i);
  }
}

void App::drawDemoTraffic() {
  if (simulation_ == nullptr || active_source_ != simulation_.get() ||
      !simulation_->isOpen()) {
    return;
  }
  const Uint64 now = SDL_GetTicks64();
  if (now - last_demo_ticks_ < 500) {
    return;
  }
  last_demo_ticks_ = now;

  nba::bus::CanFrame frame;
  frame.id = 0x100 + (demo_counter_ % 4);
  frame.dlc = 8;
  for (std::uint8_t i = 0; i < frame.dlc; ++i) {
    frame.data[i] = static_cast<std::uint8_t>((demo_counter_ * 7) + i);
  }
  simulation_->send(frame);
  ++demo_counter_;
}

void App::drawMenuBar() {
  if (!ImGui::BeginMainMenuBar()) {
    return;
  }

  if (ImGui::BeginMenu("File")) {
    if (ImGui::MenuItem("Open database...")) {
      openDatabaseDialog();
    }
    if (ImGui::MenuItem("Open trace...")) {
      openTraceDialog();
    }
    if (ImGui::BeginMenu("Open recent trace")) {
      if (config_.recent_traces.empty()) {
        ImGui::MenuItem("(empty)", nullptr, false, false);
      } else {
        for (const auto& path : config_.recent_traces) {
          if (ImGui::MenuItem(filenameOf(path).c_str())) {
            loadTrace(path, config_.replay_speed);
          }
        }
      }
      ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Start logging...")) {
      startLoggingDialog();
    }
    if (ImGui::MenuItem("Stop logging", nullptr, false, logger_ != nullptr)) {
      stopLogging();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Exit")) {
      quit_ = true;
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Bus")) {
    if (ImGui::MenuItem("Simulation")) {
      startSimulation();
    }
#if defined(NBA_HAS_SOCKETCAN)
    if (ImGui::BeginMenu("Connect SocketCAN")) {
      const auto interfaces = nba::bus::listCanInterfaces();
      if (interfaces.empty()) {
        ImGui::MenuItem("(no interfaces)", nullptr, false, false);
      } else {
        for (const auto& name : interfaces) {
          if (ImGui::MenuItem(name.c_str())) {
            connectSocketCan(name);
          }
        }
      }
      ImGui::EndMenu();
    }
#endif
    if (ImGui::MenuItem("Disconnect", nullptr, false,
                        active_source_ != nullptr)) {
      stopActiveSource();
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Replay")) {
    const bool has_replay = replay_ != nullptr;
    const char* pause_label =
        has_replay && replay_->isPaused() ? "Resume" : "Pause";
    if (ImGui::MenuItem(pause_label, nullptr, false, has_replay)) {
      if (replay_->isPaused()) {
        replay_->resume();
      } else {
        replay_->pause();
      }
    }
    if (ImGui::MenuItem("Step", nullptr, false, has_replay)) {
      replay_->step();
    }
    if (ImGui::MenuItem("Skip", nullptr, false, has_replay)) {
      replay_->skip();
    }
    if (ImGui::MenuItem("Stop", nullptr, false, has_replay)) {
      stopReplay();
    }
    if (ImGui::BeginMenu("Speed")) {
      for (double speed : {0.5, 1.0, 2.0, 5.0, 10.0}) {
        char label[16];
        std::snprintf(label, sizeof(label), "%gx", speed);
        if (ImGui::MenuItem(label, nullptr, false, has_replay)) {
          replay_->setSpeed(speed);
          config_.replay_speed = speed;
        }
      }
      ImGui::EndMenu();
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("View")) {
    if (ImGui::MenuItem("Message filter...")) {
      show_filter_ = true;
    }
    ImGui::MenuItem("Auto-scroll", nullptr, &auto_scroll_);
    if (ImGui::MenuItem("Clear frames")) {
      frames_.clear();
      visible_.clear();
      filter_cache_.clear();
    }
    if (ImGui::MenuItem("Clear notifications")) {
      notifications_.clear();
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Help")) {
    if (ImGui::MenuItem("About")) {
      show_about_ = true;
    }
    ImGui::EndMenu();
  }

  ImGui::EndMainMenuBar();
}

void App::drawFrameTable() {
  ImGui::SetNextItemWidth(220);
  ImGui::InputTextWithHint("##idfilter", "filter id (hex)", filter_text_,
                           sizeof(filter_text_));
  ImGui::SameLine();
  ImGui::Checkbox("Auto-scroll", &auto_scroll_);
  ImGui::SameLine();
  if (ImGui::Button("Filter...")) {
    show_filter_ = true;
  }
  ImGui::SameLine();
  if (ImGui::Button("Clear")) {
    frames_.clear();
    visible_.clear();
    filter_cache_.clear();
  }
  ImGui::SameLine();
  ImGui::Text("%zu / %llu", frames_.size(),
              static_cast<unsigned long long>(frames_.totalFrames()));

  rebuildVisibleFrames();

  const ImGuiTableFlags flags =
      ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
      ImGuiTableFlags_BordersOuter | ImGuiTableFlags_Resizable |
      ImGuiTableFlags_SizingStretchProp;
  if (ImGui::BeginTable("##frames", 8, flags)) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthStretch, 1.0F);
    ImGui::TableSetupColumn("Ch", ImGuiTableColumnFlags_WidthStretch, 0.4F);
    ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthStretch, 1.1F);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.1F);
    ImGui::TableSetupColumn("DLC", ImGuiTableColumnFlags_WidthStretch, 0.5F);
    ImGui::TableSetupColumn("Data", ImGuiTableColumnFlags_WidthStretch, 4.0F);
    ImGui::TableSetupColumn("Signals", ImGuiTableColumnFlags_WidthStretch,
                            3.0F);
    ImGui::TableSetupColumn("Dir", ImGuiTableColumnFlags_WidthStretch, 0.4F);
    ImGui::TableHeadersRow();

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(visible_.size()));
    while (clipper.Step()) {
      for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
        const std::size_t index = visible_[static_cast<std::size_t>(row)];
        const auto& frame = frames_.at(index);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(frames_.formatTime(index).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%u", frame.channel);
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(frames_.formatId(index).c_str());
        ImGui::TableNextColumn();
        const nba::db::Message* message = frames_.message(index);
        if (message != nullptr) {
          ImGui::TextUnformatted(message->name.c_str());
        }
        ImGui::TableNextColumn();
        ImGui::Text("%u", frame.length());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(frames_.formatData(index).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(frames_.formatSignals(index).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(
            frame.direction == nba::bus::CanDirection::Tx ? "Tx" : "Rx");
      }
    }

    if (auto_scroll_) {
      ImGui::SetScrollHereY(1.0F);
    }
    ImGui::EndTable();
  }

  if (visible_.empty()) {
    ImGui::TextDisabled("No frames match the current filter.");
  }
}

void App::drawNotifications() {
  const char* levels[] = {"All notifications", "Warnings and errors",
                          "Errors only"};
  ImGui::SetNextItemWidth(220);
  ImGui::Combo("##level", &notification_level_filter_, levels, 3);
  ImGui::SameLine();
  if (ImGui::Button("Clear notifications")) {
    notifications_.clear();
  }

  std::vector<std::size_t> visible;
  const int minimum = notification_level_filter_ == 2
                          ? static_cast<int>(NotificationLevel::Error)
                          : (notification_level_filter_ == 1
                                 ? static_cast<int>(NotificationLevel::Warning)
                                 : 0);
  for (std::size_t i = 0; i < notifications_.size(); ++i) {
    if (static_cast<int>(notifications_[i].level) >= minimum) {
      visible.push_back(i);
    }
  }

  const ImGuiTableFlags flags =
      ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
      ImGuiTableFlags_BordersOuter | ImGuiTableFlags_SizingStretchProp;
  if (ImGui::BeginTable("##notifications", 3, flags)) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthStretch, 0.7F);
    ImGui::TableSetupColumn("Level", ImGuiTableColumnFlags_WidthStretch, 0.7F);
    ImGui::TableSetupColumn("Message", ImGuiTableColumnFlags_WidthStretch,
                            6.0F);
    ImGui::TableHeadersRow();

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(visible.size()));
    while (clipper.Step()) {
      for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
        const Notification& notification =
            notifications_[visible[static_cast<std::size_t>(row)]];
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(notification.time.c_str());
        ImGui::TableNextColumn();
        ImGui::TextColored(levelColor(notification.level), "%s",
                           levelName(notification.level));
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(notification.text.c_str());
      }
    }
    if (auto_scroll_) {
      ImGui::SetScrollHereY(1.0F);
    }
    ImGui::EndTable();
  }
}

void App::drawMainArea() {
  const std::string database =
      has_database_ ? database_name_ : std::string("(none)");
  const std::string logging =
      logger_ ? filenameOf(log_path_) : std::string("off");
  ImGui::Text("Source: %s   Frames: %llu   DB: %s   Logging: %s   %.1f FPS",
              source_name_.c_str(),
              static_cast<unsigned long long>(frames_.totalFrames()),
              database.c_str(), logging.c_str(), ImGui::GetIO().Framerate);
  ImGui::Separator();

  const float available = ImGui::GetContentRegionAvail().y;
  const float notifications_height =
      std::min(220.0F, std::max(120.0F, available * 0.30F));
  const float frames_height =
      std::max(120.0F, available - notifications_height - 8.0F);

  ImGui::BeginChild("Frames", ImVec2(0, frames_height), ImGuiChildFlags_Borders);
  drawFrameTable();
  ImGui::EndChild();

  ImGui::BeginChild("Notifications", ImVec2(0, notifications_height),
                    ImGuiChildFlags_Borders);
  drawNotifications();
  ImGui::EndChild();
}

void App::drawFilterDialog() {
  if (show_filter_) {
    ImGui::OpenPopup("Message filter");
    show_filter_ = false;
  }
  if (!ImGui::BeginPopupModal("Message filter", nullptr,
                              ImGuiWindowFlags_AlwaysAutoResize)) {
    return;
  }

  const char* modes[] = {"Show all messages", "Only listed identifiers",
                         "Exclude listed identifiers"};
  ImGui::SetNextItemWidth(320);
  ImGui::Combo("Mode", &filter_mode_, modes, 3);
  ImGui::SetNextItemWidth(420);
  ImGui::InputTextWithHint("Identifiers", "0x100, 0x200, 0x18FF50E5x",
                           filter_text_, sizeof(filter_text_));
  ImGui::Checkbox("Apply to logging", &filter_logging_);
  ImGui::TextDisabled(
      "Identifiers are hexadecimal. Append 'x' for a 29-bit identifier; "
      "values above 0x7FF are extended automatically.");

  if (ImGui::Button("Apply", ImVec2(120, 0))) {
    applyFilter();
    ImGui::CloseCurrentPopup();
  }
  ImGui::SameLine();
  if (ImGui::Button("Cancel", ImVec2(120, 0))) {
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
}

void App::drawAboutDialog() {
  if (show_about_) {
    ImGui::OpenPopup("About");
    show_about_ = false;
  }
  if (!ImGui::BeginPopupModal("About", nullptr,
                              ImGuiWindowFlags_AlwaysAutoResize)) {
    return;
  }
  ImGui::Text("Novo Bus Analyzer");
  ImGui::Text("Portable CAN analysis and simulation tool");
  ImGui::Text("UI: Dear ImGui / SDL2 / OpenGL");
  ImGui::Separator();
  if (ImGui::Button("Close", ImVec2(120, 0))) {
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
}

void App::draw() {
  frames_.drain([this](const nba::bus::CanFrame& frame) {
    if (!logger_) {
      return;
    }
    if (filter_logging_ && !filter_.accepts(frame)) {
      return;
    }
    std::string error;
    if (!logger_->write(frame, &error)) {
      notify(NotificationLevel::Error, "Logging error: " + error);
      stopLogging();
    }
  });
  drainNotifications();
  drawDemoTraffic();

  drawMenuBar();

  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(
      ImVec2(viewport->WorkPos.x, viewport->WorkPos.y + ImGui::GetFrameHeight()));
  ImGui::SetNextWindowSize(
      ImVec2(viewport->WorkSize.x,
             viewport->WorkSize.y - ImGui::GetFrameHeight()));
  ImGui::Begin("##main", nullptr,
               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                   ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoBringToFrontOnFocus |
                   ImGuiWindowFlags_NoSavedSettings);
  drawMainArea();
  ImGui::End();

  drawFilterDialog();
  drawAboutDialog();
  file_dialog_.draw();
}
