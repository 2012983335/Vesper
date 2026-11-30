# Rainmeter / 致美化兼容范围

致美化提供的是皮肤文件；Rainmeter 的安装器解包 RMSKIN，实际显示由皮肤配置、引用文件、数据源（Measure）和绘图元素（Meter）共同决定。Vesper 将可理解的部分转换为原生组件，不安装或启动 Rainmeter。

## 解析流程

1. 解包 ZIP / RMSKIN（支持有限层级的嵌套），仅提取白名单资源。
2. 在引用位置展开 `@Include`；后出现的同名选项覆盖早先值，保留原来的绘制顺序。
3. 展开普通 `#Name#` 和嵌套 `[#Palette[#Theme]]` 变量，限制递归深度与展开大小。
4. 按 `MeterStyle=A|B` 合并样式；后者覆盖前者，当前元素选项最后覆盖。处理相对坐标 `r` / `R` 和隐藏状态。
5. 将支持的数据源与绘图元素转换为受限的原生 XML；静态装饰在导入时转成像素，锁屏不再解析皮肤图片文件。

## 支持与限制

| 内容 | 当前行为 |
|---|---|
| Time + String | 支持常见时分秒、日期及直接 `[Measure]` / `[&Measure]` 引用；遵从 Vesper 全局时间设置 |
| Refract Text Clock | 对原始脚本内容进行 SHA256 匹配后映射为原生英文文字时钟，保留其 12 小时文字表达，使用两行排版；不会执行 Lua |
| PowerPlugin Percent | 映射到原生电量百分比，不加载 DLL |
| NowPlaying Title / Artist / Album / Position / Duration | 映射到当前系统媒体会话，不执行插件、不按皮肤的 PlayerName 选播放器 |
| 静态图片、纯色矩形、简单轴向路径边框 | 保留兼容的颜色、透明度与排版；复杂或过大的图层可能略过 |
| Lua、Calc、CPU / 网络测量、复杂日历、任意插件、频谱及点击动作 | 不执行；相关元素略过或整项标为不兼容 |
| 随包字体 | 不自动安装；本机无相应字体时系统回退，外观可能不同 |
| 作者与许可 | 保留可读取的信息；转换和分享仍须遵守皮肤原许可 |

部分转换仅表示保留了一部分元素，不能保证主视觉可用。VisBubble 是依赖 AudioLevel 和脚本的频谱，当前不支持。Text Clock 的适配仅匹配已验证脚本的内容指纹，不会按文件名猜测并运行其他脚本。

透明度为 0 或 1 的纯色感应底板、空标题不再生成编辑面板；感应底板的位置仍供后续元素的相对坐标计算使用。已保存的旧转换结果需要从原始套件重新导入，不会自动补回未转换的内容。

## 原始套件回归

使用本机原始 `refract_suite_1_1_by_smithxtt.rmskin`：Large Clock / Small Clock 的 12hr、24hr 四个配置和 Text Clock 均完整转换（不保留无可见内容的感应底板与空标题）；绿色文字、日期和路径边框可在原生渲染器中显示。Battery 仍为部分转换。字体是否一致取决于本机字体。

运行 `tools/test-rainmeter-packages.py --refract <原始 RMSKIN 路径>` 可复查四个数字时钟和 Text Clock。原始皮肤不随源码分发。

解析在后台线程执行，支持取消；压缩包展开、文件数、文本、图片、变量递归和原生组件容量均有上限。不能由有限测试保证任意第三方文件都不会出错。

## 语义依据

- [Installing skins](https://docs.rainmeter.net/manual/installing-skins/)
- [Include option](https://docs.rainmeter.net/manual/skins/include-option/)
- [Nesting variables](https://docs.rainmeter.net/manual/variables/nesting-variables/)
- [Meter styles](https://docs.rainmeter.net/manual/meters/general-options/meterstyles/)
- [General meter options](https://docs.rainmeter.net/manual/meters/general-options/)
- [Image meter](https://docs.rainmeter.net/manual/meters/image/)

依据官方公开语义实现转换，未将 Rainmeter 解析器或运行时嵌入 Vesper。
