add_executable(frame_bench main.cpp)
target_link_libraries(frame_bench PRIVATE nba::ui_models)

if(NBA_BUILD_TESTS)
  add_test(NAME model_benchmark
    COMMAND frame_bench 100000
      "${CMAKE_SOURCE_DIR}/../Examples/TestAutomation/CAN_Database.dbf"
  )
endif()
