# 更新说明 / Changelog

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
