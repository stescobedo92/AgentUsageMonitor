find_package(GTest CONFIG REQUIRED)
# Copies of this program stand in for agents.
add_executable(waiting_program waiting_program.cpp)
aum_defaults(waiting_program)
add_executable(usage_tests collector_test.cpp core_test.cpp detection_test.cpp live_test.cpp platform_test.cpp process_test.cpp
    sqlite_test.cpp updates_test.cpp usage_test.cpp)
aum_defaults(usage_tests)
add_dependencies(usage_tests waiting_program)
target_compile_definitions(usage_tests PRIVATE AUM_WAITING_PROGRAM="$<TARGET_FILE:waiting_program>")
target_link_libraries(usage_tests PRIVATE aum_core GTest::gtest_main unofficial::sqlite3::sqlite3)
if(WIN32 AND AUM_BUILD_GUI)
    target_sources(usage_tests PRIVATE windows_test.cpp
        ../AgentUsageMonitor/ui/windows/list.cpp ../AgentUsageMonitor/ui/windows/app.manifest)
    target_compile_definitions(usage_tests PRIVATE _WIN32_WINNT=0x0A00 UNICODE _UNICODE)
    target_link_libraries(usage_tests PRIVATE comctl32 uxtheme user32)
endif()
add_executable(fault_tests fault_test.cpp)
aum_defaults(fault_tests)
target_link_libraries(fault_tests PRIVATE aum_core GTest::gtest_main unofficial::sqlite3::sqlite3)
if(WIN32)
    target_sources(fault_tests PRIVATE
        ../AgentUsageMonitor/ui/windows/list.cpp ../AgentUsageMonitor/ui/windows/tray.cpp
        ../AgentUsageMonitor/ui/windows/app.manifest)
    target_compile_definitions(fault_tests PRIVATE _WIN32_WINNT=0x0A00 UNICODE _UNICODE)
    target_link_libraries(fault_tests PRIVATE comctl32 gdi32 shell32 uxtheme user32)
endif()
include(GoogleTest)
gtest_discover_tests(usage_tests)
gtest_discover_tests(fault_tests)
