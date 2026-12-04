add_subdirectory(simulation)

if(NBA_ENABLE_SOCKETCAN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_subdirectory(socketcan)
endif()
