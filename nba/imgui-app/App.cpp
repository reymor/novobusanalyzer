#include "App.h"

#include <SDL.h>
#include <SDL_opengl.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <initializer_list>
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

std::uint64_t messageKey(const nba::db::Message& message) {
  return static_cast<std::uint64_t>(message.id) |
         (message.extended ? (1ULL << 32) : 0ULL);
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

void loadBmpTexture(const char* path, unsigned int& texture, int& width,
                    int& height) {
  SDL_Surface* surface = SDL_LoadBMP(path);
  if (surface == nullptr) {
    return;
  }
  SDL_Surface* rgba =
      SDL_ConvertSurfaceFormat(surface, SDL_PIXELFORMAT_RGBA32, 0);
  if (rgba != nullptr) {
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, rgba->w, rgba->h, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, rgba->pixels);
    width = rgba->w;
    height = rgba->h;
    SDL_FreeSurface(rgba);
  }
  SDL_FreeSurface(surface);
}

}  // namespace

App::App() {
  loadConfig();
  frames_.setMaximumRows(200000);
  default_layout_needed_ = !config_.docking_layout_initialized;
  uds_.setSender([this](const nba::bus::CanFrame& frame) {
    return tx_driver_ != nullptr && tx_driver_->send(frame);
  });
  uds_.setResponseHandler(
      [this](const nba::uds::Response& response) {
        handleUdsResponse(response);
      });
  initDiagnostics();
  loadSplash();
  loadIcon();
  startSimulation();
  notify(NotificationLevel::Info, "Novo Bus Analyzer started.");
}

