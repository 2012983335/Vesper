# 更新说明 / Changelog

## 1.0.5 — 2026-11-30

- 修复雨滴组件扫描及图片转换占用界面线程的问题，导入过程改为后台执行。
- 取消和关闭窗口时先停止扫描，再清理临时目录；取消组件选择不会中断其他类型的导入。
- 套件中的静态装饰超出组件容量时，优先保留可转换的时钟文字，并标明部分转换。
- 限制装饰图层的显示尺寸，避免极端缩放创建过大的图形图层；保留较长的作者及许可署名。
- 增加损坏压缩包、文件数量、展开大小、过深嵌套、取消导入及原生图片渲染的回归检查。

Rainmeter scans and image conversion now run off the UI thread. Cancellation waits for scanning to stop before cleanup, and oversized decorations can be omitted while preserving compatible clock text.

## 1.0.4 — 2026-11-30

- 致美化／Rainmeter 导入支持 ZIP 中嵌套的 RMSKIN、ZIP，自动读取套件中的独立配置和资源引用。
- 组件选择中展示可转换、部分转换及无法转换的项目，并提供未转换原因；全部不兼容时也能查看结果。
- 时钟、日期组件可保留兼容的静态 PNG、JPEG、BMP 装饰，包含透明度和图像着色。图片在导入时转换为受限的固定像素数据，随原生组件保存及导出。
- 保留原有脚本、插件和频谱限制；字体仍需已安装，复杂绘图、图片变换和超出大小限制的图片会略过或提示不支持。

Rainmeter imports now scan nested skin packages, show per-configuration compatibility results, and preserve supported static decorations as native pixel layers. Scripts and plugins are not executed.

## 1.0.3 — 2026-11-30

- 场景捕获结束时先停止并释放捕获会话，再关闭对应的 Wallpaper Engine 窗口，避免捕获与窗口销毁交叉进行。
- 跨进程窗口定位改为异步，场景关闭命令缩短等待，并拒绝没有明确目标的控制命令。
- 共享预览连接切换不再清空其他预览实例，快速尺寸变化延迟启动，减少重复创建渲染进程。

Scene capture now stops before its Wallpaper Engine window is closed. Cross-process window positioning is asynchronous; shared-preview handshakes no longer discard unrelated renderers, and resizing coalesces renderer starts.

## 1.0.2 — 2026-11-30

- 全屏预览改用复用的只读共享像素缓冲区，减少网页／场景每帧位图传输和解码开销，保持原分辨率；旧版 WebView2 自动回退到原预览方式。
- 预览时暂停主题页背后的预览；退出或最小化时释放预览渲染资源。
- 预览使用无边框全屏窗口，铺满当前显示器；退出后恢复原窗口的位置与尺寸。
- 鼠标停止移动 5 秒后隐藏操作提示、退出按钮和指针；移动鼠标后恢复，Esc 始终可退出。主题中的时钟及其他组件继续显示。
- 壁纸自带的装饰细边保持原样。

Fullscreen previews now use a reusable read-only shared pixel buffer, hide controls and the cursor after five idle seconds, and fill the current monitor without a window frame. Theme widgets and wallpaper artwork are preserved. Exiting restores the original window placement.

## 1.0.1 — 2026-11-30

本次合并此前未发布的本地更新，版本号改为三段数字，不再使用 preview 后缀。

### 新增

- 播放列表：保存多个列表，支持每次锁屏顺序／随机、自定义间隔、时间段、工作日／周末及固定昼夜轮换。仅在下一次锁屏时选取，不在持续锁屏中切换。
- 固定昼夜使用北京时间：06–12 早晨、12–16 正午、16–20 黄昏、20–06 夜晚。
- 配置本地备份与恢复、JSON 导入／导出。恢复前备份现有配置；配置文件不包含壁纸和组件资源。
- 自动检查更新、手动检查及版本下载入口，不自动下载安装。
- 崩溃记录和一键导出诊断信息；日志、配置等诊断内容由用户选择导出，不自动上传。
- 致美化组件浏览入口与 Rainmeter 兼容导入，支持 INI、RMSKIN、ZIP，将兼容时钟、日期文字转换为可编辑的原生组件，无需 Rainmeter 常驻。
- 组件补充日历卡片、简约农历和横排时钟；样式统一由“编辑 → 添加组件”管理，24 小时制等全局时间设置保留。

### 优化与修复

- 网页／场景实时预览和悬停卡片复用画面，改进帧同步、捕获纹理复用与预览加载。
- 解锁后默认释放锁屏播放器和媒体进程；最小化管理窗口暂停实时预览并挂起 WebView。
- 常规设置集中显示“开机自启、静默启动、启动后退出后台、解锁时释放内存”。静默启动与启动后退出后台互斥；解锁时释放内存默认执行，无开关。
- 修复后台退出开关被错误命名为释放资源的问题。
- 更新中英文使用说明与开源技术说明。

### 兼容范围

- 本次安装包为 Windows 10／11 x64，覆盖安装保留配置与主题库。
- Wallpaper Engine 场景仍依赖其常驻运行。真实帧率取决于硬件和壁纸本身。
- Rainmeter 转换优先支持 Time measure 与 String meter，不导入图片背景、脚本、插件、绘图仪表、点击动作或字体；排版可能需要调整，原作者许可仍适用。
- 实际验证包括原生自动测试、配置往返、压缩包读取、组件导入，以及两次锁屏的顺序轮换与解锁资源释放。

### English

- Switch to version 1.0.1 without a preview suffix.
- Add next-lock playlists, fixed Beijing-time day periods, configuration backups and JSON restore/export.
- Add update checks, crash records and local diagnostic export.
- Import compatible Rainmeter clock/date text from INI, RMSKIN and ZIP as native widgets, without a Rainmeter runtime dependency.
- Improve live wallpaper previews and release playback resources after unlocking.
- Group startup options under General and keep memory release automatic.
- This installer targets Windows x64. Wallpaper Engine scenes still require Wallpaper Engine; Rainmeter scripts, plugins and image-based layouts are not converted.
