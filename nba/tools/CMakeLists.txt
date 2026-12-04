if(TARGET nba::socketcan)
  add_subdirectory(can_probe)
endif()

if(TARGET nba::ui_models)
  add_subdirectory(frame_bench)
endif()