App::~App() {
  stopLogging();
  stopActiveSource();
  stopReplay();
  saveConfig();
  if (splash_texture_ != 0) {
    glDeleteTextures(1, &splash_texture_);
    splash_texture_ = 0;
  }
  if (icon_texture_ != 0) {
    glDeleteTextures(1, &icon_texture_);
    icon_texture_ = 0;
  }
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
    } else if (key == "docking_layout") {
      config_.docking_layout_initialized = value == "1";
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
  file << "docking_layout=" << (config_.docking_layout_initialized ? 1 : 0)
       << '\n';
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
  tx_driver_ = nullptr;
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
  simulation_->setFrameHandler([this](const nba::bus::CanFrame& frame) {
    uds_.onFrame(frame, SDL_GetTicks64());
    frames_.push(frame);
  });

  nba::bus::CanChannelConfig config;
  config.interface_name = "simulation";
  if (!simulation_->open(config)) {
    notify(NotificationLevel::Error,
           "Simulation failed: " + simulation_->lastError());
    simulation_.reset();
    return;
  }

  active_source_ = simulation_.get();
  tx_driver_ = simulation_.get();
  source_name_ = "simulation";
  interface_name_.clear();
  trace_path_.clear();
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
  database_path_ = path;
  graph_message_index_ = -1;
  graph_signal_index_ = -1;
  graph_points_.clear();
  graph_cache_.clear();
  graph_total_ = 0;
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
  resetStats();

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
  trace_path_ = path;
  interface_name_.clear();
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
  driver->setFrameHandler([this](const nba::bus::CanFrame& frame) {
    uds_.onFrame(frame, SDL_GetTicks64());
    frames_.push(frame);
  });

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
  tx_driver_ = socketcan_.get();
  source_name_ = "socketcan:" + interface;
  interface_name_ = interface;
  trace_path_.clear();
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

nba::project::Project App::currentProject() const {
  nba::project::Project project;
  project.database_path = database_path_;
  project.trace_path = trace_path_;
  project.interface_name = interface_name_;
  project.filter_mode = filter_mode_;
  project.filter_text = filter_text_;
  project.filter_logging = filter_logging_;
  project.auto_scroll = auto_scroll_;
  project.replay_speed = config_.replay_speed;
  project.show_graph = show_graph_;
  project.graph_message = graph_message_index_;
  project.graph_signal = graph_signal_index_;
  return project;
}

void App::applyProject(const nba::project::Project& project) {
  auto_scroll_ = project.auto_scroll;
  filter_mode_ = project.filter_mode;
  std::snprintf(filter_text_, sizeof(filter_text_), "%s",
                project.filter_text.c_str());
  filter_logging_ = project.filter_logging;
  config_.replay_speed =
      project.replay_speed > 0.0 ? project.replay_speed : 1.0;
  show_graph_ = project.show_graph;

  if (!project.database_path.empty()) {
    loadDatabase(project.database_path);
  } else {
    has_database_ = false;
    database_.messages.clear();
    frames_.setDatabase(nullptr);
    database_name_.clear();
    database_path_.clear();
  }

  if (!project.interface_name.empty()) {
    connectSocketCan(project.interface_name);
  } else if (!project.trace_path.empty()) {
    loadTrace(project.trace_path, config_.replay_speed);
  } else {
    startSimulation();
  }

  graph_message_index_ = project.graph_message;
  graph_signal_index_ = project.graph_signal;
  graph_cache_.clear();
  graph_total_ = 0;
  applyFilter();
}

void App::saveProject(const std::string& path) {
  const nba::project::Project project = currentProject();
  std::string error;
  if (!nba::project::save(path, project, &error)) {
    notify(NotificationLevel::Error, "Project error: " + error);
    return;
  }
  project_path_ = path;
  config_.last_directory = parentOf(path);
  saveConfig();
  notify(NotificationLevel::Info, "Saved project " + filenameOf(path) + ".");
}

void App::loadProject(const std::string& path) {
  nba::project::Project project;
  std::string error;
  if (!nba::project::load(path, project, &error)) {
    notify(NotificationLevel::Error, "Project error: " + error);
    return;
  }
  applyProject(project);
  project_path_ = path;
  config_.last_directory = parentOf(path);
  saveConfig();
  notify(NotificationLevel::Info, "Loaded project " + filenameOf(path) + ".");
}

void App::openProjectDialog() {
  file_dialog_.open(
      "Load project", false, {".nba"}, config_.last_directory,
      [this](const std::string& path) { loadProject(path); });
}

void App::saveProjectDialog() {
  file_dialog_.open(
      "Save project", true, {".nba"}, config_.last_directory,
      [this](std::string path) {
        if (path.size() < 4 || path.substr(path.size() - 4) != ".nba") {
          path += ".nba";
        }
        saveProject(path);
      });
}

void App::expandAllMessages() {
  if (!has_database_) {
    return;
  }
  for (const auto& message : database_.messages) {
    expanded_.insert(messageKey(message));
  }
  rows_cache_.clear();
}

void App::addDatabaseMessageToIg(int index) {
  if (index < 0 ||
      index >= static_cast<int>(database_.messages.size())) {
    return;
  }
  ig_messages_.push_back(
      nba::ig::fromDatabase(database_.messages[static_cast<std::size_t>(index)]));
  ig_selected_ = static_cast<int>(ig_messages_.size()) - 1;
}

void App::enableLastIgMessage() {
  if (ig_messages_.empty()) {
    return;
  }
  nba::ig::Message& message = ig_messages_.back();
  message.enabled = true;
  message.trigger = nba::ig::Trigger::Periodic;
  message.period_ms = 100;
  message.last_send_ms = 0;
  if (!message.signals.empty()) {
    message.signals[0].raw = 10;
    message.signals[0].generator = nba::ig::Generator::Increment;
    message.signals[0].step = 1;
    if (message.signals.size() > 1) {
      message.signals[1].raw = 2000;
    }
  }
}

void App::applyFilter() {  if (filter_mode_ == 0) {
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
  const bool active = filter_.isActive() || filter_text_[0] != '\0';
  if (!active) {
    visible_.clear();
    filter_cache_.clear();
    return;
  }

  const std::string cache =
      std::string(filter_text_) + "|" + std::to_string(filter_revision_);
  const Uint64 now = SDL_GetTicks64();
  if (cache == filter_cache_ && now - last_filter_rebuild_ticks_ < 150) {
    return;
  }
  filter_cache_ = cache;
  last_filter_rebuild_ticks_ = now;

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

  if (icon_texture_ != 0) {
    const float icon_size = ImGui::GetTextLineHeight() + 2.0F;
    ImGui::Image(static_cast<ImTextureID>(icon_texture_),
                 ImVec2(icon_size, icon_size));
    ImGui::SameLine();
    ImGui::TextUnformatted("Novo Bus Analyzer");
    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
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
    ImGui::Separator();
    if (ImGui::MenuItem("Load project...")) {
      openProjectDialog();
    }
    if (ImGui::MenuItem("Save project...")) {
      saveProjectDialog();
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

  if (ImGui::BeginMenu("Transmit")) {
    ImGui::MenuItem("CAN IG", nullptr, &show_ig_);
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Diagnostics")) {
    ImGui::MenuItem("Diagnostic Console", nullptr, &show_diagnostics_);
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Layout")) {
    ImGui::MenuItem("Simulation Setup", nullptr, &show_simulation_);
    ImGui::MenuItem("Measurement Setup", nullptr, &show_measurement_);
    ImGui::MenuItem("Statistics", nullptr, &show_statistics_);
    ImGui::MenuItem("Trace", nullptr, &show_trace_);
    ImGui::MenuItem("Notifications", nullptr, &show_notifications_);
    ImGui::Separator();
    if (ImGui::MenuItem("Reset layout")) {
      default_layout_needed_ = true;
    }
    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("View")) {
    if (ImGui::MenuItem("Message filter...")) {
      show_filter_ = true;
    }
    ImGui::MenuItem("Signal graph", nullptr, &show_graph_);
    ImGui::MenuItem("Auto-scroll", nullptr, &auto_scroll_);
    if (has_database_) {
      if (ImGui::MenuItem("Expand all messages")) {
        for (const auto& message : database_.messages) {
          expanded_.insert(messageKey(message));
        }
        rows_cache_.clear();
      }
      if (ImGui::MenuItem("Collapse all messages")) {
        expanded_.clear();
        rows_cache_.clear();
      }
    }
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
  ImGui::SetNextItemWidth(200);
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
    resetStats();
  }
  if (has_database_) {
    ImGui::SameLine();
    if (ImGui::Button("Expand all")) {
      for (const auto& message : database_.messages) {
        expanded_.insert(messageKey(message));
      }
      rows_cache_.clear();
    }
    ImGui::SameLine();
    if (ImGui::Button("Collapse all")) {
      expanded_.clear();
      rows_cache_.clear();
    }
  }
  ImGui::SameLine();
  ImGui::Text("%zu / %llu", frames_.size(),
              static_cast<unsigned long long>(frames_.totalFrames()));

  const bool filters_active =
      filter_.isActive() || filter_text_[0] != '\0';
  if (filters_active) {
    rebuildVisibleFrames();
  }
  const std::size_t visible_count =
      filters_active ? visible_.size() : frames_.size();
  const bool hierarchical = !expanded_.empty();
  if (hierarchical) {
    rebuildDisplayRows(filters_active);
  }
  const std::size_t row_count =
      hierarchical ? display_rows_.size() : visible_count;

  const ImGuiTableFlags flags =
      ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
      ImGuiTableFlags_BordersOuter | ImGuiTableFlags_Resizable |
      ImGuiTableFlags_SizingStretchProp;
  if (ImGui::BeginTable("##frames", 8, flags)) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthStretch, 1.0F);
    ImGui::TableSetupColumn("Ch", ImGuiTableColumnFlags_WidthStretch, 0.4F);
    ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthStretch, 1.1F);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 1.4F);
    ImGui::TableSetupColumn("Bits", ImGuiTableColumnFlags_WidthStretch, 0.6F);
    ImGui::TableSetupColumn("Data", ImGuiTableColumnFlags_WidthStretch, 4.0F);
    ImGui::TableSetupColumn("Value", ImGuiTableColumnFlags_WidthStretch,
                            2.8F);
    ImGui::TableSetupColumn("Dir", ImGuiTableColumnFlags_WidthStretch, 0.4F);
    ImGui::TableHeadersRow();

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(row_count));
    while (clipper.Step()) {
      for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
        std::size_t index = 0;
        int signal_index = -1;
        if (hierarchical) {
          if (row >= static_cast<int>(display_rows_.size())) {
            continue;
          }
          index = display_rows_[static_cast<std::size_t>(row)].first;
          signal_index =
              display_rows_[static_cast<std::size_t>(row)].second;
        } else {
          index = filters_active ? visible_[static_cast<std::size_t>(row)]
                                 : static_cast<std::size_t>(row);
        }
        if (index >= frames_.size()) {
          continue;
        }
        const auto& frame = frames_.at(index);
        const nba::db::Message* message = frames_.message(index);
        const nba::db::Signal* signal = nullptr;
        std::uint64_t raw = 0;
        double physical = 0.0;
        bool decoded = false;
        if (signal_index >= 0 && message != nullptr &&
            signal_index < static_cast<int>(message->signal_list.size())) {
          signal = &message->signal_list[static_cast<std::size_t>(
              signal_index)];
          decoded = nba::db::decodeSignal(*signal, frame, &raw, &physical);
        }

        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (signal_index < 0) {
          ImGui::TextUnformatted(frames_.formatTime(index).c_str());
        }
        ImGui::TableNextColumn();
        if (signal_index < 0) {
          ImGui::Text("%u", frame.channel);
        }
        ImGui::TableNextColumn();
        if (signal_index < 0) {
          ImGui::TextUnformatted(frames_.formatId(index).c_str());
        }
        ImGui::TableNextColumn();
        if (signal_index < 0) {
          if (message != nullptr && !message->signal_list.empty()) {
            const std::uint64_t key = messageKey(*message);
            const bool open = expanded_.count(key) != 0;
            ImGui::PushID(static_cast<int>(index));
            if (ImGui::ArrowButton("##expand",
                                   open ? ImGuiDir_Down : ImGuiDir_Right)) {
              if (open) {
                expanded_.erase(key);
              } else {
                expanded_.insert(key);
              }
              rows_cache_.clear();
            }
            ImGui::PopID();
            ImGui::SameLine();
          }
          if (message != nullptr) {
            ImGui::TextUnformatted(message->name.c_str());
          }
        } else if (signal != nullptr) {
          ImGui::Indent(18.0F);
          ImGui::TextUnformatted(signal->name.c_str());
          ImGui::Unindent(18.0F);
        }
        ImGui::TableNextColumn();
        if (signal_index < 0) {
          ImGui::Text("%u", frame.length());
        } else if (signal != nullptr) {
          ImGui::Text("%u/%u", signal->start_bit, signal->length);
        }
        ImGui::TableNextColumn();
        if (signal_index < 0) {
          ImGui::TextUnformatted(frames_.formatData(index).c_str());
        } else if (signal != nullptr && decoded) {
          if (signal->isSigned()) {
            ImGui::Text("raw=%lld", static_cast<long long>(raw));
          } else {
            ImGui::Text("raw=%llu", static_cast<unsigned long long>(raw));
          }
        }
        ImGui::TableNextColumn();
        if (signal_index < 0) {
          ImGui::TextUnformatted(frames_.formatSignals(index).c_str());
        } else if (signal != nullptr && decoded) {
          ImGui::Text("%g %s", physical, signal->unit.c_str());
        }
        ImGui::TableNextColumn();
        if (signal_index < 0) {
          ImGui::TextUnformatted(
              frame.direction == nba::bus::CanDirection::Tx ? "Tx" : "Rx");
        }
      }
    }

    if (auto_scroll_) {
      ImGui::SetScrollHereY(1.0F);
    }
    ImGui::EndTable();
  }

  if (row_count == 0) {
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

void App::rebuildDisplayRows(bool filters_active) {
  const std::size_t visible_count =
      filters_active ? visible_.size() : frames_.size();
  const std::string cache =
      std::string(filters_active ? "1" : "0") + "|" + filter_cache_ + "|" +
      std::to_string(expanded_.size()) + "|" +
      std::to_string(frames_.totalFrames());
  const Uint64 now = SDL_GetTicks64();
  if (cache == rows_cache_ && now - rows_rebuild_ticks_ < 150) {
    return;
  }
  rows_cache_ = cache;
  rows_rebuild_ticks_ = now;

  display_rows_.clear();
  for (std::size_t i = 0; i < visible_count; ++i) {
    const std::size_t index = filters_active ? visible_[i] : i;
    if (index >= frames_.size()) {
      continue;
    }
    display_rows_.emplace_back(index, -1);
    const nba::db::Message* message = frames_.message(index);
    if (message == nullptr ||
        expanded_.count(messageKey(*message)) == 0) {
      continue;
    }
    for (std::size_t s = 0; s < message->signal_list.size(); ++s) {
      display_rows_.emplace_back(index, static_cast<int>(s));
    }
  }
}

void App::rebuildGraph() {
  graph_points_.clear();
  if (!has_database_ || graph_message_index_ < 0 ||
      graph_message_index_ >= static_cast<int>(database_.messages.size())) {
    return;
  }
  const auto& message = database_.messages[graph_message_index_];
  if (graph_signal_index_ < 0 ||
      graph_signal_index_ >= static_cast<int>(message.signal_list.size())) {
    return;
  }
  const auto& signal = message.signal_list[graph_signal_index_];

  const std::size_t max_frames = 80000;
  const std::size_t start =
      frames_.size() > max_frames ? frames_.size() - max_frames : 0;
  for (std::size_t i = start; i < frames_.size(); ++i) {
    const auto& frame = frames_.at(i);
    if (frame.id != message.id || frame.isExtended() != message.extended) {
      continue;
    }
    std::uint64_t raw = 0;
    double physical = 0.0;
    if (!nba::db::decodeSignal(signal, frame, &raw, &physical)) {
      continue;
    }
    graph_points_.emplace_back(static_cast<double>(frame.timestamp_ns) / 1e9,
                               physical);
    if (graph_points_.size() > 40000) {
      graph_points_.erase(graph_points_.begin(),
                          graph_points_.begin() + 20000);
    }
  }
}

void App::drawSignalGraph() {
  if (!show_graph_) {
    return;
  }
  ImGui::SetNextWindowSize(ImVec2(760, 480), ImGuiCond_FirstUseEver);
  if (!ImGui::Begin("Signal graph", &show_graph_)) {
    ImGui::End();
    return;
  }

  if (!has_database_ || database_.messages.empty()) {
    ImGui::TextDisabled("Load a database to plot signals.");
    ImGui::End();
    return;
  }

  if (graph_message_index_ < 0 ||
      graph_message_index_ >= static_cast<int>(database_.messages.size())) {
    graph_message_index_ = 0;
    graph_signal_index_ = 0;
  }

  std::vector<std::string> message_labels;
  std::vector<const char*> message_ptrs;
  message_labels.reserve(database_.messages.size());
  for (const auto& message : database_.messages) {
    char id[24];
    std::snprintf(id, sizeof(id), "0x%0*X", message.extended ? 8 : 3,
                  message.id);
    message_labels.push_back(message.name + " (" + id + ")");
  }
  for (const auto& label : message_labels) {
    message_ptrs.push_back(label.c_str());
  }
  ImGui::SetNextItemWidth(360);
  if (ImGui::Combo("Message", &graph_message_index_, message_ptrs.data(),
                   static_cast<int>(message_ptrs.size()))) {
    graph_signal_index_ = 0;
    graph_cache_.clear();
    graph_total_ = 0;
  }

  const auto& message = database_.messages[graph_message_index_];
  std::vector<std::string> signal_labels;
  std::vector<const char*> signal_ptrs;
  signal_labels.reserve(message.signal_list.size());
  for (const auto& signal : message.signal_list) {
    signal_labels.push_back(signal.name);
  }
  for (const auto& label : signal_labels) {
    signal_ptrs.push_back(label.c_str());
  }
  if (signal_ptrs.empty()) {
    ImGui::TextDisabled("This message has no signals.");
    ImGui::End();
    return;
  }
  if (graph_signal_index_ < 0 ||
      graph_signal_index_ >= static_cast<int>(signal_ptrs.size())) {
    graph_signal_index_ = 0;
  }
  ImGui::SetNextItemWidth(360);
  if (ImGui::Combo("Signal", &graph_signal_index_, signal_ptrs.data(),
                   static_cast<int>(signal_ptrs.size()))) {
    graph_cache_.clear();
    graph_total_ = 0;
  }

  const std::string key = std::to_string(graph_message_index_) + "|" +
                          std::to_string(graph_signal_index_);
  const Uint64 now = SDL_GetTicks64();
  if (key != graph_cache_ ||
      (graph_total_ != frames_.totalFrames() &&
       now - graph_rebuild_ticks_ > 250)) {
    graph_cache_ = key;
    graph_rebuild_ticks_ = now;
    graph_total_ = frames_.totalFrames();
    rebuildGraph();
  }

  if (graph_points_.empty()) {
    ImGui::TextDisabled("No samples for this signal.");
    ImGui::End();
    return;
  }

  const auto& signal = message.signal_list[graph_signal_index_];
  ImGui::Text("%s | %zu samples | unit: %s", signal.name.c_str(),
              graph_points_.size(),
              signal.unit.empty() ? "-" : signal.unit.c_str());

  double tmin = graph_points_.front().first;
  double tmax = tmin;
  double vmin = graph_points_.front().second;
  double vmax = vmin;
  for (const auto& point : graph_points_) {
    tmin = std::min(tmin, point.first);
    tmax = std::max(tmax, point.first);
    vmin = std::min(vmin, point.second);
    vmax = std::max(vmax, point.second);
  }
  if (tmax <= tmin) {
    tmax = tmin + 1e-6;
  }
  double padding = (vmax - vmin) * 0.08;
  if (padding <= 0.0) {
    padding = 1.0;
  }
  const double data_min = vmin;
  const double data_max = vmax;
  vmin -= padding;
  vmax += padding;
  if (vmax <= vmin) {
    vmax = vmin + 1.0;
  }

  const ImVec2 origin = ImGui::GetCursorScreenPos();
  ImVec2 size = ImGui::GetContentRegionAvail();
  size.y = std::max(80.0F, size.y - 28.0F);
  ImGui::InvisibleButton("##signal_plot", size);
  const bool hovered = ImGui::IsItemHovered();

  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 bottom_right(origin.x + size.x, origin.y + size.y);
  draw->AddRectFilled(origin, bottom_right, IM_COL32(18, 18, 22, 255));
  draw->AddRect(origin, bottom_right, IM_COL32(70, 70, 80, 255));
  for (int i = 0; i <= 4; ++i) {
    const float x = origin.x + size.x * static_cast<float>(i) / 4.0F;
    draw->AddLine(ImVec2(x, origin.y), ImVec2(x, bottom_right.y),
                  IM_COL32(45, 45, 52, 255));
    const float y = origin.y + size.y * static_cast<float>(i) / 4.0F;
    draw->AddLine(ImVec2(origin.x, y), ImVec2(bottom_right.x, y),
                  IM_COL32(45, 45, 52, 255));
  }

  const auto map_point = [&](double t, double v) {
    const float x =
        origin.x + static_cast<float>((t - tmin) / (tmax - tmin)) * size.x;
    const float y =
        origin.y +
        (1.0F - static_cast<float>((v - vmin) / (vmax - vmin))) * size.y;
    return ImVec2(x, y);
  };

  ImVec2 previous =
      map_point(graph_points_[0].first, graph_points_[0].second);
  for (std::size_t i = 1; i < graph_points_.size(); ++i) {
    const ImVec2 current =
        map_point(graph_points_[i].first, graph_points_[i].second);
    draw->AddLine(previous, current, IM_COL32(90, 180, 255, 255), 1.5F);
    previous = current;
  }

  char label[64];
  std::snprintf(label, sizeof(label), "%.6g", data_max);
  draw->AddText(ImVec2(origin.x + 4, origin.y + 2),
                IM_COL32(190, 190, 200, 255), label);
  std::snprintf(label, sizeof(label), "%.6g", data_min);
  draw->AddText(ImVec2(origin.x + 4, bottom_right.y - 18),
                IM_COL32(190, 190, 200, 255), label);

  ImGui::Text("t: %.6f .. %.6f    %s: %.6g .. %.6g %s", tmin, tmax,
              signal.name.c_str(), data_min, data_max,
              signal.unit.c_str());

  if (hovered) {
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const double t =
        tmin + static_cast<double>(mouse.x - origin.x) / size.x *
                   (tmax - tmin);
    const auto it = std::lower_bound(
        graph_points_.begin(), graph_points_.end(), t,
        [](const std::pair<double, double>& point, double value) {
          return point.first < value;
        });
    if (it != graph_points_.end()) {
      ImGui::SetTooltip("t=%.6f  %s=%.6g %s", it->first, signal.name.c_str(),
                        it->second, signal.unit.c_str());
    }
  }

  ImGui::End();
}

void App::sendIgMessage(nba::ig::Message& message) {
  if (tx_driver_ == nullptr) {
    notify(NotificationLevel::Warning, "No transmit driver connected.");
    return;
  }
  nba::ig::pack(message);
  const nba::bus::CanFrame frame = nba::ig::toFrame(message);
  if (!tx_driver_->send(frame)) {
    const Uint64 now = SDL_GetTicks64();
    if (now - message.last_error_ms > 1000) {
      notify(NotificationLevel::Error,
             "Send failed: " + tx_driver_->lastError());
      message.last_error_ms = now;
    }
  }
}

void App::drawIgWindow() {
  if (!show_ig_) {
    return;
  }
  ImGui::SetNextWindowSize(ImVec2(960, 600), ImGuiCond_FirstUseEver);
  if (!ImGui::Begin("CAN IG / Transmit", &show_ig_)) {
    ImGui::End();
    return;
  }

  const char* tx_name = "none";
  if (tx_driver_ != nullptr) {
    tx_name = active_source_ == simulation_.get() ? "simulation" : "socketcan";
  }
  ImGui::Text("Transmit on: %s", tx_name);
  ImGui::SameLine();
  if (ImGui::Button("Add manual")) {
    nba::ig::Message message;
    message.name = "Manual";
    message.id = 0x100;
    message.dlc = 8;
    message.channel = 1;
    ig_messages_.push_back(message);
    ig_selected_ = static_cast<int>(ig_messages_.size()) - 1;
  }
  ImGui::SameLine();
  if (ImGui::Button("Remove selected") && ig_selected_ >= 0 &&
      ig_selected_ < static_cast<int>(ig_messages_.size())) {
    ig_messages_.erase(ig_messages_.begin() + ig_selected_);
    if (ig_selected_ >= static_cast<int>(ig_messages_.size())) {
      ig_selected_ = static_cast<int>(ig_messages_.size()) - 1;
    }
  }
  ImGui::SameLine();
  if (ImGui::Button("Send selected") && ig_selected_ >= 0 &&
      ig_selected_ < static_cast<int>(ig_messages_.size()) &&
      tx_driver_ != nullptr) {
    sendIgMessage(ig_messages_[ig_selected_]);
  }

  if (has_database_ && !database_.messages.empty()) {
    std::vector<std::string> labels;
    std::vector<const char*> pointers;
    for (const auto& message : database_.messages) {
      labels.push_back(message.name);
    }
    for (const auto& label : labels) {
      pointers.push_back(label.c_str());
    }
    if (ig_add_index_ >= static_cast<int>(pointers.size())) {
      ig_add_index_ = 0;
    }
    ImGui::SetNextItemWidth(220);
    ImGui::Combo("##add_message", &ig_add_index_, pointers.data(),
                 static_cast<int>(pointers.size()));
    ImGui::SameLine();
    if (ImGui::Button("Add from database")) {
      ig_messages_.push_back(
          nba::ig::fromDatabase(database_.messages[ig_add_index_]));
      ig_selected_ = static_cast<int>(ig_messages_.size()) - 1;
    }
  } else {
    ImGui::TextDisabled("Load a database to add database messages.");
  }

  ImGui::Separator();
  const ImGuiTableFlags table_flags =
      ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
      ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
  if (ImGui::BeginTable("##ig_messages", 8, table_flags, ImVec2(0, 180))) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Sel", ImGuiTableColumnFlags_WidthFixed, 30.0F);
    ImGui::TableSetupColumn("Send", ImGuiTableColumnFlags_WidthFixed, 40.0F);
    ImGui::TableSetupColumn("Trigger", ImGuiTableColumnFlags_WidthFixed,
                            90.0F);
    ImGui::TableSetupColumn("Period", ImGuiTableColumnFlags_WidthFixed, 110.0F);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 2.0F);
    ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Ch", ImGuiTableColumnFlags_WidthFixed, 35.0F);
    ImGui::TableSetupColumn("DLC", ImGuiTableColumnFlags_WidthFixed, 40.0F);
    ImGui::TableHeadersRow();

    for (int i = 0; i < static_cast<int>(ig_messages_.size()); ++i) {
      nba::ig::Message& message = ig_messages_[static_cast<std::size_t>(i)];
      ImGui::PushID(i);
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::RadioButton("##selected", &ig_selected_, i);
      ImGui::TableNextColumn();
      ImGui::Checkbox("##send", &message.enabled);
      ImGui::TableNextColumn();
      int trigger = static_cast<int>(message.trigger);
      if (ImGui::Combo("##trigger", &trigger, "Manual\0Periodic\0")) {
        message.trigger = static_cast<nba::ig::Trigger>(trigger);
      }
      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-1);
      int period = static_cast<int>(message.period_ms);
      if (ImGui::InputInt("##period", &period, 1, 10)) {
        if (period < 1) {
          period = 1;
        }
        if (period > 60000) {
          period = 60000;
        }
        message.period_ms = static_cast<std::uint32_t>(period);
      }
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(message.name.c_str());
      ImGui::TableNextColumn();
      ImGui::Text("0x%0*X", message.extended ? 8 : 3, message.id);
      ImGui::TableNextColumn();
      ImGui::Text("%u", message.channel);
      ImGui::TableNextColumn();
      ImGui::Text("%u", message.dlc);
      ImGui::PopID();
    }
    ImGui::EndTable();
  }

  ImGui::Separator();
  if (ig_selected_ < 0 ||
      ig_selected_ >= static_cast<int>(ig_messages_.size())) {
    ImGui::TextDisabled("Select a message to edit its signals.");
    ImGui::End();
    return;
  }

  nba::ig::Message& message = ig_messages_[ig_selected_];
  ImGui::Text("Signals for %s", message.name.c_str());
  if (message.signals.empty()) {
    ImGui::TextDisabled("No database signals. Edit the data bytes below.");
  } else {
    const ImGuiTableFlags signal_flags =
        ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
        ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("##ig_signals", 7, signal_flags, ImVec2(0, 150))) {
      ImGui::TableSetupScrollFreeze(0, 1);
      ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch,
                              1.4F);
      ImGui::TableSetupColumn("Raw", ImGuiTableColumnFlags_WidthFixed, 110.0F);
      ImGui::TableSetupColumn("Step", ImGuiTableColumnFlags_WidthFixed,
                              80.0F);
      ImGui::TableSetupColumn("Mode", ImGuiTableColumnFlags_WidthFixed,
                              110.0F);
      ImGui::TableSetupColumn("Physical", ImGuiTableColumnFlags_WidthStretch,
                              1.0F);
      ImGui::TableSetupColumn("Unit", ImGuiTableColumnFlags_WidthFixed, 60.0F);
      ImGui::TableSetupColumn("Bits", ImGuiTableColumnFlags_WidthFixed, 70.0F);
      ImGui::TableHeadersRow();

      for (int s = 0; s < static_cast<int>(message.signals.size()); ++s) {
        nba::ig::Signal& signal =
            message.signals[static_cast<std::size_t>(s)];
        ImGui::PushID(s);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(signal.name.c_str());
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-1);
        ImGui::InputScalar("##raw", ImGuiDataType_U64, &signal.raw);
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-1);
        ImGui::InputScalar("##step", ImGuiDataType_U64, &signal.step);
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-1);
        int generator = static_cast<int>(signal.generator);
        if (ImGui::Combo("##generator", &generator, "None\0Increment\0")) {
          signal.generator = static_cast<nba::ig::Generator>(generator);
        }
        ImGui::TableNextColumn();
        ImGui::Text("%g", static_cast<double>(signal.raw) * signal.scale +
                              signal.offset);
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(signal.unit.c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%u/%u", signal.start_bit, signal.length);
        ImGui::PopID();
      }
      ImGui::EndTable();
    }
    if (ImGui::Button("Pack signals")) {
      nba::ig::pack(message);
    }
  }

  ImGui::Separator();
  ImGui::Text("Data bytes");
  for (int i = 0; i < message.dlc; ++i) {
    ImGui::PushID(1000 + i);
    ImGui::SetNextItemWidth(38);
    ImGui::InputScalar("##byte", ImGuiDataType_U8, &message.data[i], nullptr,
                       nullptr, "%02X");
    ImGui::PopID();
    if (i % 16 != 15 && i + 1 < message.dlc) {
      ImGui::SameLine();
    }
  }

  ImGui::End();
}

