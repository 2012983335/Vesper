<img src="app/web/src/assets/vesper-star.svg" width="64" alt="Vesper">

# Vesper

Vesper is a Windows animated lock-screen and wallpaper-widget manager. It combines local media, web/Live2D wallpapers, Wallpaper Engine scenes and configurable widgets in a Fluent-style desktop interface.

[简体中文](README.zh-CN.md) · [Download](https://github.com/2012983335/Vesper/releases) · [Report an issue](https://github.com/2012983335/Vesper/issues) · [Bilibili](https://space.bilibili.com/43259549)

## Requirements and installation

The current installer is for **Windows 10/11 x64**. Installation requires administrator permission and the Microsoft Edge WebView2 runtime. Windows N/KN editions are unsupported. ARM64 build targets remain in the source; this release does not include an ARM64 installer.

1. Download `Vesper-<version>-setup.exe` from [Releases](https://github.com/2012983335/Vesper/releases).
2. Run the installer and complete its setup. Binaries are unsigned; a SHA256 file is supplied with the download.
3. Open Vesper, import a wallpaper and apply a theme. Press **Win+L** yourself to check the lock-screen result.

Updates install over the existing version and preserve its settings and theme library. You can disable Vesper or uninstall it from Settings to restore the Windows lock-screen configuration.

## Features

Current version: **1.0.12**. See [release notes](CHANGELOG.md).

Version numbers use exactly three numeric segments, such as `1.0.12` and `1.0.13`. Source, program resources, app display and installer names use the same version; feature descriptions belong in the changelog, without version suffixes.

- Images and videos as lock-screen wallpapers; a built-in star-trail image theme.
- Live web/Live2D rendering and Wallpaper Engine scene import.
- Theme packages (`.altheme`), import/export and multiple displays.
- System presets: **Minimal digits**, **Large digits**, **Stacked digits** and **Traditional calendar**.
- Movable widgets with font, size, color, opacity and layout controls.
- A wallpaper color sampler with an 8× pixel magnifier, HEX readout, keyboard adjustment and opacity preservation.
- Startup options, resource release after unlocking, and a compact tray menu with recent themes.
- Chinese/English UI, retained Traditional Chinese/Japanese translations, system light/dark styling and high-contrast support.

## Playlists and maintenance

Create multiple playlists under My themes and activate one. Rules include sequential/random per lock, intervals, time slots, weekdays/weekends and fixed Beijing-time periods: morning 06–12, noon 12–16, dusk 16–20 and night 20–06. Selection happens only at the next lock, never during an existing lock. Intervals start at the first lock after activation. Missing themes fall back to the manual theme.

Settings provides local backups, JSON configuration import/export, diagnostic export and update checks. Backups contain settings, not wallpaper/theme/widget resources. Import first backs up the current configuration. Diagnostics contain version/system information, configuration and bounded log excerpts; nothing is uploaded automatically. Automatic update checks run at most daily when the management UI opens and do not install updates.

After unlocking, Vesper releases its lock-screen renderer and media agent. Minimizing the management window stops live previews and suspends its WebView; closing it releases the UI while retaining the service.

## Zhutix / Rainmeter components

The verified Refract Text Clock script has a content-matched native English word-clock adapter; Lua is never executed. Transparent hit areas and empty titles do not become empty panels. Import previously converted components again to apply these changes.

Use Edit → Add component to browse Zhutix and import INI, RMSKIN or ZIP skins, including nested skin archives. Extract RAR/7z files first. Compatible clocks, dates, battery percentage, current media text and static decorations become editable native widgets without a Rainmeter runtime. Includes, nested theme variables, ordered styles, relative positions, solid backgrounds and simple axis-aligned path borders are supported. Known PowerPlugin percentage and NowPlaying text fields map to Vesper's existing data sources; no plugin is loaded. Media text follows the system media session rather than a skin's player-specific selection. Conversion results list compatible and partially converted configurations, with reasons for unsupported ones. Scripts, arbitrary plugins, audio visualizers, complex shapes and click actions are not executed. Fonts must be installed locally. Large or complex decorations may be omitted while supported text is preserved. Layout may need adjustment, and the original author's license still applies. See [compatibility details](docs/RAINMETER_COMPATIBILITY.md).

## Wallpaper sources

| Source | Import | Runtime dependency |
|---|---|---|
| Images / videos | **Import → Import from file** | Windows image/media codecs; no Wallpaper Engine required |
| Web / Live2D | A complete wallpaper folder's `project.json` | WebView2; compatibility depends on the author's resources and APIs |
| Wallpaper Engine scenes | **Import from Wallpaper Engine**, or the complete scene's `project.json` | Wallpaper Engine must remain running; scene resources and window/capture compatibility are required |
| Theme packages | An `.altheme` file | Dependencies of the wallpaper/widgets inside the package |

Keep the complete wallpaper folder, including its HTML, models, `scene.pkg`, preview and other assets as applicable. Selecting `project.json` alone does not supply missing resources. Animated image imports use their first frame as a still wallpaper; video import depends on the codecs available on Windows.

Web wallpapers run in a separate renderer. Author properties and supported in-wallpaper configuration can be edited through the wallpaper's settings. Some author-specific features may need additional adaptation. Real-time wallpapers retain their rendering workload; recorded videos are an alternative when interactivity is unnecessary.

## Presets and editing

Choose **Edit → Add component** on a theme to add clock designs, Traditional calendar, Calendar card, Compact lunar calendar, Inline clock, battery, media, countdown or spectrum widgets. Move, resize and adjust a selected component; hide or remove components you no longer need. Time format, the 24-hour toggle and date format remain in **Settings → Time and date**.

The Traditional calendar shows the Gregorian date, lunar month/day, zodiac year, sexagenary year and a traditional solar-term verse. Lunar dates are calculated offline by Windows, including leap months and the Chinese New Year boundary. The verse is fixed text, not a live solar-term forecast or an auspicious-date service.

Click the eyedropper next to a widget color or card color, then choose a pixel in the wallpaper preview. The preview freezes a frame for selection. Arrow keys adjust the sample, **Enter** selects it and **Esc** cancels. The selected color retains the existing opacity. Where a video frame cannot be read directly, the sampler shows the local still frame before selection. Gradient stops use the same sampler.

## Background operation and system changes

The management window/tray and the lock-screen service have separate roles. Closing the window or using the resource-release option does not uninstall the lock-screen service. Wallpaper Engine scenes still require Wallpaper Engine in the background.

Enabling Vesper changes the Windows lock-screen policy/background configuration so its overlay can be shown. Windows Spotlight and Windows lock-screen widgets may be unavailable while it is enabled. Windows continues to provide the sign-in and credential interface.

Default locations:

- Programs and bundled license texts: `C:\Program Files\Vesper\`.
- Themes, wallpapers, widgets and machine settings: `%ProgramData%\Vesper\`.
- User-side cache and application data: `%LocalAppData%\Vesper\`.

## Build from source

Use Visual Studio 2022 with Desktop development with C++, a compatible Windows SDK, CMake 3.25+ and Node.js/npm. The validated toolchain uses MSVC 14.44, Windows SDK 10.0.26100 and Node.js 24. The app uses C++17 with C++20 for C++/WinRT components.

```powershell
git clone https://github.com/2012983335/Vesper.git
cd Vesper
cmake --preset x64 -DBUILD_TESTING=OFF
cmake --build --preset x64-release --target installer
```

The installer is `build\x64\bin\Release\install.exe`. The repository's local shortcut script `build-vesper.ps1` expects an additional portable toolchain directory; the CMake commands above are the regular source-build route.

For the existing test suites:

```powershell
cmake --preset x64 -DBUILD_TESTING=ON
cmake --build --preset x64-release --target animelogon_tests component_check
ctest --preset x64-release --output-on-failure
```

Front-end checks:

```powershell
cd app/web
npm ci
npm run check
```

The tests cover native rendering/data/import behavior, built-in components, lunar date boundaries and the component format reference. Wallpaper compatibility and the real lock-screen result still need testing on the target machine.

## Theme authors and command line

Component and package references are in [Component author reference](skills/animelogon-components), including [attributes](skills/animelogon-components/reference/attributes.md) and the [theme-package format](skills/animelogon-components/reference/theme-package.md).

```powershell
vesper.exe --show library
vesper.exe --show lock
vesper.exe --tray
vesper.exe --sandbox "E:\VesperSandbox" --show library
```

Use a full local path with backslashes for `--sandbox`. Sandbox themes/settings are separate from the installed lock-screen configuration. The installer supports `--quiet`; `uninstall.exe --quiet` retains data, while `--quiet --purge` also deletes it.

## Project, credits and feedback

- Maintainer: [2012983335](https://github.com/2012983335).
- Bugs and compatibility reports: [GitHub Issues](https://github.com/2012983335/Vesper/issues). Include the Vesper version, Windows version, wallpaper type and reproduction steps; relevant logs are available through Settings.
- Updates and contact: [Bilibili profile](https://space.bilibili.com/43259549).

See [Open-source projects and technology](docs/OPEN_SOURCE.md) for the actual dependency inventory, platform APIs and bundled notices. Vesper's source retains [MPL-2.0](LICENSE); dependencies retain their own licenses. Wallpaper Engine is a separate commercial application and is not bundled. Imported wallpaper resources retain their authors' rights.
