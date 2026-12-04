add_library(nba_socketcan STATIC
  socketcan_driver.cpp
  socketcan_driver.h
)
target_include_directories(nba_socketcan PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}"
)
target_link_libraries(nba_socketcan PUBLIC nba::core)
add_library(nba::socketcan ALIAS nba_socketcan)