void App::initDiagnostics() {
  auto add = [this](const std::string& group, const std::string& name,
                    std::initializer_list<std::uint8_t> bytes,
                    const std::string& unit = std::string()) {
    DiagItem item;
    item.group = group;
    item.name = name;
    item.request.assign(bytes);
    item.unit = unit;
    diag_items_.push_back(std::move(item));
  };

  add("Diagnostic Session", "Default session", {0x10, 0x01});
  add("Diagnostic Session", "Extended session", {0x10, 0x03});
  add("Diagnostic Session", "Programming session", {0x10, 0x02});

  add("ECU Reset", "Hard reset", {0x11, 0x01});
  add("ECU Reset", "Soft reset", {0x11, 0x03});

  add("Read Data", "VIN", {0x22, 0xF1, 0x90}, "ASCII");
  add("Read Data", "Spare part number", {0x22, 0xF1, 0x87}, "ASCII");
  add("Read Data", "ECU serial number", {0x22, 0xF1, 0x8C}, "ASCII");
  add("Read Data", "Boot software version", {0x22, 0xF1, 0x88}, "ASCII");

  std::vector<std::uint8_t> write_vin{0x2E, 0xF1, 0x90};
  write_vin.resize(3 + 17, 0x00);
  DiagItem vin;
  vin.group = "Write Data";
  vin.name = "Write VIN";
  vin.request = write_vin;
  diag_items_.push_back(vin);

  add("Routine Control", "Erase memory", {0x31, 0x01, 0xFF, 0x00});
  add("Routine Control", "Check programming", {0x31, 0x01, 0xFF, 0x01});

  add("Security Access", "Request seed", {0x27, 0x01});
  add("Security Access", "Send key", {0x27, 0x02, 0x00, 0x00, 0x00, 0x00});

  add("Tester Present", "Tester present", {0x3E, 0x00});

  add("Custom", "Custom request", {});

  diag_selected_ = 0;
  selectDiagItem(0);
}

