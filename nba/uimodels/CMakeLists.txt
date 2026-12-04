find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui)

# Qt models shared by the application and command line tools. No Widgets
# dependency, so tools can link them without a GUI.
add_library(nba_ui_models STATIC
  FrameTableModel.cpp
  FrameTableModel.h
  NotificationModel.cpp
  NotificationModel.h
  NotificationFilterModel.cpp
  NotificationFilterModel.h
)
target_include_directories(nba_ui_models PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}"
)
target_link_libraries(nba_ui_models PUBLIC nba::core Qt6::Core Qt6::Gui)
target_compile_features(nba_ui_models PUBLIC cxx_std_17)
set_target_properties(nba_ui_models PROPERTIES AUTOMOC ON)
add_library(nba::ui_models ALIAS nba_ui_models)
