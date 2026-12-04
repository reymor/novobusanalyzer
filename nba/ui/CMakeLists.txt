find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)

qt_standard_project_setup()

qt_add_executable(novo_bus_analyzer
  main.cpp
  MainWindow.cpp
  MainWindow.h
  FilterDialog.cpp
  FilterDialog.h
)

target_link_libraries(novo_bus_analyzer PRIVATE Qt6::Widgets)
target_link_libraries(novo_bus_analyzer PRIVATE nba::ui_models nba::simulation)

if(TARGET nba::socketcan)
  target_link_libraries(novo_bus_analyzer PRIVATE nba::socketcan)
  target_compile_definitions(novo_bus_analyzer PRIVATE NBA_HAS_SOCKETCAN=1)
endif()

if(NBA_BUILD_TESTS)
  add_test(NAME qt_smoke COMMAND novo_bus_analyzer --self-test)
  set_tests_properties(qt_smoke PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  )

  add_test(NAME qt_frames COMMAND novo_bus_analyzer --frames 3)
  set_tests_properties(qt_frames PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  )

  add_test(NAME qt_replay
    COMMAND novo_bus_analyzer
      --trace "${CMAKE_SOURCE_DIR}/tests/data/can_trace.asc"
      --database "${CMAKE_SOURCE_DIR}/../Examples/TestAutomation/CAN_Database.dbf"
      --frames 20
  )
  set_tests_properties(qt_replay PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  )

  add_test(NAME qt_replay_blf
    COMMAND novo_bus_analyzer
      --trace "${CMAKE_SOURCE_DIR}/tests/data/can_trace.blf"
      --database "${CMAKE_SOURCE_DIR}/../Examples/TestAutomation/CAN_Database.dbf"
      --frames 20
  )
  set_tests_properties(qt_replay_blf PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  )

  if(TARGET log_check)
    add_test(NAME qt_logging
      COMMAND novo_bus_analyzer
        --trace "${CMAKE_SOURCE_DIR}/tests/data/can_trace.asc"
        --log "${CMAKE_CURRENT_BINARY_DIR}/qt_log.asc"
        --frames 30
    )
    set_tests_properties(qt_logging PROPERTIES
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )

    add_test(NAME qt_logging_check
      COMMAND log_check "${CMAKE_CURRENT_BINARY_DIR}/qt_log.asc"
    )
    set_tests_properties(qt_logging_check PROPERTIES DEPENDS qt_logging)

    add_test(NAME qt_logging_blf
      COMMAND novo_bus_analyzer
        --trace "${CMAKE_SOURCE_DIR}/tests/data/can_trace.asc"
        --log "${CMAKE_CURRENT_BINARY_DIR}/qt_log.blf"
        --frames 30
    )
    set_tests_properties(qt_logging_blf PROPERTIES
      ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )

    add_test(NAME qt_logging_blf_check
      COMMAND log_check "${CMAKE_CURRENT_BINARY_DIR}/qt_log.blf"
    )
    set_tests_properties(qt_logging_blf_check PROPERTIES DEPENDS qt_logging_blf)
  endif()
endif()