void App::selectDiagItem(int index) {
  if (index < 0 || index >= static_cast<int>(diag_items_.size())) {
    return;
  }
  diag_selected_ = index;
  const std::string text =
      nba::uds::bytesToHex(diag_items_[static_cast<std::size_t>(index)].request,
                           false);
  std::snprintf(diag_request_edit_, sizeof(diag_request_edit_), "%s",
                text.c_str());
}

void App::sendDiagItem(int index) {
  if (index < 0 || index >= static_cast<int>(diag_items_.size())) {
    return;
  }
  DiagItem& item = diag_items_[static_cast<std::size_t>(index)];

  if (tx_driver_ == nullptr) {
    addDiagTrace(item.name, "Tx", "No transmit driver");
    return;
  }

  std::vector<std::uint8_t> request = item.request;
  if (index == diag_selected_) {
    std::vector<std::uint8_t> parsed;
    if (!diag_request_edit_[0] ||
        !nba::uds::parseHex(diag_request_edit_, parsed) || parsed.empty()) {
      addDiagTrace(item.name, "Tx", "Invalid request");
      return;
    }
    item.request = parsed;
    request = parsed;
  }
  if (request.empty()) {
    addDiagTrace(item.name, "Tx", "Empty request");
    return;
  }
  if (uds_.busy()) {
    addDiagTrace(item.name, "Tx", "UDS busy");
    return;
  }

  nba::uds::Config config;
  config.request_id = static_cast<std::uint32_t>(diag_req_id_);
  config.response_id = static_cast<std::uint32_t>(diag_resp_id_);
  config.extended_id = diag_extended_id_;
  config.p2_ms = static_cast<std::uint32_t>(diag_p2_ms_ > 0 ? diag_p2_ms_ : 1);
  config.p2_extended_ms = config.p2_ms * 5;
  config.st_min_ms = static_cast<std::uint8_t>(
      diag_stmin_ms_ < 0 ? 0 : (diag_stmin_ms_ > 255 ? 255 : diag_stmin_ms_));
  config.block_size = static_cast<std::uint8_t>(
      diag_block_size_ < 0 ? 0 : (diag_block_size_ > 255 ? 255 : diag_block_size_));
  config.tester_present = diag_tester_present_;
  uds_.setConfig(config);

  const Uint64 now = SDL_GetTicks64();
  diag_pending_item_ = index;
  item.last_send_ms = now;
  if (!uds_.request(request, now)) {
    diag_pending_item_ = -1;
    addDiagTrace(item.name, "Tx", "Request rejected");
    return;
  }
  addDiagTrace(item.name, "Tx",
               std::string(nba::uds::serviceName(request[0])) + "  " +
                   nba::uds::bytesToHex(request, false));
}

