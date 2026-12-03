# 开源项目与技术说明

本清单按 Vesper 1.0.0-preview.6 的源码、CMake 配置、npm 锁定依赖及随附许可文件核对。完整前端依赖以 [package-lock.json](../app/web/package-lock.json) 和构建生成的 npm 许可清单为准。

## 按功能拆分的实现与依赖

下面分别列出每个功能的实际实现，避免把一整套应用笼统列为一个库。Windows API 是系统能力；Wallpaper Engine 是外部商业软件；它们与随源码引入的开源库分别列示。原有代码来源及版权集中记录在[来源声明](SOURCE_NOTICES.md)，不会因依赖清单细化而改变。

| 功能 | 实现技术 / 开源依赖 | 本仓库实现位置 | 说明 |
|---|---|---|---|
| 主题库、设置和编辑界面 | React、React DOM、Fluent UI React、Fluent UI System Icons；WebView2 宿主 | [app/web/src](../app/web/src)、[app/src/host.cpp](../app/src/host.cpp) | React 驱动界面，原生消息接口执行系统操作 |
| 锁屏会话与后台生命周期 | C++17、Win32、Windows 服务与会话接口 | [overlay/src](../overlay/src)、[app/src/agent.cpp](../app/src/agent.cpp) | 原生锁屏叠层、服务与管理界面分离；这些接口不是第三方开源库 |
| 图片导入与格式规范化 | Windows Imaging Component（WIC） | [app/src/pictures.cpp](../app/src/pictures.cpp)、[common/src/image.cpp](../common/src/image.cpp) | 格式支持取决于系统编解码器 |
| 视频与音频 | Media Foundation、Windows 音频接口 | [overlay/src/audio.cpp](../overlay/src/audio.cpp)、[common/src/audiocapture.cpp](../common/src/audiocapture.cpp)、[overlay/src](../overlay/src) | 使用系统媒体处理能力，不以 FFmpeg 作为当前打包依赖 |
| 网页 / Live2D | WebView2、网页自己的脚本与模型资源 | [scene/src/web.cpp](../scene/src/web.cpp)、[scene/src/host.cpp](../scene/src/host.cpp) | 不把所有 Live2D 网页等同于内置同一版本 SDK；实际模型与运行脚本随作者项目提供 |
| Wallpaper Engine 场景 | Wallpaper Engine 外部播放、Windows.Graphics.Capture、Direct3D 11 / DXGI | [scene/src](../scene/src)、[common/src/scene.cpp](../common/src/scene.cpp) | 依赖用户安装并运行 Wallpaper Engine，不是完整重写其场景引擎 |
| 组件布局、文字和预览 | XML 组件、Direct2D、DirectWrite | [common/src/components.cpp](../common/src/components.cpp)、[render/src](../render/src)、[overlay/src/componentlayer.cpp](../overlay/src/componentlayer.cpp) | 原生组件格式和渲染代码，不能用一个第三方 UI 包替代描述 |
| Lottie / 矢量动画 | ThorVG；内部使用 RapidJSON、LodePNG、jpgd | [scene/src/lottie.cpp](../scene/src/lottie.cpp)、[vendor/thorvg](../vendor/thorvg) | 本仓库使用 CPU 渲染子集；各解码器许可分别保留 |
| 习俗历 | Windows.Globalization、C++/WinRT | [common/src/calendar.cpp](../common/src/calendar.cpp) | 系统农历换算，离线按日期缓存；未使用小米应用代码 |
| 壁纸吸管 | 浏览器 Canvas、前端交互代码 | [app/web/src](../app/web/src) | 从预览帧采样，不引入 Photoshop 或独立取色库 |
| 主题保存、主题包和安装 | 原生 C++、XML、Windows 安装 / 系统配置接口 | [common/src/theme.cpp](../common/src/theme.cpp)、[common/src/package.cpp](../common/src/package.cpp)、[installer](../installer) | 项目自身实现，不应归入 React、ThorVG 等依赖 |
| 构建与静态检查 | CMake、MSVC、Node.js / npm、TypeScript、esbuild | [CMakeLists.txt](../CMakeLists.txt)、[app/web/package.json](../app/web/package.json)、[app/web/build.mjs](../app/web/build.mjs) | 工具链与随包运行库分开管理 |

## 直接使用的开源项目

