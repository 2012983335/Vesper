<img src="app/web/src/assets/vesper-star.svg" width="64" alt="Vesper">

# Vesper

Vesper 是通过 Codex 协助改版的 Windows 动态锁屏与壁纸组件管理工具。它将本地图片、视频、网页 / Live2D、Wallpaper Engine 场景和可调整的组件整合在一个 Fluent 风格界面中。

[English](README.md) · [下载安装包](https://github.com/2012983335/Vesper/releases) · [问题反馈](https://github.com/2012983335/Vesper/issues) · [哔哩哔哩主页](https://space.bilibili.com/43259549)

## 系统要求与安装

当前安装包面向 **Windows 10 / 11 x64**。安装需要管理员权限和 Microsoft Edge WebView2 运行时；不支持 Windows N / KN 版本。源码保留 ARM64 构建目标，当前发布包不包含 ARM64 版本。

1. 在 [Releases](https://github.com/2012983335/Vesper/releases) 下载 `Vesper-<版本>-setup.exe`。
2. 运行安装程序并完成设置。程序未签名，下载时可核对随附的 SHA256 文件。
3. 打开 Vesper，导入壁纸并应用主题，手动按 **Win+L** 检查实际锁屏效果。

更新可以覆盖安装，保留现有设置和主题库。可在设置中停用 Vesper，或卸载程序以恢复 Windows 锁屏配置。

## 主要功能

当前版本：**1.0.12**，详见[更新说明](CHANGELOG.md)。

版本号规则：本次及以后每次升级只使用三段纯数字（例如 `1.0.12`、`1.0.13`）。源码版本、程序内部版本、应用展示及安装包文件名中的版本部分必须一致，不添加功能名称、兼容版标记或其他后缀；具体改动写入对应版本的更新说明。

- 图片、视频动态锁屏，以及默认星轨图片主题。
- 网页 / Live2D 实时渲染与 Wallpaper Engine 场景导入。
- 主题包（`.altheme`）导入 / 导出、多显示器配置。
- 系统预设：**简约数字、大字时钟、分行时钟、习俗历**。
- 可移动组件，支持字体、大小、颜色、透明度与排版调整。
- 壁纸吸管：8 倍像素放大、HEX 读数、键盘微调，取色保留原透明度。
- 启动选项、解锁后释放资源、带最近主题子菜单的紧凑托盘菜单。
- 中英文界面，保留繁中 / 日语翻译，跟随系统明暗与高对比度。

## 播放列表、配置与维护

在“我的主题 → 播放列表”保存多个列表并启用其中一个。支持每次锁屏顺序／随机、自定义间隔、时间段、工作日／周末和固定昼夜时段。所有规则只在下一次锁屏时选取主题，锁屏过程中不会切换。时间规则使用北京时间；昼夜分段为 06–12 早晨、12–16 正午、16–20 黄昏、20–06 夜晚。间隔从启用后的首次锁屏开始计算；缺失的主题回退到手动主题。

“设置 → 备份、诊断与更新”支持本地备份、JSON 配置导入／导出、诊断导出和检查更新。配置备份不包含壁纸、主题包及组件资源，恢复到其他电脑前需要先准备这些资源；导入配置前自动备份现有配置。诊断包含版本、系统信息、配置和有限日志，不会自动上传。自动更新检查只在打开管理界面时每天检查一次，不自动下载安装。

解锁后释放锁屏渲染器和媒体信息进程；管理窗口最小化时停止实时预览并挂起 WebView。关闭管理窗口可进一步释放界面内存，保留锁屏服务与按需启动能力。

## 致美化／Rainmeter 组件

通过“编辑 → 添加组件 → 浏览致美化组件”寻找皮肤，下载后选择“导入致美化／Rainmeter”。支持 INI、RMSKIN 和 ZIP；RAR／7z 需先解压。兼容的时钟、日期和相关文字会转换为可编辑的 Vesper 原生组件，转换后无需 Rainmeter 常驻。

Refract Text Clock 的已验证脚本可映射为原生英文文字时钟，不执行 Lua；透明感应底板和空标题不生成空面板。旧版已转换的组件需要重新从套件导入才能补齐。

支持 ZIP 内嵌的 RMSKIN／ZIP、目录内的 include、嵌套主题变量、按顺序覆盖的样式和相对坐标。兼容时钟、日期、电量百分比、当前媒体文字、静态 PNG／JPEG／BMP 装饰、纯色背景和简单水平／垂直路径边框。PowerPlugin 电量百分比和 NowPlaying 的部分文字字段映射到 Vesper 已有数据源，不加载插件；媒体文字跟随系统媒体会话，不指定皮肤内的独立播放器。选择窗口列出可转换、部分转换及未转换原因。脚本、任意插件、频谱、复杂绘图和点击动作不会执行；字体需已安装。图片过大或复杂时可略过装饰并保留兼容文字。保留可读取的作者和许可信息；转换后的排版可在编辑器中调整，使用和分享仍需遵守原作者许可。详见[兼容范围](docs/RAINMETER_COMPATIBILITY.md)。

## 导入方式与依赖

| 壁纸类型 | 导入入口 | 播放依赖 |
|---|---|---|
| 图片 / 视频 | 导入 → 从文件导入 | Windows 图片 / 媒体编解码器，无需 Wallpaper Engine |
| 网页 / Live2D | 完整壁纸文件夹中的 `project.json` | WebView2；兼容性取决于作者资源和使用的接口 |
| Wallpaper Engine 场景 | 从 Wallpaper Engine 导入，或选择完整场景的 `project.json` | Wallpaper Engine 保持运行，资源完整，且场景支持相应窗口 / 捕获方式 |
| 主题包 | 导入 `.altheme` | 取决于包内壁纸和组件 |

保留完整资源文件夹，包括 HTML、模型、`scene.pkg`、预览图等实际需要的文件。只选择一个 `project.json` 不会补齐缺失资源。GIF 等多帧图片会按首帧作为静态壁纸导入；视频能否导入取决于系统编解码支持。

网页由独立渲染程序运行。可通过壁纸设置调整作者提供的属性，以及受支持的壁纸内置面板；部分作者特有功能仍可能需要适配。实时壁纸会保留其渲染开销，不需要交互时也可选择预先录制的视频。

## 系统预设与自定义

点击主题的 **编辑 → 添加组件**，选择时钟、习俗历、日历卡片、简约农历、横排时钟、电量、媒体、倒计时或频谱等内置组件。选择组件后可拖动、缩放并调整外观；不需要的组件可隐藏或移除。时间格式、24 小时制及日期格式仍在 **设置 → 时间与日期** 中调整。

习俗历显示公历、农历月日、生肖、干支纪年与节气歌。农历使用 Windows 离线换算，处理闰月与春节换年。节气歌为固定文字，不提供实时节气预报或黄历宜忌。

点击颜色或底板颜色旁的吸管，在壁纸预览中选色。取色时冻结一帧供选择，方向键微调位置，**回车**确认，**Esc** 取消，原透明度保持不变。视频帧无法直接读取时，会先显示可取色的本地静帧。渐变色标也使用同一吸管。

## 后台运行与系统更改

管理窗口 / 托盘与锁屏服务分别运行。关闭窗口或开启资源释放选项，不会卸载锁屏服务；场景壁纸仍需要 Wallpaper Engine 在后台运行。

启用 Vesper 会调整 Windows 锁屏策略和背景配置，以显示程序绘制的叠层。启用期间，Windows 聚焦和系统锁屏小组件可能不可用。账户登录及身份验证仍由 Windows 原生界面完成。

默认文件位置：

- 程序与许可文件：`C:\Program Files\Vesper\`。
- 主题、壁纸、组件和全机设置：`%ProgramData%\Vesper\`。
- 用户缓存和应用数据：`%LocalAppData%\Vesper\`。

## 从源码构建

需要 Visual Studio 2022 的「使用 C++ 的桌面开发」工作负载、兼容 Windows SDK、CMake 3.25+ 和 Node.js / npm。本次验证使用 MSVC 14.44、Windows SDK 10.0.26100、Node.js 24。主体使用 C++17，C++/WinRT 相关组件使用 C++20。

```powershell
git clone https://github.com/2012983335/Vesper.git
cd Vesper
cmake --preset x64 -DBUILD_TESTING=OFF
cmake --build --preset x64-release --target installer
```

安装程序输出为 `build\x64\bin\Release\install.exe`。`build-vesper.ps1` 是依赖额外便携工具链目录的本地快捷脚本；常规源码构建使用上述 CMake 步骤。

运行现有测试：

```powershell
cmake --preset x64 -DBUILD_TESTING=ON
cmake --build --preset x64-release --target animelogon_tests component_check
ctest --preset x64-release --output-on-failure
```

检查前端：

```powershell
cd app/web
npm ci
npm run check
```

现有测试覆盖原生渲染 / 数据 / 导入、内置组件、农历边界及组件格式说明。具体壁纸的兼容性和实际锁屏效果仍需在目标电脑上验证。

## 组件作者与命令行

[组件作者参考资料](skills/animelogon-components) 提供[组件属性](skills/animelogon-components/reference/attributes.md)和[主题包格式](skills/animelogon-components/reference/theme-package.md)等作者资料。

```powershell
vesper.exe --show library
vesper.exe --show lock
vesper.exe --tray
vesper.exe --sandbox "E:\VesperSandbox" --show library
```

`--sandbox` 使用带反斜杠的本地绝对路径；其中的数据不会用于已安装程序的实际锁屏。安装器支持 `--quiet`；`uninstall.exe --quiet` 保留数据，`--quiet --purge` 同时删除数据。

## 反馈、来源与授权

- 维护者：[2012983335](https://github.com/2012983335)。
- 错误与兼容性反馈：[GitHub Issues](https://github.com/2012983335/Vesper/issues)。建议附版本号、Windows 版本、壁纸类型与复现步骤；相关日志可从设置中打开。
- 动态与联系：[哔哩哔哩主页](https://space.bilibili.com/43259549)。
- 源码来源与保留版权：[来源声明](docs/SOURCE_NOTICES.md)。

实际依赖、技术架构和授权文件见[开源项目与技术说明](docs/OPEN_SOURCE.md)。Vesper 源码沿用 [MPL-2.0](LICENSE)，第三方组件按各自许可使用。Wallpaper Engine 为独立商业软件，未随本项目分发；导入壁纸资源仍归各自作者。
