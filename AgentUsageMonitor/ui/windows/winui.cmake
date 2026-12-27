# Project-local NuGet inputs. No runtime installer, registration, or global
# package restore. Only the bootstrap DLL is copied next to the executable.
set(AUM_SDK_CACHE "${CMAKE_BINARY_DIR}/_deps/winui" CACHE PATH "WinUI SDK download cache")

function(aum_sdk_package name package version hash)
    set(archive "${AUM_SDK_CACHE}/${package}-${version}.zip")
    set(directory "${AUM_SDK_CACHE}/${package}-${version}")
    # Recheck cached archives at configure time and refresh all selected files.
    # A stamp next to an extracted DLL cannot establish its integrity.
    file(MAKE_DIRECTORY "${AUM_SDK_CACHE}")
    file(DOWNLOAD "https://api.nuget.org/v3-flatcontainer/${package}/${version}/${package}.${version}.nupkg"
        "${archive}" EXPECTED_HASH "SHA256=${hash}" TLS_VERIFY ON TIMEOUT 240)
    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${directory}" PATTERNS ${ARGN})
    set(${name} "${directory}" PARENT_SCOPE)
endfunction()

function(aum_enable_winui target)
    if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT VCPKG_TARGET_TRIPLET MATCHES "^x64-")
        message(FATAL_ERROR "WinUI requires MSVC and the x64 vcpkg triplet. Use -DAUM_WINUI=OFF for classic controls.")
    endif()
    find_program(CPPWINRT_EXECUTABLE NAMES cppwinrt.exe
        HINTS "$ENV{WindowsSdkVerBinPath}/x64" "$ENV{WindowsSdkDir}/bin/$ENV{WindowsSDKVersion}/x64"
        REQUIRED)
    set(sdk_version 2.7.2)
    aum_sdk_package(foundation microsoft.windowsappsdk.foundation ${sdk_version}
        A9ADC6A1B868AA3FF4B726A27998F2C6D40DE025CA3AA5F695D7D93B04062B38
        "metadata/*" "license.txt" "include/MddBootstrap.h" "lib/native/x64/Microsoft.WindowsAppRuntime.Bootstrap.lib"
        "runtimes/win-x64/native/Microsoft.WindowsAppRuntime.Bootstrap.dll")
    aum_sdk_package(interactiveexperiences microsoft.windowsappsdk.interactiveexperiences ${sdk_version}
        0C13E1AA123401481AE230B313D40304084002256013925AEE96C89F372744B5
        "metadata/10.0.18362.0/*")
    aum_sdk_package(winui microsoft.windowsappsdk.winui ${sdk_version}
        59EDA5A550A80C0613D4AD8529B51241FBBBCEC20DA8A029FD9931E71F2B6435
        "metadata/*" "include/microsoft.ui.xaml.window.h")
    # The WinUI metadata references these types. No WebView is created.
    aum_sdk_package(webview microsoft.web.webview2 1.0.3719.77
        2F6BE3A10A1A8D6D1FDE986AF4131DAB344F8181FFFE75590824E0F4B037ED73
        "lib/Microsoft.Web.WebView2.Core.winmd")

    set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated-${sdk_version}")
    add_custom_command(OUTPUT "${generated}/projection.stamp"
        COMMAND "${CPPWINRT_EXECUTABLE}" -input "${winui}/metadata"
            "${interactiveexperiences}/metadata/10.0.18362.0" "${foundation}/metadata"
            "${webview}/lib/Microsoft.Web.WebView2.Core.winmd" -reference sdk -output "${generated}"
        COMMAND ${CMAKE_COMMAND} -E touch "${generated}/projection.stamp"
        DEPENDS "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" "${CPPWINRT_EXECUTABLE}"
        VERBATIM)
    target_sources(${target} PRIVATE ui/windows/winui.cpp "${generated}/projection.stamp")
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/ui/windows")
    foreach(view IN ITEMS dashboard panel section metric expander agent agent-icons)
        set_property(SOURCE ui/windows/window.rc APPEND PROPERTY OBJECT_DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/ui/windows/${view}.xaml")
    endforeach()
    target_include_directories(${target} SYSTEM PRIVATE "${generated}" "${foundation}/include" "${winui}/include")
    target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/bigobj>)
    # Exclude absolute source and generated-header paths from WinRT error metadata.
    target_compile_definitions(${target} PRIVATE AUM_WINUI=1 WINRT_NO_SOURCE_LOCATION)
    target_link_libraries(${target} PRIVATE windowsapp "${foundation}/lib/native/x64/Microsoft.WindowsAppRuntime.Bootstrap.lib")
    add_custom_command(TARGET ${target} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${foundation}/runtimes/win-x64/native/Microsoft.WindowsAppRuntime.Bootstrap.dll"
        "$<TARGET_FILE_DIR:${target}>" VERBATIM)
    install(FILES "${foundation}/runtimes/win-x64/native/Microsoft.WindowsAppRuntime.Bootstrap.dll" DESTINATION .)
    install(FILES "${foundation}/license.txt" DESTINATION notices RENAME windows-app-sdk.txt)
endfunction()