| 项目 | 本仓库版本 | 用途 | 许可及本地依据 |
|---|---|---|---|
| [React / React DOM](https://github.com/facebook/react) | 19.3.0 | WebView2 中的管理界面与状态驱动渲染 | MIT；[package.json](../app/web/package.json) 及对应 npm 包许可 |
| [Fluent UI React](https://github.com/microsoft/fluentui) | `@fluentui/react-components` 9.74.9 | 菜单、对话框、下拉框、提示及颜色控件 | MIT；前端构建生成的 npm 许可清单 |
| [Fluent UI System Icons](https://github.com/microsoft/fluentui-system-icons) | `@fluentui/react-icons` 2.0.343 | 界面操作图标 | MIT；图标包版权声明保留于构建许可清单 |
| [ThorVG](https://github.com/thorvg/thorvg) | 1.1.2 | 原生场景中的 Lottie / 矢量内容及相关 CPU 渲染 | [MIT](../vendor/thorvg/LICENSE)；[构建配置](../vendor/thorvg/CMakeLists.txt) |
| [RapidJSON](https://github.com/Tencent/rapidjson) | 1.1.0，经 ThorVG 引入 | ThorVG 的 Lottie JSON 解析 | [MIT](../vendor/thorvg/src/loaders/lottie/rapidjson/LICENSE) |
| [LodePNG](https://github.com/lvandeve/lodepng) | ThorVG 内含 20200306 衍生代码 | ThorVG 内部 PNG 解码 | LodePNG / zlib 风格条款与 ThorVG 修改许可；见 [tvgLodePng.cpp](../vendor/thorvg/src/loaders/png/tvgLodePng.cpp) 文件头 |
| jpgd / Richard Geldreich JPEG 解码代码 | 经 ThorVG 引入的衍生实现 | ThorVG 内部 JPEG 解码 | 原始代码提供 Public Domain / Apache-2.0 双重选择，ThorVG 文件注明采用 Public Domain；修改部分含 MIT 头，见 [tvgJpgd.cpp](../vendor/thorvg/src/loaders/jpg/tvgJpgd.cpp) |

### 构建期工具与类型定义

| 项目 | 版本 | 用途 | 许可 |
|---|---|---|---|
| [TypeScript](https://github.com/microsoft/TypeScript) | 6.0.3 | 前端静态检查 | Apache-2.0 |
| [esbuild](https://github.com/evanw/esbuild) | 0.28.2 | 将前端脚本、样式与图标打包为原生程序资源 | MIT |
| [DefinitelyTyped](https://github.com/DefinitelyTyped/DefinitelyTyped) | `@types/react` / `@types/react-dom` 19.3.0 | React 类型定义 | MIT |
| [CMake](https://cmake.org/) | 构建需要 3.25+ | 原生工程、资源与安装器构建 | 工具本身按其发行许可提供，不作为应用组件打包 |
| [Node.js / npm](https://nodejs.org/) | 本次验证 Node.js 24 | 安装前端依赖、执行构建脚本 | 构建环境工具，不随安装包分发 |

依赖关系还包括 Fluent UI 使用的间接 npm 包。[app/web/build.mjs](../app/web/build.mjs) 从实际打包输入中生成 `npm-licenses.txt`，并保留相关版权 / NOTICE；构建会检查随包声明。上表列主要直接依赖，不能替代完整许可清单。

## Microsoft 平台组件与外部依赖

以下技术用于实现功能，授权与分发方式应与开源库区分。

| 技术 | 实际用途 | 来源与分发 |
|---|---|---|
| Win32 / Windows 服务 / 会话接口 | 窗口、托盘、安装、锁屏会话和生命周期 | Windows 系统 API |
| Direct3D 11 / DXGI | GPU 纹理、壁纸显示、画面传输与部分图像处理 | Windows 系统 API |
| Direct2D / DirectWrite | 原生组件、文字与字体排版 | Windows 系统 API |
| Media Foundation | 视频读取、解码、转码与音视频处理 | Windows 媒体组件，依赖系统支持的编解码器 |
| Windows Imaging Component（WIC） | 图片识别、方向修正、缩放、格式转换 | Windows 图片组件，格式支持受已安装编解码器影响 |
| Windows.Graphics.Capture | 对独立壁纸窗口进行画面捕获 | Windows 系统接口 |
| Windows.Globalization / C++/WinRT | 习俗历农历换算、系统时间和相关 WinRT 接口 | Windows SDK 与系统能力；未引入 JavaScript 农历库或日历网络服务 |
| Microsoft Edge WebView2 | 管理界面及网页 / Live2D 的 Chromium 渲染环境 | SDK / Loader 1.0.4191.47，见 [来源记录](../vendor/webview2/PROVENANCE.txt)、[LICENSE](../vendor/webview2/LICENSE)、[NOTICE](../vendor/webview2/NOTICE)；运行时按 Microsoft 方式安装 |
| Wallpaper Engine | 场景壁纸的外部实时播放来源 | 独立商业软件，用户自行安装并保持运行，未随 Vesper 打包 |
| Windows 系统字体 | Segoe UI、宋体等文字显示 | 使用系统已安装字体，不附带这些字库文件 |

WebView2 Loader 的本地许可与 NOTICE 单独保留，不能把整个 Edge 运行时或 Wallpaper Engine 统称为 MIT 开源依赖。

## 运行结构

1. **管理界面**：Win32 外壳承载 WebView2，React / TypeScript / Fluent UI 负责主题库、设置、导入和编辑。页面通过现有消息接口调用原生命令。
2. **本地媒体**：图片经 WIC 规范化；视频由 Media Foundation 处理，原生播放器与 GPU 资源负责锁屏呈现。
3. **网页 / 场景**：网页由独立 WebView2 渲染程序运行；Wallpaper Engine 场景通过独立壁纸窗口与捕获链路提供画面。作者属性和受支持的内置面板配置随壁纸保存。
4. **组件**：时钟、习俗历、电量、媒体、倒计时与频谱采用 XML 组件和既有设置覆盖机制。习俗历复用 Windows 农历能力并按日期缓存。
5. **取色**：使用浏览器 Canvas 对壁纸预览帧取样，提供像素放大、键盘微调和 HEX 读数，保留原颜色透明度。不能读取跨域视频帧时，先显示可取色的本地静帧。
6. **后台策略**：管理窗口 / 托盘与锁屏服务分离；关闭管理界面并不卸载锁屏服务。场景依赖的 Wallpaper Engine 仍需运行。

这些说明描述当前实现，不承诺所有 Wallpaper Engine 作者脚本、交互或场景特性均已兼容。

## 参考设计与未集成项目

系统预设参考了常见数字排版及用户提供的习俗历截图。此前调研的 [ScreenClock](https://github.com/AlexWuYh/ScreenClock)、[Flip](https://github.com/pqina/flip)、[Clock UI](https://github.com/clock-ui/clock-ui) 未作为运行库或代码依赖加入 Vesper；小米习俗历作为视觉参考，未打包小米应用或其主题资源。

当前预设使用 Vesper 自己的原生组件模板。节气歌是固定文化文字，并非调用黄历 / 天气服务。

## 在哪里查阅完整许可

源码保留根目录 [LICENSE](../LICENSE)、各 `vendor/` 目录中的许可 / NOTICE 及文件内版权头。安装器的 [payload_documents](../installer/CMakeLists.txt) 随程序携带：

- `LICENSE.txt`：项目 MPL-2.0。
- `licenses/WebView2.txt` 与 `licenses/WebView2-NOTICE.txt`。
- `licenses/ThorVG.txt`。
- `licenses/RapidJSON.txt`。
- `licenses/npm.txt`：本次前端打包实际使用的 npm 包声明。

管理界面的「关于」入口已精简，以上文件仍保留在安装目录。导入的壁纸、Live2D 模型、音乐及 Wallpaper Engine 创意工坊作品仍受各自作者授权约束；项目开源许可不代替这些资源的授权。

Rainmeter 的原生转换路径仍由 INI 转换器实现（config/src/rainmeter.cpp），不会执行脚本或插件。新增的原始皮肤运行路径在开发构建中内置 Rainmeter 4.5.28.3936 x64/x86，来源与归档 SHA256 固定在 tools/prepare-rainmeter-runtime.py 和 vendor/rainmeter/manifest.json；用户无需另行安装 Rainmeter。Rainmeter 使用 GNU GPL v2 或更新版本，其 LICENSE.txt、源码地址随内置引擎保留。UsageMonitor 插件修复了缺失性能计数器语言表时的空引用，修改后的完整插件源码、API 包装和导出工具源码在 vendor/rainmeter/usagemonitor，并随运行时安装到 Source/UsageMonitor。对应源码和独立构建命令见其中的 SOURCE.txt。Roslyn 4.8 与 Microsoft ILDAsm 6.0 仅为固定哈希的构建工具，不随产品分发。

原始皮肤的脚本和插件在用户会话的私有 Rainmeter 进程执行。VesperCapture 桥接取得预乘 BGRA 像素，编辑器通过图像接口合成；锁屏服务校验代理进程身份，验证像素包的版本、尺寸、位置和数量，再转发到 SYSTEM 所有的共享内存。锁屏渲染器只读像素，不加载第三方脚本或 DLL。内置引擎的更新检查与自动安装均禁用。原生转换和原始运行是两条不同路径；现阶段不能声称所有皮肤、外部插件、外部程序依赖与交互均已验收。

Rainmeter 核心也从固定提交 `cbd528813fa72fd48fb946c0e994367ed1aca415` 构建：`vendor/rainmeter/core/Skin.cpp` 与 `Skin.h` 修复消息循环重入时刷新释放正在使用的组件问题。构建入口是 `tools/build-rainmeter-core.py`，上游源码归档的 SHA256 固定在其中。安装包携带 `runtime/rainmeter/Source/Core/source.zip`，内含本次修改后的完整对应源码、版本头、许可、CMake 构建入口与构建说明，覆盖 x64 和 x86 核心。文件名和原始 Rainmeter 插件 API 保持一致；这不代表所有皮肤行为均已验证。

`vendor/rainmeter/core/TrayIcon.cpp` 禁止带有 `VesperFramePrefix` 的私有引擎注册托盘图标，覆盖尚未激活皮肤时上游强制显示图标的路径，避免预览进程结束后留下图标残影。普通 Rainmeter 实例的托盘行为保持上游实现；该修改也包含在对应源码归档中。