void App::addDiagTrace(const std::string& feature,
                       const std::string& message,
                       const std::string& content) {
  DiagTrace trace;
  trace.time = nowTime();
  trace.feature = feature;
  trace.message = message;
  trace.content = content;
  diag_trace_.push_back(std::move(trace));
  while (diag_trace_.size() > 2000) {
    diag_trace_.pop_front();
  }
}

void App::handleUdsResponse(const nba::uds::Response& response) {
  DiagItem* item = nullptr;
  if (diag_pending_item_ >= 0 &&
      diag_pending_item_ < static_cast<int>(diag_items_.size())) {
    item = &diag_items_[static_cast<std::size_t>(diag_pending_item_)];
  }
  const std::string feature = item != nullptr ? item->name : "UDS";

  if (response.result == nba::uds::Result::Timeout) {
    addDiagTrace(feature, "Rx", "Timeout");
    if (item != nullptr) {
      item->value = "Timeout";
    }
    diag_pending_item_ = -1;
    return;
  }
  if (response.result == nba::uds::Result::Negative) {
    const std::string text = nba::uds::nrcText(response.nrc);
    addDiagTrace(feature, "Rx",
                 nba::uds::bytesToHex(response.data, false) + "  " + text);
    if (item != nullptr) {
      item->value = text;
    }
    diag_pending_item_ = -1;
    return;
  }

  addDiagTrace(feature, "Rx",
               nba::uds::bytesToHex(response.data, false));
  if (item != nullptr) {
    std::string value = "OK";
    if (response.sid == 0x62 && response.data.size() >= 3) {
      const std::vector<std::uint8_t> payload(response.data.begin() + 3,
                                              response.data.end());
      bool printable = !payload.empty();
      for (std::uint8_t byte : payload) {
        if (byte < 0x20 || byte > 0x7E) {
          printable = false;
          break;
        }
      }
      value = printable ? std::string(payload.begin(), payload.end())
                        : nba::uds::bytesToHex(payload, false);
    }
    item->value = value;
  }
  diag_pending_item_ = -1;
}

void App::sendRawDiagnostic(const std::string& hex) {
  std::vector<std::uint8_t> pdu;
  if (!nba::uds::parseHex(hex, pdu) || pdu.empty()) {
    addDiagTrace("CLI", "Tx", "Invalid request");
    return;
  }
  if (tx_driver_ == nullptr) {
    addDiagTrace("CLI", "Tx", "No transmit driver");
    return;
  }
  if (uds_.busy()) {
    addDiagTrace("CLI", "Tx", "UDS busy");
    return;
  }

  nba::uds::Config config;
  config.request_id = static_cast<std::uint32_t>(diag_req_id_);
  config.response_id = static_cast<std::uint32_t>(diag_resp_id_);
  config.extended_id = diag_extended_id_;
  config.p2_ms = static_cast<std::uint32_t>(diag_p2_ms_ > 0 ? diag_p2_ms_ : 1);
  config.p2_extended_ms = config.p2_ms * 5;
  config.st_min_ms = static_cast<std::uint8_t>(
      diag_stmin_ms_ < 0 ? 0 : (diag_stmin_ms_ > 255 ? 255 : diag_stmin_ms_));
  config.block_size = static_cast<std::uint8_t>(
      diag_block_size_ < 0 ? 0 : (diag_block_size_ > 255 ? 255 : diag_block_size_));
  config.tester_present = diag_tester_present_;
  uds_.setConfig(config);

  diag_pending_item_ = -1;
  if (uds_.request(pdu, SDL_GetTicks64())) {
    addDiagTrace("CLI", "Tx", nba::uds::bytesToHex(pdu, false));
  } else {
    addDiagTrace("CLI", "Tx", "Request rejected");
  }
}

