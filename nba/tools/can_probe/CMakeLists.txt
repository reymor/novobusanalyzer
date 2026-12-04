add_executable(can_probe main.cpp)
target_link_libraries(can_probe PRIVATE nba::core nba::socketcan)
