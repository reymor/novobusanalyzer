if(TARGET nba::socketcan)
  add_subdirectory(can_probe)
endif()

add_subdirectory(frame_bench)
