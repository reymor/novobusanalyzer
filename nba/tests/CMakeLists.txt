add_executable(protocol_smoke protocol_smoke.cpp)
target_link_libraries(protocol_smoke PRIVATE nba::protocol)
add_test(NAME protocol_smoke COMMAND protocol_smoke)

add_executable(dynamic_library_test dynamic_library_test.cpp)
target_link_libraries(dynamic_library_test PRIVATE nba::core)
add_test(NAME dynamic_library COMMAND dynamic_library_test)

add_executable(simulation_driver_test simulation_driver_test.cpp)
target_link_libraries(simulation_driver_test PRIVATE nba::simulation)
add_test(NAME simulation_driver COMMAND simulation_driver_test)

add_executable(dbf_parser_test dbf_parser_test.cpp)
target_link_libraries(dbf_parser_test PRIVATE nba::core)
target_compile_definitions(dbf_parser_test PRIVATE
  NBA_REPO_ROOT="${CMAKE_SOURCE_DIR}/.."
)
add_test(NAME dbf_parser COMMAND dbf_parser_test)

add_executable(asc_reader_test asc_reader_test.cpp)
target_link_libraries(asc_reader_test PRIVATE nba::core)
target_compile_definitions(asc_reader_test PRIVATE
  NBA_REPO_ROOT="${CMAKE_SOURCE_DIR}/.."
)
add_test(NAME asc_reader COMMAND asc_reader_test)

add_executable(replay_test replay_test.cpp)
target_link_libraries(replay_test PRIVATE nba::core)
add_test(NAME replay COMMAND replay_test)

add_executable(frame_store_test frame_store_test.cpp)
target_link_libraries(frame_store_test PRIVATE nba::core)
target_compile_definitions(frame_store_test PRIVATE
  NBA_REPO_ROOT="${CMAKE_SOURCE_DIR}/.."
)
add_test(NAME frame_store COMMAND frame_store_test)

add_executable(project_test project_test.cpp)
target_link_libraries(project_test PRIVATE nba::core)
add_test(NAME project COMMAND project_test)

add_executable(ig_test ig_test.cpp)
target_link_libraries(ig_test PRIVATE nba::core)
target_compile_definitions(ig_test PRIVATE
  NBA_REPO_ROOT="${CMAKE_SOURCE_DIR}/.."
)
add_test(NAME ig COMMAND ig_test)

add_executable(uds_test uds_test.cpp)
target_link_libraries(uds_test PRIVATE nba::core)
add_test(NAME uds COMMAND uds_test)

add_executable(blf_reader_test blf_reader_test.cpp)
target_link_libraries(blf_reader_test PRIVATE nba::core)
target_compile_definitions(blf_reader_test PRIVATE
  NBA_REPO_ROOT="${CMAKE_SOURCE_DIR}/.."
)
add_test(NAME blf_reader COMMAND blf_reader_test)

add_executable(asc_writer_test asc_writer_test.cpp)
target_link_libraries(asc_writer_test PRIVATE nba::core)
target_compile_definitions(asc_writer_test PRIVATE
  NBA_REPO_ROOT="${CMAKE_SOURCE_DIR}/.."
)
add_test(NAME asc_writer COMMAND asc_writer_test)

add_executable(can_filter_test can_filter_test.cpp)
target_link_libraries(can_filter_test PRIVATE nba::core)
add_test(NAME can_filter COMMAND can_filter_test)

add_executable(blf_writer_test blf_writer_test.cpp)
target_link_libraries(blf_writer_test PRIVATE nba::core)
target_compile_definitions(blf_writer_test PRIVATE
  NBA_REPO_ROOT="${CMAKE_SOURCE_DIR}/.."
)
add_test(NAME blf_writer COMMAND blf_writer_test)

add_executable(log_check log_check.cpp)
target_link_libraries(log_check PRIVATE nba::core)

if(TARGET nba::socketcan)
  add_executable(can_interface_test can_interface_test.cpp)
  target_link_libraries(can_interface_test PRIVATE nba::socketcan)
  add_test(NAME can_interface COMMAND can_interface_test)

  add_executable(vcan_loopback_test vcan_loopback_test.cpp)
  target_link_libraries(vcan_loopback_test PRIVATE nba::socketcan)
  add_test(NAME vcan_loopback COMMAND vcan_loopback_test)
  set_tests_properties(vcan_loopback PROPERTIES SKIP_RETURN_CODE 77)
endif()
