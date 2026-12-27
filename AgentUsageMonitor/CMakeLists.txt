find_package(nlohmann_json CONFIG REQUIRED)
find_package(Threads REQUIRED)

add_library(aum_core STATIC
    core/usage.cpp
    platform/environment.cpp
    platform/error.cpp
    platform/local_file.cpp
    platform/sqlite.cpp
    platform/watcher.cpp
    platform/worker.cpp
    collectors/collector.cpp
    collectors/detection.cpp
    collectors/claude.cpp
    collectors/sqlite_usage.cpp
    process/agents.cpp
    process/locations.cpp
    process/table.cpp
    ui/live.cpp
    ui/report.cpp
    ui/updates.cpp
)
aum_defaults(aum_core)
target_include_directories(aum_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(aum_core PRIVATE
    nlohmann_json::nlohmann_json unofficial::sqlite3::sqlite3 Threads::Threads)

if(NOT AUM_BUILD_GUI)
    return()
endif()

if(WIN32)
    enable_language(RC)
    add_executable(AgentUsageMonitor WIN32
        ui/windows/main.cpp ui/windows/list.cpp ui/windows/tray.cpp ui/windows/window.rc ui/windows/app.manifest)
    target_compile_definitions(AgentUsageMonitor PRIVATE
        UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
    target_link_libraries(AgentUsageMonitor PRIVATE comctl32 shell32 uxtheme user32 gdi32)
    if(MSVC)
        # Resolve static imports from the application directory or System32.
        target_compile_options(AgentUsageMonitor PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/guard:cf>)
        target_compile_options(aum_core PRIVATE /guard:cf)
        target_link_options(AgentUsageMonitor PRIVATE /DEPENDENTLOADFLAG:0xA00 /guard:cf /DYNAMICBASE /NXCOMPAT)
    endif()
    option(AUM_WINUI "Use WinUI 3 when the Windows App Runtime is available" ON)
    if(AUM_WINUI)
        include(ui/windows/winui.cmake)
        aum_enable_winui(AgentUsageMonitor)
    endif()
    if(MINGW)
        target_link_options(AgentUsageMonitor PRIVATE -municode)
    endif()
elseif(APPLE)
    enable_language(OBJCXX)
    add_executable(AgentUsageMonitor MACOSX_BUNDLE ui/macos/main.mm)
    set_target_properties(AgentUsageMonitor PROPERTIES
        OBJCXX_STANDARD 23 OBJCXX_STANDARD_REQUIRED ON
        MACOSX_BUNDLE_GUI_IDENTIFIER org.agentusagemonitor.desktop
        MACOSX_BUNDLE_BUNDLE_NAME "Agent Usage Monitor"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
    target_compile_options(AgentUsageMonitor PRIVATE -fobjc-arc)
    target_link_libraries(AgentUsageMonitor PRIVATE "-framework AppKit")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.2)
        cmake_pkg_config(IMPORT gtk4 ">=4.6" REQUIRED NAME GTK4)
    else()
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4>=4.6)
    endif()
    add_executable(AgentUsageMonitor ui/linux/main.cpp ui/linux/tray.cpp)
    target_link_libraries(AgentUsageMonitor PRIVATE PkgConfig::GTK4)
    # Avoid recording build-machine paths or an empty search element in the ELF.
    set_target_properties(AgentUsageMonitor PROPERTIES SKIP_BUILD_RPATH TRUE INSTALL_RPATH "")
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(aum_core PRIVATE -fstack-protector-strong)
        target_compile_options(AgentUsageMonitor PRIVATE -fstack-protector-strong)
        target_link_options(AgentUsageMonitor PRIVATE -Wl,-z,relro,-z,now,-z,noexecstack)
    endif()
else()
    message(FATAL_ERROR "Supported platforms: Windows, macOS, Linux")
endif()

aum_defaults(AgentUsageMonitor)
target_link_libraries(AgentUsageMonitor PRIVATE aum_core)
