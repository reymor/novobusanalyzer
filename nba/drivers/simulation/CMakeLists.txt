add_library(nba_simulation STATIC
  simulation_driver.cpp
  simulation_driver.h
)
target_include_directories(nba_simulation PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}"
)
target_link_libraries(nba_simulation PUBLIC nba::core)
add_library(nba::simulation ALIAS nba_simulation)
