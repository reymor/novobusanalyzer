// Round-trip the project serializer.

#include <cstdio>
#include <iostream>
#include <string>

#include "nba/project/project.h"

int main() {
  nba::project::Project project;
  project.database_path = "/data/can.dbf";
  project.trace_path = "/logs/run.asc";
  project.interface_name = "vcan0";
  project.filter_mode = 2;
  project.filter_text = "0x100, 0x7B";
  project.filter_logging = true;
  project.auto_scroll = false;
  project.replay_speed = 4.0;
  project.show_graph = true;
  project.graph_message = 1;
  project.graph_signal = 3;

  const std::string path = "project_test_output.nba";
  std::string error;
  if (!nba::project::save(path, project, &error)) {
    std::cerr << "save: " << error << '\n';
    return 1;
  }

  nba::project::Project loaded;
  if (!nba::project::load(path, loaded, &error)) {
    std::cerr << "load: " << error << '\n';
    std::remove(path.c_str());
    return 2;
  }
  std::remove(path.c_str());

  if (loaded.database_path != project.database_path ||
      loaded.trace_path != project.trace_path ||
      loaded.interface_name != project.interface_name ||
      loaded.filter_mode != project.filter_mode ||
      loaded.filter_text != project.filter_text ||
      loaded.filter_logging != project.filter_logging ||
      loaded.auto_scroll != project.auto_scroll ||
      loaded.replay_speed != project.replay_speed ||
      loaded.show_graph != project.show_graph ||
      loaded.graph_message != project.graph_message ||
      loaded.graph_signal != project.graph_signal) {
    std::cerr << "project round-trip mismatch\n";
    return 3;
  }

  return 0;
}
