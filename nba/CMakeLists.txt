cmake_minimum_required(VERSION 3.27)

project(NovoBusAnalyzer LANGUAGES CXX)

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(NBA_BUILD_QT_GUI "Build the Qt 6 application" OFF)
option(NBA_BUILD_IMGUI_APP "Build the Dear ImGui application" ON)
option(NBA_BUILD_TESTS "Build unit tests" ON)
option(NBA_BUILD_TOOLS "Build command line tools" ON)
option(NBA_ENABLE_SOCKETCAN "Build the Linux SocketCAN driver" ON)
option(NBA_BUILD_IMGUI_PROTOTYPE "Build the Dear ImGui trace prototype" OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

add_subdirectory(core)

if(NBA_BUILD_IMGUI_APP OR NBA_BUILD_IMGUI_PROTOTYPE)
  add_subdirectory(third_party/imgui)
endif()

add_subdirectory(drivers)

if(NBA_BUILD_IMGUI_APP)
  add_subdirectory(imgui-app)
endif()

if(NBA_BUILD_IMGUI_PROTOTYPE)
  add_subdirectory(prototypes/imgui_trace)
endif()

if(NBA_BUILD_QT_GUI)
  add_subdirectory(uimodels)
endif()

if(NBA_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(NBA_BUILD_QT_GUI)
  add_subdirectory(ui)
endif()

if(NBA_BUILD_TOOLS)
  add_subdirectory(tools)
endif()