void App::drawDiagnostics() {
  if (!show_diagnostics_) {
    return;
  }
  ImGui::SetNextWindowSize(ImVec2(1080, 680), ImGuiCond_FirstUseEver);
  if (!ImGui::Begin("Diagnostic Console", &show_diagnostics_)) {
    ImGui::End();
    return;
  }

  const char* tx_name = "none";
  if (tx_driver_ != nullptr) {
    tx_name = active_source_ == simulation_.get() ? "simulation" : "socketcan";
  }
  ImGui::Text("Transmit on: %s", tx_name);
  ImGui::SameLine();
  ImGui::TextDisabled("(UDS / ISO-TP)");
  ImGui::Separator();

  unsigned int request_id = static_cast<unsigned int>(diag_req_id_);
  unsigned int response_id = static_cast<unsigned int>(diag_resp_id_);
  ImGui::SetNextItemWidth(110);
  if (ImGui::InputScalar("Req ID", ImGuiDataType_U32, &request_id, nullptr,
                         nullptr, "%03X")) {
    diag_req_id_ = static_cast<int>(request_id);
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(110);
  if (ImGui::InputScalar("Resp ID", ImGuiDataType_U32, &response_id, nullptr,
                         nullptr, "%03X")) {
    diag_resp_id_ = static_cast<int>(response_id);
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(80);
  ImGui::InputInt("P2", &diag_p2_ms_, 0, 0);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(70);
  ImGui::InputInt("STmin", &diag_stmin_ms_, 0, 0);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(60);
  ImGui::InputInt("BS", &diag_block_size_, 0, 0);
  ImGui::SameLine();
  ImGui::Checkbox("Extended", &diag_extended_id_);
  ImGui::SameLine();
  ImGui::Checkbox("Tester present", &diag_tester_present_);

  nba::uds::Config config;
  config.request_id = static_cast<std::uint32_t>(diag_req_id_);
  config.response_id = static_cast<std::uint32_t>(diag_resp_id_);
  config.extended_id = diag_extended_id_;
  config.p2_ms = static_cast<std::uint32_t>(diag_p2_ms_ > 0 ? diag_p2_ms_ : 1);
  config.p2_extended_ms = config.p2_ms * 5;
  config.st_min_ms = static_cast<std::uint8_t>(
      diag_stmin_ms_ < 0 ? 0 : (diag_stmin_ms_ > 255 ? 255 : diag_stmin_ms_));
  config.block_size = static_cast<std::uint8_t>(
      diag_block_size_ < 0 ? 0 : (diag_block_size_ > 255 ? 255 : diag_block_size_));
  config.tester_present = diag_tester_present_;
  uds_.setConfig(config);

  ImGui::BeginChild("##diag_tree", ImVec2(300, 360), ImGuiChildFlags_Borders);
  std::string current_group;
  bool group_open = false;
  for (int i = 0; i < static_cast<int>(diag_items_.size()); ++i) {
    const DiagItem& item = diag_items_[static_cast<std::size_t>(i)];
    if (item.group != current_group) {
      if (!current_group.empty() && group_open) {
        ImGui::TreePop();
      }
      current_group = item.group;
      group_open = ImGui::TreeNodeEx(current_group.c_str(),
                                     ImGuiTreeNodeFlags_SpanAvailWidth |
                                         ImGuiTreeNodeFlags_DefaultOpen);
    }
    if (!group_open) {
      continue;
    }
    ImGui::PushID(i);
    if (ImGui::Selectable(item.name.c_str(), diag_selected_ == i)) {
      selectDiagItem(i);
    }
    ImGui::PopID();
  }
  if (!current_group.empty() && group_open) {
    ImGui::TreePop();
  }
  ImGui::EndChild();

  ImGui::SameLine();
  ImGui::BeginChild("##diag_details", ImVec2(0, 360),
                    ImGuiChildFlags_Borders);
  if (diag_selected_ >= 0 &&
      diag_selected_ < static_cast<int>(diag_items_.size())) {
    DiagItem& item = diag_items_[static_cast<std::size_t>(diag_selected_)];
    ImGui::Text("%s / %s", item.group.c_str(), item.name.c_str());
    ImGui::InputTextMultiline("##request", diag_request_edit_,
                              sizeof(diag_request_edit_), ImVec2(-1, 64));
    ImGui::Checkbox("Cycle", &item.cycle);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90);
    ImGui::InputInt("ms", &item.cycle_ms, 0, 0);
    if (ImGui::Button("Send")) {
      sendDiagItem(diag_selected_);
    }
    if (diag_pending_item_ == diag_selected_) {
      ImGui::SameLine();
      ImGui::TextDisabled("waiting for response...");
    }
    ImGui::Separator();
    ImGui::Text("Request: %s",
                nba::uds::bytesToHex(item.request, false).c_str());
    ImGui::Text("Value: %s %s", item.value.c_str(), item.unit.c_str());
  } else {
    ImGui::TextDisabled("Select a diagnostic item.");
  }
  ImGui::EndChild();

  ImGui::BeginChild("##diag_trace", ImVec2(0, 200), ImGuiChildFlags_Borders);
  const ImGuiTableFlags trace_flags =
      ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
      ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
  if (ImGui::BeginTable("##diag_trace_table", 4, trace_flags)) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, 90.0F);
    ImGui::TableSetupColumn("Feature", ImGuiTableColumnFlags_WidthFixed,
                            150.0F);
    ImGui::TableSetupColumn("Message", ImGuiTableColumnFlags_WidthStretch,
                            3.0F);
    ImGui::TableSetupColumn("Content", ImGuiTableColumnFlags_WidthStretch,
                            3.0F);
    ImGui::TableHeadersRow();
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(diag_trace_.size()));
    while (clipper.Step()) {
      for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
        const DiagTrace& entry =
            diag_trace_[static_cast<std::size_t>(row)];
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(entry.time.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(entry.feature.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(entry.message.c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(entry.content.c_str());
      }
    }
    ImGui::EndTable();
  }
  ImGui::EndChild();

  ImGui::End();
}

void App::buildDefaultLayout(unsigned int dockspace_id) {
  const ImGuiID id = static_cast<ImGuiID>(dockspace_id);
  ImGui::DockBuilderRemoveNode(id);
  ImGui::DockBuilderAddNode(id, ImGuiDockNodeFlags_DockSpace);
  ImGui::DockBuilderSetNodeSize(id, ImGui::GetMainViewport()->WorkSize);

  ImGuiID left = 0;
  ImGuiID right = 0;
  ImGuiID left_bottom = 0;
  ImGuiID right_bottom = 0;
  ImGui::DockBuilderSplitNode(id, ImGuiDir_Left, 0.42F, &left, &right);
  ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.38F, &left_bottom,
                              &left);
  ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.42F, &right_bottom,
                              &right);

  ImGui::DockBuilderDockWindow("Simulation Setup", left);
  ImGui::DockBuilderDockWindow("Statistics", left_bottom);
  ImGui::DockBuilderDockWindow("Measurement Setup", right);
  ImGui::DockBuilderDockWindow("Notifications", right_bottom);
  ImGui::DockBuilderDockWindow("Diagnostic Console", right_bottom);
  ImGui::DockBuilderDockWindow("CAN IG / Transmit", right_bottom);
  ImGui::DockBuilderDockWindow("Signal graph", right_bottom);
  ImGui::DockBuilderDockWindow("Trace", right_bottom);
  ImGui::DockBuilderFinish(id);
}

