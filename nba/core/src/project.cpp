#include "nba/project/project.h"

#include <cstdlib>
#include <fstream>
#include <utility>

namespace nba::project {
namespace {

const char* boolText(bool value) { return value ? "1" : "0"; }

bool parseBool(const std::string& value) {
  return value == "1" || value == "true" || value == "True";
}

void setError(std::string* destination, const std::string& message) {
  if (destination != nullptr) {
    *destination = message;
  }
}

}  // namespace

bool save(const std::string& path, const Project& project,
          std::string* error) {
  std::ofstream file(path, std::ios::out | std::ios::trunc);
  if (!file.is_open()) {
    setError(error, "cannot write project: " + path);
    return false;
  }

  file << "version=1\n";
  file << "database=" << project.database_path << '\n';
  file << "trace=" << project.trace_path << '\n';
  file << "interface=" << project.interface_name << '\n';
  file << "filter_mode=" << project.filter_mode << '\n';
  file << "filter_text=" << project.filter_text << '\n';
  file << "filter_logging=" << boolText(project.filter_logging) << '\n';
  file << "auto_scroll=" << boolText(project.auto_scroll) << '\n';
  file << "replay_speed=" << project.replay_speed << '\n';
  file << "show_graph=" << boolText(project.show_graph) << '\n';
  file << "graph_message=" << project.graph_message << '\n';
  file << "graph_signal=" << project.graph_signal << '\n';

  if (!file.good()) {
    setError(error, "failed to write project: " + path);
    return false;
  }
  return true;
}

bool load(const std::string& path, Project& project, std::string* error) {
  std::ifstream file(path);
  if (!file.is_open()) {
    setError(error, "cannot read project: " + path);
    return false;
  }

  Project loaded;
  std::string line;
  while (std::getline(file, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (line.empty() || line.front() == '#') {
      continue;
    }
    const std::size_t equals = line.find('=');
    if (equals == std::string::npos) {
      continue;
    }
    const std::string key = line.substr(0, equals);
    const std::string value = line.substr(equals + 1);

    if (key == "database") {
      loaded.database_path = value;
    } else if (key == "trace") {
      loaded.trace_path = value;
    } else if (key == "interface") {
      loaded.interface_name = value;
    } else if (key == "filter_mode") {
      const int mode = std::atoi(value.c_str());
      loaded.filter_mode = mode < 0 ? 0 : (mode > 2 ? 2 : mode);
    } else if (key == "filter_text") {
      loaded.filter_text = value;
    } else if (key == "filter_logging") {
      loaded.filter_logging = parseBool(value);
    } else if (key == "auto_scroll") {
      loaded.auto_scroll = parseBool(value);
    } else if (key == "replay_speed") {
      const double speed = std::atof(value.c_str());
      loaded.replay_speed = speed > 0.0 ? speed : 1.0;
    } else if (key == "show_graph") {
      loaded.show_graph = parseBool(value);
    } else if (key == "graph_message") {
      loaded.graph_message = std::atoi(value.c_str());
    } else if (key == "graph_signal") {
      loaded.graph_signal = std::atoi(value.c_str());
    }
  }

  project = std::move(loaded);
  return true;
}

}  // namespace nba::project
