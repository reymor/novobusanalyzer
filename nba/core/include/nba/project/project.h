#ifndef NBA_CORE_INCLUDE_NBA_PROJECT_PROJECT_H_
#define NBA_CORE_INCLUDE_NBA_PROJECT_PROJECT_H_

#include <string>

namespace nba::project {

// A saved workspace: database, trace/source, filter and view preferences.
struct Project {
  std::string database_path;
  std::string trace_path;
  std::string interface_name;
  int filter_mode = 0;
  std::string filter_text;
  bool filter_logging = false;
  bool auto_scroll = true;
  double replay_speed = 1.0;
  bool show_graph = false;
  int graph_message = 0;
  int graph_signal = 0;
};

// Simple, versioned key=value format. Unknown keys are ignored on load.
bool save(const std::string& path, const Project& project,
          std::string* error = nullptr);
bool load(const std::string& path, Project& project,
          std::string* error = nullptr);

}  // namespace nba::project

#endif  // NBA_CORE_INCLUDE_NBA_PROJECT_PROJECT_H_