void App::updateStats(const nba::bus::CanFrame& frame) {
  const std::uint32_t key =
      frame.id | (frame.isExtended() ? 0x80000000U : 0U);
  ++id_counts_[key];
  if (frame.fd) {
    ++stats_fd_;
  }
  if (frame.error) {
    ++stats_errors_;
  }
}

void App::resetStats() {
  id_counts_.clear();
  stats_fd_ = 0;
  stats_errors_ = 0;
}

void App::drawStatistics() {
  const std::uint64_t total = frames_.totalFrames();
  ImGui::Text("Frames: %llu   IDs: %zu   FD: %llu   Errors: %llu   %.1f FPS",
              static_cast<unsigned long long>(total), id_counts_.size(),
              static_cast<unsigned long long>(stats_fd_),
              static_cast<unsigned long long>(stats_errors_),
              ImGui::GetIO().Framerate);
  if (ImGui::Button("Reset statistics")) {
    resetStats();
  }
  ImGui::Separator();

  const ImGuiTableFlags flags =
      ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
      ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp;
  if (ImGui::BeginTable("##statistics", 3, flags)) {
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthStretch, 1.0F);
    ImGui::TableSetupColumn("Count", ImGuiTableColumnFlags_WidthStretch,
                            1.0F);
    ImGui::TableSetupColumn("Share", ImGuiTableColumnFlags_WidthStretch,
                            1.0F);
    ImGui::TableHeadersRow();

    for (const auto& [key, count] : id_counts_) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      const bool extended = (key & 0x80000000U) != 0;
      ImGui::Text("0x%0*X", extended ? 8 : 3, key & 0x7FFFFFFFU);
      ImGui::TableNextColumn();
      ImGui::Text("%llu", static_cast<unsigned long long>(count));
      ImGui::TableNextColumn();
      ImGui::Text("%.2f%%", total > 0 ? 100.0 * count / total : 0.0);
    }
    ImGui::EndTable();
  }
}

void App::drawGraph(const char* id, std::vector<GraphNode>& nodes,
                    std::vector<GraphLink>& links, int& selected,
                    int& dragging, float& drag_dx, float& drag_dy,
                    const char* add_label, bool& initialized,
                    const std::function<void(int)>& on_activate) {
  (void)initialized;
  if (add_label != nullptr && ImGui::Button(add_label)) {
    GraphNode node;
    node.name = "ECU";
    node.subtitle = "CANoeILNLV";
    node.x = 30.0F + static_cast<float>((nodes.size() * 30) % 200);
    node.y = 30.0F + static_cast<float>((nodes.size() * 20) % 160);
    nodes.push_back(node);
  }
  if (add_label != nullptr) {
    ImGui::SameLine();
  }
  ImGui::TextDisabled("Drag nodes. Double-click outputs to open them.");

  ImGui::BeginChild(id, ImVec2(0, 0), ImGuiChildFlags_Borders,
                    ImGuiWindowFlags_HorizontalScrollbar);
  ImVec2 origin = ImGui::GetCursorScreenPos();
  ImVec2 size = ImGui::GetContentRegionAvail();
  if (size.x < 700.0F) {
    size.x = 700.0F;
  }
  if (size.y < 420.0F) {
    size.y = 420.0F;
  }
  ImGui::InvisibleButton("##graph_canvas", size);
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 node_size(130.0F, 62.0F);

  draw->AddRectFilled(origin,
                      ImVec2(origin.x + size.x, origin.y + size.y),
                      IM_COL32(18, 18, 22, 255));
  for (float x = 0; x < size.x; x += 32.0F) {
    draw->AddLine(ImVec2(origin.x + x, origin.y),
                  ImVec2(origin.x + x, origin.y + size.y),
                  IM_COL32(32, 32, 38, 255));
  }
  for (float y = 0; y < size.y; y += 32.0F) {
    draw->AddLine(ImVec2(origin.x, origin.y + y),
                  ImVec2(origin.x + size.x, origin.y + y),
                  IM_COL32(32, 32, 38, 255));
  }

  const auto node_rect = [&](int index) {
    const ImVec2 position(origin.x + nodes[index].x,
                          origin.y + nodes[index].y);
    return std::make_pair(position,
                          ImVec2(position.x + node_size.x,
                                 position.y + node_size.y));
  };

  for (const auto& link : links) {
    if (link.from < 0 || link.to < 0 ||
        link.from >= static_cast<int>(nodes.size()) ||
        link.to >= static_cast<int>(nodes.size())) {
      continue;
    }
    const auto from_rect = node_rect(link.from);
    const auto to_rect = node_rect(link.to);
    const ImVec2 from(from_rect.second.x,
                      (from_rect.first.y + from_rect.second.y) * 0.5F);
    const ImVec2 to(to_rect.first.x,
                    (to_rect.first.y + to_rect.second.y) * 0.5F);
    draw->AddLine(from, to, IM_COL32(100, 150, 220, 180), 2.0F);
    draw->AddTriangleFilled(to, ImVec2(to.x - 7, to.y - 4),
                            ImVec2(to.x - 7, to.y + 4),
                            IM_COL32(100, 150, 220, 220));
  }

  const ImVec2 mouse = ImGui::GetIO().MousePos;
  if (ImGui::IsItemClicked(0)) {
    int hit = -1;
    for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
      const auto rect = node_rect(i);
      if (mouse.x >= rect.first.x && mouse.x <= rect.second.x &&
          mouse.y >= rect.first.y && mouse.y <= rect.second.y) {
        hit = i;
        break;
      }
    }
    if (hit >= 0) {
      selected = hit;
      dragging = hit;
      drag_dx = mouse.x - node_rect(hit).first.x;
      drag_dy = mouse.y - node_rect(hit).first.y;
      if (ImGui::IsMouseDoubleClicked(0) && on_activate) {
        on_activate(hit);
      }
    }
  }
  if (dragging >= 0 && dragging < static_cast<int>(nodes.size()) &&
      ImGui::IsMouseDragging(0)) {
    nodes[dragging].x = mouse.x - origin.x - drag_dx;
    nodes[dragging].y = mouse.y - origin.y - drag_dy;
    nodes[dragging].x = std::max(0.0F, nodes[dragging].x);
    nodes[dragging].y = std::max(0.0F, nodes[dragging].y);
  }
  if (!ImGui::IsMouseDown(0)) {
    dragging = -1;
  }
  if (ImGui::IsKeyPressed(ImGuiKey_Delete) && selected >= 0 &&
      selected < static_cast<int>(nodes.size())) {
    nodes.erase(nodes.begin() + selected);
    std::vector<GraphLink> kept;
    for (auto link : links) {
      if (link.from == selected || link.to == selected) {
        continue;
      }
      if (link.from > selected) {
        --link.from;
      }
      if (link.to > selected) {
        --link.to;
      }
      kept.push_back(link);
    }
    links = std::move(kept);
    selected = -1;
    dragging = -1;
  }

  for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
    const auto rect = node_rect(i);
    const bool is_selected = selected == i;
    const bool is_network = nodes[i].network;
    const bool is_output = nodes[i].action != 0;
    ImU32 fill = is_network
                     ? IM_COL32(70, 90, 120, 255)
                     : (is_output ? IM_COL32(45, 80, 110, 255)
                                  : IM_COL32(55, 65, 80, 255));
    if (is_selected) {
      fill = IM_COL32(60, 110, 160, 255);
    }
    draw->AddRectFilled(rect.first, rect.second, fill, 5.0F);
    draw->AddRect(rect.first, rect.second,
                  is_selected ? IM_COL32(150, 210, 255, 255)
                              : IM_COL32(110, 120, 140, 255),
                  5.0F, 0, 1.5F);
    const ImVec2 title_size = ImGui::CalcTextSize(nodes[i].name.c_str());
    draw->AddText(ImVec2(rect.first.x + (node_size.x - title_size.x) * 0.5F,
                         rect.first.y + 10.0F),
                  IM_COL32(235, 240, 245, 255), nodes[i].name.c_str());
    if (!nodes[i].subtitle.empty()) {
      const ImVec2 subtitle_size =
          ImGui::CalcTextSize(nodes[i].subtitle.c_str());
      draw->AddText(
          ImVec2(rect.first.x + (node_size.x - subtitle_size.x) * 0.5F,
                 rect.first.y + 34.0F),
          IM_COL32(160, 180, 200, 255), nodes[i].subtitle.c_str());
    }
  }

  ImGui::EndChild();
}

