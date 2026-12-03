# Code shared by every program: paths, logs, settings, themes and their stores, and machine state.
add_library(animelogon_common STATIC
    src/audiocapture.cpp
    src/background.cpp
    src/bitmap.cpp
    src/blur.cpp
    src/calendar.cpp
    src/clock.cpp
    src/components.cpp
    src/data.cpp
    src/i18n.cpp
    src/image.cpp
    src/instance.cpp
    src/live.cpp
    src/log.cpp
    src/machine.cpp
    src/monitors.cpp
    src/others.cpp
    src/package.cpp
    src/playlist.cpp
    src/paths.cpp
    src/raster.cpp
    src/resolve.cpp
    src/scene.cpp
    src/secure.cpp
    src/settings.cpp
    src/settingssnapshot.cpp
    src/sha256.cpp
    src/skin.cpp
    src/spectrum.cpp
    src/text.cpp
    src/theme.cpp
    src/wallpaper.cpp
    src/xml.cpp)
target_include_directories(animelogon_common PUBLIC include ${PROJECT_BINARY_DIR}/include)
# Match the app's C++/WinRT ABI; this source exposes only synchronous C++ types.
set_source_files_properties(src/calendar.cpp PROPERTIES COMPILE_OPTIONS "/std:c++20")
target_link_libraries(animelogon_common PUBLIC advapi32 bcrypt ole32 oleaut32 shell32 taskschd user32 windowscodecs windowsapp)
