# Developer tools; not installed.
add_executable(transcode_cli transcode_cli.cpp ${PROJECT_SOURCE_DIR}/config/src/transcode.cpp)
animelogon_locales_rc(tool_locales)
target_sources(transcode_cli PRIVATE ${tool_locales})
target_link_libraries(transcode_cli PRIVATE animelogon_common mfplat mfreadwrite mfuuid ole32)

# The settings app's importer and exporter without its window, for testing them on a machine.
add_executable(import_cli import_cli.cpp
    ${PROJECT_SOURCE_DIR}/config/src/exporter.cpp
    ${PROJECT_SOURCE_DIR}/config/src/remux.cpp
    ${PROJECT_SOURCE_DIR}/config/src/staging.cpp
    ${PROJECT_SOURCE_DIR}/config/src/sceneimport.cpp
    ${PROJECT_SOURCE_DIR}/config/src/store.cpp
    ${PROJECT_SOURCE_DIR}/config/src/transcode.cpp)
target_link_libraries(import_cli PRIVATE animelogon_common animelogon_scene_host mfplat mfreadwrite mfuuid ole32)
# The importer's messages come from res/locales.
animelogon_locales_rc(tool_locales)
target_sources(import_cli PRIVATE ${tool_locales})

add_executable(skin_preview skin_preview.cpp)
target_link_libraries(skin_preview PRIVATE animelogon_render ole32)

