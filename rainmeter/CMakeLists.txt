# The bridge is loaded by the private user-session Rainmeter worker.
add_library(vesper_rainmeter_capture SHARED ${PROJECT_SOURCE_DIR}/tools/rainmeter_capture.cpp)
set_target_properties(vesper_rainmeter_capture PROPERTIES OUTPUT_NAME VesperCapture)
target_include_directories(vesper_rainmeter_capture PRIVATE ${PROJECT_SOURCE_DIR}/config/src)
target_link_libraries(vesper_rainmeter_capture PRIVATE user32 gdi32 dwmapi)

set(VESPER_RAINMETER_RUNTIME "${PROJECT_SOURCE_DIR}/vendor/rainmeter/runtime/x64")
if(EXISTS "${VESPER_RAINMETER_RUNTIME}/Rainmeter.exe")
    file(GLOB_RECURSE rainmeter_files CONFIGURE_DEPENDS RELATIVE "${VESPER_RAINMETER_RUNTIME}"
        "${VESPER_RAINMETER_RUNTIME}/*")
    foreach(file IN LISTS rainmeter_files)
        if(file STREQUAL "Plugins/UsageMonitor.dll" OR file STREQUAL "Rainmeter.dll")
            continue() # Built below with the compatibility fixes and corresponding source.
        endif()
        configure_file("${VESPER_RAINMETER_RUNTIME}/${file}"
            "${PROJECT_BINARY_DIR}/bin/runtime/rainmeter/${file}" COPYONLY)
    endforeach()
    set(rainmeter_x86 "${PROJECT_SOURCE_DIR}/vendor/rainmeter/runtime/x86")
    file(GLOB_RECURSE rainmeter_x86_files CONFIGURE_DEPENDS RELATIVE "${rainmeter_x86}" "${rainmeter_x86}/*")
    foreach(file IN LISTS rainmeter_x86_files)
        if(NOT file STREQUAL "Plugins/UsageMonitor.dll" AND NOT file STREQUAL "Rainmeter.dll")
            configure_file("${rainmeter_x86}/${file}" "${PROJECT_BINARY_DIR}/bin/runtime/rainmeter-x86/${file}" COPYONLY)
        endif()
    endforeach()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(usage_source "${PROJECT_SOURCE_DIR}/vendor/rainmeter/usagemonitor")
    set(usage_output "${PROJECT_BINARY_DIR}/bin/runtime/rainmeter/Plugins/UsageMonitor.dll")
    set(usage_x86 "${PROJECT_BINARY_DIR}/bin/runtime/rainmeter-x86/Plugins/UsageMonitor.dll")
    add_custom_command(OUTPUT "${usage_output}" "${usage_x86}"
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/build-rainmeter-usagemonitor.py" --output "${usage_output}"
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/build-rainmeter-usagemonitor.py" --arch x86 --output "${usage_x86}"
        DEPENDS "${PROJECT_SOURCE_DIR}/tools/build-rainmeter-usagemonitor.py"
            "${usage_source}/UsageMonitor.cs" "${usage_source}/RainmeterAPI.cs" "${usage_source}/AssemblyInfo.cs" "${usage_source}/DllExporter.cs"
        VERBATIM)
    add_custom_target(vesper_usagemonitor DEPENDS "${usage_output}" "${usage_x86}")
    add_dependencies(vesper_rainmeter_capture vesper_usagemonitor)
    file(GLOB usage_sources RELATIVE "${usage_source}" "${usage_source}/*")
    foreach(file IN LISTS usage_sources)
        configure_file("${usage_source}/${file}"
            "${PROJECT_BINARY_DIR}/bin/runtime/rainmeter/Source/UsageMonitor/${file}" COPYONLY)
        configure_file("${usage_source}/${file}"
            "${PROJECT_BINARY_DIR}/bin/runtime/rainmeter-x86/Source/UsageMonitor/${file}" COPYONLY)
    endforeach()
    add_custom_command(TARGET vesper_rainmeter_capture POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${PROJECT_BINARY_DIR}/bin/runtime/rainmeter/Plugins"
        COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:vesper_rainmeter_capture>"
            "${PROJECT_BINARY_DIR}/bin/runtime/rainmeter/Plugins/VesperCapture.dll")
    set(VESPER_X86_COMPILER "" CACHE FILEPATH "MSVC compiler targeting x86 for the Rainmeter bridge")
    set(VESPER_X86_INCLUDE "$ENV{INCLUDE}" CACHE STRING "Include paths for the x86 bridge compiler")
    string(REPLACE "\\x64" "\\x86" x86_libraries "$ENV{LIB}")
    string(REPLACE "/x64" "/x86" x86_libraries "${x86_libraries}")
    set(VESPER_X86_LIBRARIES "${x86_libraries}" CACHE STRING "MSVC and Windows SDK x86 library paths")
    if(NOT VESPER_X86_COMPILER)
        get_filename_component(compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
        find_program(x86_compiler NAMES cl.exe PATHS "${compiler_dir}/../x86" NO_DEFAULT_PATH)
        if(x86_compiler)
            set(VESPER_X86_COMPILER "${x86_compiler}" CACHE FILEPATH "MSVC compiler targeting x86 for the Rainmeter bridge" FORCE)
        endif()
    endif()
    if(NOT EXISTS "${VESPER_X86_COMPILER}")
        message(FATAL_ERROR "Set VESPER_X86_COMPILER, VESPER_X86_INCLUDE and VESPER_X86_LIBRARIES to build the bundled x86 Rainmeter bridge.")
    endif()
    set(core_output "${PROJECT_BINARY_DIR}/bin/runtime/rainmeter/Rainmeter.dll")
    set(core_source_zip "${PROJECT_BINARY_DIR}/bin/runtime/rainmeter/Source/Core/source.zip")
    set(core_x86 "${PROJECT_BINARY_DIR}/bin/runtime/rainmeter-x86/Rainmeter.dll")
    set(core_dependencies "${PROJECT_SOURCE_DIR}/tools/build-rainmeter-core.py"
        "${PROJECT_SOURCE_DIR}/vendor/rainmeter/core/Skin.cpp" "${PROJECT_SOURCE_DIR}/vendor/rainmeter/core/Skin.h"
        "${PROJECT_SOURCE_DIR}/vendor/rainmeter/core/TrayIcon.cpp" "${PROJECT_SOURCE_DIR}/vendor/rainmeter/core/Net.cpp")
    add_custom_command(OUTPUT "${core_output}" "${core_source_zip}"
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/build-rainmeter-core.py" --arch x64
            --compiler "${CMAKE_CXX_COMPILER}" --cmake "${CMAKE_COMMAND}" --output "${core_output}"
        DEPENDS ${core_dependencies} VERBATIM)
    add_custom_command(OUTPUT "${core_x86}"
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/build-rainmeter-core.py" --arch x86
            --compiler "${VESPER_X86_COMPILER}" --include "${VESPER_X86_INCLUDE}" --libraries "${VESPER_X86_LIBRARIES}"
            --cmake "${CMAKE_COMMAND}" --output "${core_x86}"
        DEPENDS ${core_dependencies} VERBATIM)
    add_custom_target(vesper_rainmeter_core DEPENDS "${core_output}" "${core_source_zip}" "${core_x86}")
    add_dependencies(vesper_rainmeter_capture vesper_rainmeter_core)
    set(capture_x86 "${PROJECT_BINARY_DIR}/bin/runtime/rainmeter-x86/Plugins/VesperCapture.dll")
    add_custom_command(OUTPUT "${capture_x86}"
        COMMAND pwsh -NoProfile -File "${PROJECT_SOURCE_DIR}/tools/build-rainmeter-capture-x86.ps1"
            -Compiler "${VESPER_X86_COMPILER}" -Include "${VESPER_X86_INCLUDE}" -Libraries "${VESPER_X86_LIBRARIES}" -Output "${capture_x86}"
        DEPENDS "${PROJECT_SOURCE_DIR}/tools/build-rainmeter-capture-x86.ps1"
            "${PROJECT_SOURCE_DIR}/tools/rainmeter_capture.cpp" "${PROJECT_SOURCE_DIR}/config/src/rainmeterframes.h"
        VERBATIM)
    add_custom_target(vesper_rainmeter_capture_x86 DEPENDS "${capture_x86}")
    add_dependencies(vesper_rainmeter_capture_x86 vesper_usagemonitor vesper_rainmeter_core)
endif()

add_executable(rainmeter_preview ${PROJECT_SOURCE_DIR}/tools/rainmeter_preview.cpp
    ${PROJECT_SOURCE_DIR}/config/src/rainmeterruntime.cpp ${PROJECT_SOURCE_DIR}/config/src/rainmetersession.cpp)
target_include_directories(rainmeter_preview PRIVATE ${PROJECT_SOURCE_DIR}/config/src)
target_link_libraries(rainmeter_preview PRIVATE animelogon_common user32 gdi32 msimg32 ole32)
