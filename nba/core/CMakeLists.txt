find_package(Threads REQUIRED)
find_package(ZLIB REQUIRED)

# Protocol definitions (header only).
add_library(nba_protocol INTERFACE)
target_include_directories(nba_protocol INTERFACE
  "${CMAKE_CURRENT_SOURCE_DIR}/protocol"
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_features(nba_protocol INTERFACE cxx_std_17)
add_library(nba::protocol ALIAS nba_protocol)

# Portable core.
add_library(nba_core STATIC
  src/dynamic_library.cpp
  src/dbf_parser.cpp
  src/asc_reader.cpp
  src/asc_writer.cpp
  src/blf_reader.cpp
  src/blf_writer.cpp
  src/trace_reader.cpp
  src/trace_writer.cpp
  src/can_filter.cpp
  src/frame_store.cpp
  src/ig.cpp
  src/project.cpp
  src/uds.cpp
  src/replay.cpp
)
target_include_directories(nba_core PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(nba_core PUBLIC
  nba::protocol
  Threads::Threads
  ZLIB::ZLIB
)
target_compile_features(nba_core PUBLIC cxx_std_17)
add_library(nba::core ALIAS nba_core)