# Components and theme packages checked by Vesper's own readers, packages packed, and the
# component attribute reference written (skills/animelogon-components).
add_executable(component_check component_check.cpp)
target_link_libraries(component_check PRIVATE animelogon_common)
# The component skill's examples are what Vesper accepts, and its attribute reference is the one
# the reader gives.
set(component_skill ${PROJECT_SOURCE_DIR}/skills/animelogon-components)
file(GLOB component_examples CONFIGURE_DEPENDS ${component_skill}/examples/*.xml)
add_test(NAME component_examples COMMAND component_check ${component_examples} ${component_skill}/examples/theme)
add_test(NAME component_reference COMMAND component_check --check-reference ${component_skill}/reference/attributes.md)

add_executable(theme_fixture theme_fixture.cpp)
add_executable(scene_preview scene_preview.cpp
    ${PROJECT_SOURCE_DIR}/config/src/staging.cpp
    ${PROJECT_SOURCE_DIR}/config/src/sceneimport.cpp
    ${PROJECT_SOURCE_DIR}/config/src/transcode.cpp)
target_link_libraries(scene_preview PRIVATE animelogon_scene_preview mfplat mfreadwrite mfuuid ole32)
target_sources(scene_preview PRIVATE ${tool_locales})
target_link_libraries(theme_fixture PRIVATE animelogon_common bcrypt)

# Pictures of every page of the installer's and uninstaller's wizards, without installing.
animelogon_add_executable(setup_preview WIN32 LOCALES
    SOURCES setup_preview.cpp
        ${PROJECT_SOURCE_DIR}/installer/src/ui.cpp
        ${PROJECT_SOURCE_DIR}/installer/src/wizards.cpp
        ${PROJECT_SOURCE_DIR}/installer/src/engine.cpp
        ${PROJECT_SOURCE_DIR}/installer/src/transaction.cpp
        ${PROJECT_SOURCE_DIR}/installer/src/payload.cpp
        ${PROJECT_SOURCE_DIR}/installer/src/restart.cpp
        ${PROJECT_SOURCE_DIR}/installer/src/assoc.cpp
    DESCRIPTION "Vesper Setup Preview"
    LIBS mfuuid ole32 oleaut32 shell32 comctl32 d2d1 dwrite dwmapi)
# A console program, though its windows need the manifest of a windowed one (common controls 6).
set_target_properties(setup_preview PROPERTIES WIN32_EXECUTABLE OFF)
# The installer's list of what it installs (installer/CMakeLists.txt).
target_include_directories(setup_preview PRIVATE ${ANIMELOGON_PAYLOAD_INCLUDE})
add_executable(web_check web_check.cpp)
target_link_libraries(web_check PRIVATE animelogon_scene_host)
add_dependencies(web_check web)
target_sources(import_cli PRIVATE ${PROJECT_SOURCE_DIR}/app/src/json.cpp ${PROJECT_SOURCE_DIR}/app/src/workshop.cpp ${PROJECT_SOURCE_DIR}/app/src/steam_library.cpp)
target_include_directories(import_cli PRIVATE ${PROJECT_SOURCE_DIR}/app/src)
target_sources(scene_preview PRIVATE ${PROJECT_SOURCE_DIR}/app/src/json.cpp ${PROJECT_SOURCE_DIR}/app/src/workshop.cpp ${PROJECT_SOURCE_DIR}/app/src/steam_library.cpp)
target_include_directories(scene_preview PRIVATE ${PROJECT_SOURCE_DIR}/app/src)

add_executable(rainmeter_probe rainmeter_probe.cpp ${PROJECT_SOURCE_DIR}/config/src/rainmeterruntime.cpp)
target_include_directories(rainmeter_probe PRIVATE ${PROJECT_SOURCE_DIR}/config/src)
target_link_libraries(rainmeter_probe PRIVATE animelogon_common user32)
add_executable(rainmeter_catalog rainmeter_catalog.cpp ${PROJECT_SOURCE_DIR}/config/src/rainmeter.cpp ${PROJECT_SOURCE_DIR}/app/src/json.cpp)
target_include_directories(rainmeter_catalog PRIVATE ${PROJECT_SOURCE_DIR}/config/src ${PROJECT_SOURCE_DIR}/app/src)
target_link_libraries(rainmeter_catalog PRIVATE animelogon_common ole32 gdi32 windowscodecs)
add_executable(rainmeter_library_check rainmeter_library_check.cpp ${PROJECT_SOURCE_DIR}/app/src/rainmeterlibrary.cpp
    ${PROJECT_SOURCE_DIR}/config/src/rainmetersession.cpp)
target_include_directories(rainmeter_library_check PRIVATE ${PROJECT_SOURCE_DIR}/app/src ${PROJECT_SOURCE_DIR}/config/src)
target_link_libraries(rainmeter_library_check PRIVATE animelogon_common ole32)
add_executable(rainmeter_relay_check rainmeter_relay_check.cpp
    ${PROJECT_SOURCE_DIR}/app/src/rainmeterlibrary.cpp ${PROJECT_SOURCE_DIR}/app/src/rainmeterlive.cpp
    ${PROJECT_SOURCE_DIR}/config/src/rainmetersession.cpp ${PROJECT_SOURCE_DIR}/config/src/rainmeterruntime.cpp
    ${PROJECT_SOURCE_DIR}/overlay/src/componentlayer.cpp)
target_include_directories(rainmeter_relay_check PRIVATE ${PROJECT_SOURCE_DIR}/app/src ${PROJECT_SOURCE_DIR}/config/src ${PROJECT_SOURCE_DIR}/overlay/src)
target_link_libraries(rainmeter_relay_check PRIVATE animelogon_render d3d11 d2d1)
add_executable(rainmeter_matrix_check rainmeter_matrix_check.cpp ${PROJECT_SOURCE_DIR}/config/src/rainmeter.cpp
    ${PROJECT_SOURCE_DIR}/app/src/rainmeterlibrary.cpp ${PROJECT_SOURCE_DIR}/app/src/rainmeterlive.cpp
    ${PROJECT_SOURCE_DIR}/config/src/rainmetersession.cpp ${PROJECT_SOURCE_DIR}/config/src/rainmeterruntime.cpp)
target_include_directories(rainmeter_matrix_check PRIVATE ${PROJECT_SOURCE_DIR}/app/src ${PROJECT_SOURCE_DIR}/config/src)
target_link_libraries(rainmeter_matrix_check PRIVATE animelogon_common)
add_executable(rainmeter_refresh_check rainmeter_refresh_check.cpp ${PROJECT_SOURCE_DIR}/config/src/rainmeter.cpp
    ${PROJECT_SOURCE_DIR}/config/src/rainmetersession.cpp ${PROJECT_SOURCE_DIR}/config/src/rainmeterruntime.cpp)
target_include_directories(rainmeter_refresh_check PRIVATE ${PROJECT_SOURCE_DIR}/config/src)
target_link_libraries(rainmeter_refresh_check PRIVATE animelogon_common)
add_dependencies(rainmeter_refresh_check vesper_rainmeter_capture vesper_rainmeter_capture_x86)
add_executable(rainmeter_recovery_check rainmeter_recovery_check.cpp
    ${PROJECT_SOURCE_DIR}/app/src/rainmeterlibrary.cpp ${PROJECT_SOURCE_DIR}/app/src/rainmeterlive.cpp
    ${PROJECT_SOURCE_DIR}/config/src/rainmetersession.cpp ${PROJECT_SOURCE_DIR}/config/src/rainmeterruntime.cpp)
target_include_directories(rainmeter_recovery_check PRIVATE ${PROJECT_SOURCE_DIR}/app/src ${PROJECT_SOURCE_DIR}/config/src)
target_link_libraries(rainmeter_recovery_check PRIVATE animelogon_common)
set(x86_fixture "${PROJECT_BINARY_DIR}/rainmeter-x86-fixture/package")
configure_file("${PROJECT_SOURCE_DIR}/tests/fixtures/rainmeter-x86/check.ini" "${x86_fixture}/Skins/Check/check.ini" COPYONLY)
add_custom_command(OUTPUT "${x86_fixture}/Plugins/32bit/VesperX86Fixture.dll"
    COMMAND pwsh -NoProfile -File "${PROJECT_SOURCE_DIR}/tools/build-rainmeter-capture-x86.ps1"
        -Compiler "${VESPER_X86_COMPILER}" -Include "${VESPER_X86_INCLUDE}" -Libraries "${VESPER_X86_LIBRARIES}"
        -Output "${x86_fixture}/Plugins/32bit/VesperX86Fixture.dll" -Fixture
    DEPENDS "${PROJECT_SOURCE_DIR}/tools/rainmeter_x86_fixture.cpp" "${PROJECT_SOURCE_DIR}/tools/build-rainmeter-capture-x86.ps1"
    VERBATIM)
add_custom_target(rainmeter_x86_fixture DEPENDS "${x86_fixture}/Plugins/32bit/VesperX86Fixture.dll")
add_executable(update_check update_check.cpp ${PROJECT_SOURCE_DIR}/app/src/updates.cpp ${PROJECT_SOURCE_DIR}/app/src/json.cpp)
target_include_directories(update_check PRIVATE ${PROJECT_SOURCE_DIR}/app/src)
target_link_libraries(update_check PRIVATE animelogon_common winhttp version)
