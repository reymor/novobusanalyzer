find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
find_package(OpenGL REQUIRED)

add_library(nba_imgui STATIC
  imgui.cpp
  imgui_draw.cpp
  imgui_tables.cpp
  imgui_widgets.cpp
  backends/imgui_impl_sdl2.cpp
  backends/imgui_impl_opengl3.cpp
)
target_include_directories(nba_imgui PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/backends"
)
target_link_libraries(nba_imgui PUBLIC
  PkgConfig::SDL2
  OpenGL::GL
  ${CMAKE_DL_LIBS}
)
add_library(nba::imgui ALIAS nba_imgui)
