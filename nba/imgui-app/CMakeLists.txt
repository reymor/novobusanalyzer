add_executable(novo_bus_analyzer_imgui
  main.cpp
  App.cpp
  App.h
  FileDialog.cpp
  FileDialog.h
)

target_link_libraries(novo_bus_analyzer_imgui PRIVATE
  nba::core
  nba::simulation
  nba::imgui
)

if(TARGET nba::socketcan)
  target_link_libraries(novo_bus_analyzer_imgui PRIVATE nba::socketcan)
  target_compile_definitions(novo_bus_analyzer_imgui PRIVATE NBA_HAS_SOCKETCAN=1)
endif()

target_compile_definitions(novo_bus_analyzer_imgui PRIVATE
  NBA_SPLASH_PATH="${CMAKE_SOURCE_DIR}/resources/splash.bmp"
  NBA_APP_ICON_PATH="${CMAKE_SOURCE_DIR}/resources/app_icon.bmp"
)