void App::drawSimulationSetup() {
  if (!sim_initialized_) {
    sim_nodes_ = {
        {"ECU Engine", "CANoeILNLV", 20.0F, 40.0F, 0, false},
        {"ECU Light", "CANoeILNLV", 160.0F, 40.0F, 0, false},
        {"ECU Radiation", "Prog", 300.0F, 40.0F, 0, false},
        {"ECU Display", "CANoeILNLV", 90.0F, 190.0F, 0, false},
        {"Network CAN 1", "bus", 420.0F, 135.0F, 0, true},
    };
    sim_links_ = {{0, 4}, {1, 4}, {2, 4}, {3, 4}};
    sim_initialized_ = true;
  }
  drawGraph("##simulation_graph", sim_nodes_, sim_links_, sim_selected_,
            sim_dragging_, sim_drag_dx_, sim_drag_dy_, "Add ECU",
            sim_initialized_, {});
}

void App::drawMeasurementSetup() {
  if (!measure_initialized_) {
    measure_nodes_ = {
        {"Logging", "", 40.0F, 40.0F, 0, false},
        {"Online", "", 150.0F, 110.0F, 0, false},
        {"Offline", "", 40.0F, 120.0F, 0, false},
        {"CFB", "", 260.0F, 110.0F, 0, false},
        {"CAN Statistics", "output", 420.0F, 20.0F, 1, false},
        {"Trace", "output", 420.0F, 90.0F, 2, false},
        {"Data", "output", 420.0F, 160.0F, 3, false},
        {"State Tracker", "output", 420.0F, 230.0F, 4, false},
        {"Graphic", "output", 420.0F, 300.0F, 5, false},
        {"Logging", "output", 420.0F, 370.0F, 6, false},
    };
    measure_links_ = {{0, 3}, {1, 3}, {2, 3}, {3, 4}, {3, 5},
                      {3, 6}, {3, 7}, {3, 8}, {3, 9}};
    measure_initialized_ = true;
  }
  drawGraph(
      "##measurement_graph", measure_nodes_, measure_links_,
      measure_selected_, measure_dragging_, measure_drag_dx_,
      measure_drag_dy_, nullptr, measure_initialized_, [this](int index) {
        if (index < 0 || index >= static_cast<int>(measure_nodes_.size())) {
          return;
        }
        switch (measure_nodes_[static_cast<std::size_t>(index)].action) {
          case 1:
            show_statistics_ = true;
            break;
          case 2:
          case 3:
            show_trace_ = true;
            break;
          case 4:
            show_notifications_ = true;
            break;
          case 5:
            show_graph_ = true;
            break;
          case 6:
            startLoggingDialog();
            break;
          default:
            break;
        }
      });
}

void App::loadSplash() {
#if defined(NBA_SPLASH_PATH)
  loadBmpTexture(NBA_SPLASH_PATH, splash_texture_, splash_width_,
                 splash_height_);
  splash_start_ms_ = SDL_GetTicks64();
  splash_visible_ = splash_texture_ != 0;
#endif
}

void App::loadIcon() {
#if defined(NBA_APP_ICON_PATH)
  loadBmpTexture(NBA_APP_ICON_PATH, icon_texture_, icon_width_, icon_height_);
#endif
}

void App::drawSplash() {
  if (!splash_visible_ || splash_texture_ == 0) {
    return;
  }
  const Uint64 now = SDL_GetTicks64();
  const bool can_dismiss = now - splash_start_ms_ > 300;
  if (now - splash_start_ms_ > 2200 ||
      (can_dismiss && (ImGui::IsMouseClicked(0) ||
                       ImGui::IsKeyPressed(ImGuiKey_Escape)))) {
    splash_visible_ = false;
    return;
  }

  ImGuiViewport* viewport = ImGui::GetMainViewport();
  ImDrawList* draw = ImGui::GetForegroundDrawList(viewport);
  draw->AddRectFilled(viewport->Pos,
                      ImVec2(viewport->Pos.x + viewport->Size.x,
                             viewport->Pos.y + viewport->Size.y),
                      IM_COL32(5, 5, 8, 255));
  const float scale = std::min(
      1.2F, std::min(viewport->Size.x * 0.8F / splash_width_,
                     viewport->Size.y * 0.8F / splash_height_));
  const ImVec2 image_size(splash_width_ * scale, splash_height_ * scale);
  const ImVec2 p0(viewport->Pos.x + (viewport->Size.x - image_size.x) * 0.5F,
                  viewport->Pos.y + (viewport->Size.y - image_size.y) * 0.5F);
  draw->AddImage(static_cast<ImTextureID>(splash_texture_), p0,
                 ImVec2(p0.x + image_size.x, p0.y + image_size.y));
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
  if (icon_texture_ != 0) {
    const float icon_size = 96.0F;
    ImGui::Image(static_cast<ImTextureID>(icon_texture_),
                 ImVec2(icon_size, icon_size));
    ImGui::SameLine();
    ImGui::BeginGroup();
  }
  ImGui::Text("Novo Bus Analyzer");
  ImGui::Text("Portable CAN analysis and simulation tool");
  ImGui::Text("UI: Dear ImGui / SDL2 / OpenGL");
  if (icon_texture_ != 0) {
    ImGui::EndGroup();
  }
  ImGui::Separator();
  if (ImGui::Button("Close", ImVec2(120, 0))) {
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
}

void App::draw() {
  frames_.drain([this](const nba::bus::CanFrame& frame) {
    updateStats(frame);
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
  uds_.tick(SDL_GetTicks64());

  if (tx_driver_ != nullptr) {
    const Uint64 diag_now = SDL_GetTicks64();
    for (int i = 0; i < static_cast<int>(diag_items_.size()); ++i) {
      DiagItem& item = diag_items_[static_cast<std::size_t>(i)];
      if (!item.cycle || item.cycle_ms <= 0 || uds_.busy()) {
        continue;
      }
      if (diag_now - item.last_send_ms >=
          static_cast<std::uint64_t>(item.cycle_ms)) {
        sendDiagItem(i);
      }
    }
  }

  if (tx_driver_ != nullptr) {
    const Uint64 now = SDL_GetTicks64();
    for (auto& message : ig_messages_) {
      if (!message.enabled ||
          message.trigger != nba::ig::Trigger::Periodic) {
        continue;
      }
      const std::uint32_t period =
          message.period_ms > 0 ? message.period_ms : 10;
      if (now - message.last_send_ms < period) {
        continue;
      }
      message.last_send_ms = now;
      if (!message.signals.empty()) {
        nba::ig::applyGenerators(message);
      }
      sendIgMessage(message);
    }
  }

  drawMenuBar();

  const ImGuiID dockspace =
      ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());
  if (default_layout_needed_) {
    buildDefaultLayout(dockspace);
    default_layout_needed_ = false;
    config_.docking_layout_initialized = true;
    saveConfig();
  }

  if (show_simulation_) {
    if (ImGui::Begin("Simulation Setup", &show_simulation_)) {
      drawSimulationSetup();
    }
    ImGui::End();
  }
  if (show_measurement_) {
    if (ImGui::Begin("Measurement Setup", &show_measurement_)) {
      drawMeasurementSetup();
    }
    ImGui::End();
  }
  if (show_statistics_) {
    if (ImGui::Begin("Statistics", &show_statistics_)) {
      drawStatistics();
    }
    ImGui::End();
  }
  if (show_notifications_) {
    if (ImGui::Begin("Notifications", &show_notifications_)) {
      drawNotifications();
    }
    ImGui::End();
  }
  if (show_trace_) {
    if (ImGui::Begin("Trace", &show_trace_)) {
      drawFrameTable();
    }
    ImGui::End();
  }

  drawSignalGraph();
  drawIgWindow();
  drawDiagnostics();
  drawFilterDialog();
  drawAboutDialog();
  file_dialog_.draw();
  drawSplash();
}
