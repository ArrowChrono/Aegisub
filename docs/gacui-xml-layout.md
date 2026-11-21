# GacUI XML 布局构建链

## 当前边界

布局可以使用 XML 编写，在构建时生成普通 C++ 和嵌入资源，再由现有
GacUI Lite 宿主使用。XML 不承担媒体控制器、Presentation 或业务状态管理。
不移动现有源文件，也不引入运行时 XML 解释器、C# 或跨语言 UI 层。

初次接入时使用 `vendor/gacui` 的 Release 1.4.1.2；这是历史基线，
不代表当前 vendor 版本。当前构建以仓库实际锁定的 vendor 源码为准。
上游 `Tutorial/GacUI_HelloWorlds/CppXml` 示例已经使用
`VCZH_DEBUG_NO_REFLECTION` 和 GacUILite 编译 XML 生成的 C++；生成的反射
实现不需要编入 Lite 应用。

当前接口支持自包含 XML、`ref.CodeBehind="false"`、显式声明的跨资源
依赖和单一目标位宽。不处理 `content="File"` / `content="Link"`
外部文件资源、RPC 或双架构合并。

## Guidelines 整理的当前边界

P1–P6 的整理限定于应用层 XML、普通布局、呈现状态和共享外观，不是全量
MVVM 重写，也不把媒体、文档和异步生命周期转交给 XML：

- P1 修正 EazyLayout 的对齐、间距和最小尺寸语义。普通 resize 不重建
  布局，工作区 splitter 的当前尺寸仍由原宿主管理。
- P2 为当前可见文案接入既有本地化来源；XML 的 `Localize` 和 C++ 的
  翻译设施沿用同一语言策略，不新增平行字典。
- P3 将 Paste Over 和通用进度框的固定控件树迁入 XML；取消、关闭、
  工作任务完成和宿主退出仍遵守原来的所有权与生命周期边界。
- P4 将工具栏的选中背景、图标和启用态复用到 `toolbar_icon.xml` 模板，
  不增加第二套命令状态或重复派发操作。
- P5 将 Preferences 的原始输入、按页捕获的 typed draft、baseline 与
  持久化适配分开；详见 [Preferences](gacui-preferences-port.md)。
- P6 将 Preferences 和 Style Editor 的首个无效字段及原因呈现到视图，
  由同一校验结果控制接受按钮；详见 [Style Editor](gacui-style-editor.md)。

这些阶段的完成结论仅适用于各阶段实际验收的 Windows 配置。历史上
原生剪贴板环境前置失败、一次独立外部文件替换 IO 失败仍保留在验收记录中；
不把局部通过或之后的成功运行解释为所有历史运行全绿，也不宣称其他平台、
语言、主题、DPI 或全应用 accessibility 已全部覆盖。

### P7 普通 Table 的渐进整理

本批仅将 `video_jump.xml` 和 `single_choice.xml` 的普通表单与按钮区改用
EazyLayout。生成类、命名控件、控件顺序、本地化绑定、输入与选择契约，
以及 C++ 事件、关闭和回调所有权均保持原边界，没有改动业务适配器。

两者的外侧 inset 分别由独立 Bounds 保持为 12 和 10，内部间距分别为
6 和 8；按钮区独立使用 8 的间距，不将会被 EazyLayout 覆盖的
`AlignmentToParent` 当作外侧 inset。输入、标签和按钮使用内容最小尺寸，
保留编辑器 30 高、按钮 80×30 的 preferred minimum，而不再用固定行列
截断内容。Jump 的剩余空白行仍伸缩；Single Choice 的两种候选 TextList
仍放在同一个 Bounds payload 内，显示切换与滚动策略继续由原 adapter 负责。

当前 SDK 的普通 TextList 将自然宽度的单行 caption 裁切到 viewport，
不按 caption 宽度提供水平滚动。P7 保留这个行为；长文本回归实际扩大
原生窗口，验证完整提示和 caption 后缀进入 viewport，随后继续选择和取消，
而不是为迁移增加一套滚动实现。P7 验收时的历史基线中，测试配置的初始
提示自然 minimum 为 600、实际宽为 599；旧 Table 对照得到完全相同的结果。
P7 没有修复这个初始尺寸限制，也没有把扩大窗口后的完整显示当作初始
尺寸已修复。后续定位到 Windows SDK 的 fractional-DPI extent 截断：
逻辑 minimum 634×419 在 120 DPI 下先变为 native 792×523，再读回为
633×418，重复 minimum enforcement 仍得到相同尺寸，无法收敛。
独立授权的 build-local extent 适配仅对 `Convert(Size)` 向上量化，未改动
vendor 源码或 gitlink；最终严格验证记录为 native 793×524、逻辑 634×419、
提示实际宽 600。根因、引入历史和后续验收边界见
[SDK 已知问题](gacui-sdk-known-issues.md#fractional-dpi-native-extent-conversion-undercuts-minimum-size)。

以下 Table 有具体几何或运行时契约，不属于本批机械替换范围：

| 资源 | 保留理由 |
| --- | --- |
| `video_details.xml` | `DetailsWindow::HideOptional` 使用命名 `fields` 的 `SetRowOption` 将不可用信息行收为零高 |
| `automation_parameter.xml` | 参数模型在运行时配置命名 `fields` / `footer` 的行列、跨格和按钮 |
| `style_manager.xml` | 次级窗口命名 `messageCell` / `entryCell` 随输入、选择、预览模式切换最小尺寸约束 |
| `subtitle_properties.xml` | 多行共享标签列，PlayRes/LayoutRes 与视频按钮组成嵌套几何，不是独立的一列表单 |
| `color_picker.xml` | 自绘 spectrum/slider、条件 alpha 区域和 palette 共同约束二维几何 |
| `workspace.xml` | splitter、媒体挂载区及隐藏后的零尺寸行列属于实际运行时几何状态 |

保留不表示这些资源永远不能迁移；后续需要针对相应契约单独设计和验收。

### P7 验收（2026-10-19）

在既有 Windows x64 / RelWithDebInfo 配置中，重建实际应用及相关 consumers，
22 个唯一 CTest 名称通过、无失败或跳过；不是重跑整个历史 GUI 测试集合：

- `gacui_video_jump_smoke` 验证 VFR/CFR 联动、非法输入、接受前不 seek、
  确认/取消、实际解码像素及 detached / stale-source / teardown 契约；
  `VideoJumpNativeFormGeometryPreservesLabelsEditorsAndFooter` 同时检查两个
  标签、编辑器、按钮的 minimum、祖先 containment 和不重叠。
- `gacui_workspace_smoke` 的
  `WorkspaceNativeSingleChoiceScrollReopenAndCompletion` 覆盖 radio / text
  列表、原生 Home/End 的纵向滚动边界、重复打开、空列表拒绝接受、长文本
  裁切与扩大窗口后完整显示，以及精确一次 completion、owner / focus / 来源
  像素 / 文档历史不变。最终原生截图与几何数据已一并核对。
- 组合回归包括 Preferences 的编辑、Apply/Cancel、UIA、窄窗口、语言回退与
  双语大字体，Style Editor/Manager、进度框、Paste Over、字体收集和导出；
  普通非 trial shipping EXE 的英文、中文 UIA 两项也通过。
- `test-aegisub` 完整 C++ 测试实际运行 2876 项：2853 通过、23 项按既有
  配置跳过、0 失败。两个修改的测试 CPP 使用独立编译数据库检查；不以
  编译成功替代上述运行证据。

汇总、JUnit、原生 TSV 和截图由构建 artifacts 保留在
`build-dir/artifacts/gacui-guidelines/p7` 及各测试 fixture 下。新增测试的
render 时序、初始滚动预期、长文本错误预期和旧 Table 对照失败均保留，
不把它们改写为最终测试全程无失败；既有平台、主题、DPI 与 accessibility
覆盖边界仍适用。

## 第一步：工作区接入（历史）

第一步的 `src/ui/gacui/resources/workspace.xml` 定义四个命名挂载区：
菜单、视频、音频和字幕编辑。当时的 `workspace_layout.h` 只为生成控件
提供 C++ 挂载点访问器，`WorkspaceWindow` 把既有控制器接到这些区域。
主程序和工作区 smoke 使用同一份生成布局，不保留另一套手写布局回退。

第一步刻意保持原有四行几何和编辑行为，以便分别验证构建链与交互迁移。
下方“初次接入验证”记录的是这个阶段，不代表第二步布局已经验收。

## 第二步：分区布局与显示模式

第二步仍由同一份 XML 生成工作区骨架，不创建第二套窗口、媒体会话或
绘制后端。当前结构改为：

```text
菜单栏（全宽）
字幕命令工具栏（全宽）
┌────────────────┬─────────────────────────────────┐
│ 视频           │ 音频                            │
│                ├─ 音频/编辑器水平分隔条 ──────────┤
│                │ 字幕时间与正文编辑              │
├─ 上部工作区/字幕表格水平分隔条 ──────────────────┤
│ 字幕表格（全宽）                                  │
└───────────────────────────────────────────────────┘
```

`workTable` 管理上部工作区与字幕表格，`mediaTable` 管理左侧视频与
右侧音频/编辑区，`audioTable` 管理右侧音频与正文。两个水平分隔条
分别改变自己的表格行，视频宽度由独立的垂直分隔条改变。字幕工具栏和
表格从编辑控制器的内部几何中拆出，通过命名挂载点接入，但仍使用原有
控件实例、命令、选择和文档历史。

主窗口的初始客户区为 1280 x 800。初始媒体布局使用约 400 像素视频
宽度、480 像素上部高度和 210 像素音频高度；剩余空间交给正文和表格。
工作区内的视频/音频使用紧凑排列，独立视频探针仍保留原排列。
这些尺寸都是 GacUI 布局坐标，不是固定物理像素或媒体分辨率。

### 分隔条、最小尺寸和收起

使用固定版本 GacUI 的原生 `RowSplitter` / `ColumnSplitter`，保持
`Absolute + Percentage` 的分配方式。原生 splitter 只把相邻绝对尺寸
限制到至少 1，因此宿主补充有界尺寸限制：视频至少 360 x 320，右侧
至少宽 620，音频至少高 180，正文至少高 200，表格至少高 140。每个
分隔条仍可拖动，但不能把其他必要控制区挤出其可用范围。

两个水平分隔条的作用域分别是外层工作区和右侧音频区，不共用一个行
索引或拖动状态。改变外层尺寸时，内层仅在剩余空间不足以满足正文
最小高度的情况下收敛到合法范围。视频宽度限制也为右侧控制区留出
最小宽度，而不是依赖显示器上恰好有足够的空间。

隐藏媒体区时，既隐藏对应 cell、mount 和 splitter，又把其行或列设置
为 `Absolute(0)`，同时将这个专用二分表格的 `CellPadding` 设为 0；
单独 `SetVisible(false)` 不会消除表格为固定行列预留的间距。展开时
恢复 6 像素间距和上次有效尺寸。正文与表格之间的主分隔条仍保留。

视频宽度、音频高度，以及有媒体/仅字幕两种状态下的上部高度，只在
当前 `WorkspaceLayout` 实例内保存。它们尚未写入用户配置，关闭主窗口
再启动后不会承诺恢复上次分隔位置。

### 显示模式不等于媒体关闭

`WorkspaceWindow::SetDisplayMode` 对应 View 菜单的四个命令：

| 命令 | 显示内容 |
| --- | --- |
| `app/display/subs` | 仅字幕编辑与表格 |
| `app/display/audio_subs` | 音频与字幕 |
| `app/display/video_subs` | 视频与字幕 |
| `app/display/full` | 视频、音频与字幕 |

新工作区初始为仅字幕。菜单可以显式显示尚未加载来源的空媒体区，方便
选择 provider 和点击 Open；空区不是“必须先有来源才能显示”。进入
opening 状态时自动显示相应区，明确关闭来源后自动隐藏；普通帧、音频
位置和进度更新不应反复覆盖用户手动选择的显示模式。
已加载来源被隐藏后再打开替换来源，也会显示进度和轨道选择。首次打开
失败时保留错误区，不能将错误文字随空媒体区一起收起。

模式切换同步完成 GacUI 的布局计算，随后仍由原父窗口的呈现流程绘制；
不从独立 surface 主动交换缓冲，也不以等待或重复重绘掩盖未完成的布局。

窗口缩放、分隔条拖动和尺寸限制只调整 composition，不停止播放、关闭
来源、重新创建 surface 或重新打开 provider。真正发生显示模式变化时，
沿用 wx 的语义，仅停止活动的协调视频播放；不关闭媒体，也不清除正文
草稿、选择或撤销历史。隐藏区内的键盘焦点先转回正文编辑器。

从隐藏视频状态执行 `video/play` / `video/play/line` 时，先显示视频，
再启动原有协调播放流程。它仍需等待真实首帧绘制完成，不以隐藏缓存
或仅改变 frame 数字冒充 first-draw gate 已通过。

### 本阶段边界

本阶段改动位于 GacUI 宿主、XML 骨架和控件挂载布局；不修改共享媒体
provider、解码、缓存、FFT、时钟或 composited surface 的核心行为。
第二步自动化结果单独记录如下，不改写第一步的历史验证结果。

第二步结束时，正文即时写回、移除 Apply 及对应撤销事务，以及视频分离
窗口的所有权、焦点和生命周期验收仍待实现。这里保留当时的布局边界，
不把后续功能算作第二步的结果。后续正文与对白打轴交互的实现边界见
[对白编辑与媒体工作区](gacui-dialogue-workspace.md)。

### 第二步验证（2026-09-22）

- `build-gacui` 保持 RelWithDebInfo/x64、wx OFF、GacUI ON、Skia audio ON。
  构建 `AegisubGac` 和本轮十五个相关 smoke targets。
- CTest 十五项通过：`gacui_workspace_smoke`、`gacui_playback_smoke`、
  `gacui_media_commands_smoke`、`gacui_media_workflow_smoke`、
  `gacui_timing_smoke`、`gacui_editor_smoke`、`gacui_document_ops_smoke`、
  `gacui_hotkey_smoke`、`gacui_progress_smoke`、`gacui_paste_over_smoke`、
  `gacui_clipboard_smoke`、`gacui_waveform_smoke`、`gacui_audio_smoke`、
  `gacui_skia_audio_window_smoke`、`gacui_video_session_smoke`。
- 工作区十一组检查使用 GacUI 自有 IO，在隔离桌面上操作真实分隔条和
  View 弹出菜单；验证独立拖动、极限尺寸、收起/恢复、草稿与来源保留、
  隐藏状态换源，以及首次失败后保留错误并恢复成功。
- 视频原始像素保持基线一致；不把 GL framebuffer 的 alpha 当作呈现
  alpha。另在同设备的独立 D2D 目标上验证实际视频元素覆盖彩色背景，
  包括黑边不透底和字幕仍可见。该检查不等同于 OS scan-out 证据。
- 播放验收区分普通 resize/分隔条变化、重复当前模式、实际模式切换及
  从隐藏状态重新播放；检查真实首帧门、音频播放身份、来源与正文草稿。
  最小窗口下保留所有实际可见控件的 bounds 和不重叠检查。
- `build-dir` 既有 wx 配置的 RelWithDebInfo `test-aegisub` 全套运行：
  2690 项，2654 通过、36 项按既有条件跳过、0 失败。
- 修改的 C++ 使用独立 `build-tidy` 数据库运行 clang-tidy；没有新增
  modernize-/performance- 告警。生成的 C++ 不手动格式化。

没有运行读取系统剪贴板的 native-clipboard smoke，也没有切换到测试
桌面或注入全局鼠标键盘。复杂媒体/Opus 待处理验收未纳入本阶段结论。

## 构建工具与运行时分离

`cmake/GacuiCodegen.cmake` 定义独立构建工具 target `aegisub_gacgen`，
其源码来自固定版本的 `Tools/Executables/GacGen` 和 `Import`。
它使用 `VCZH_DEBUG_METAONLY_REFLECTION`，包含资源编译需要的
Workflow/compiler 实现，但不链接 `aegisub_gacui_runtime`。

应用继续使用 `VCZH_DEBUG_NO_REFLECTION` 的 Lite runtime。
GacGen 的编译依赖不传播到核心库或应用链接依赖中。工具是
`EXCLUDE_FROM_ALL` target，由资源生成步骤按需构建；也可以单独构建
`aegisub_gacgen`。

资源生成步骤把对应的 `Reflection32.bin` 或 `Reflection64.bin` 复制到
构建出的工具旁边，然后根据 CMake 目标指针大小调用 `/C32` 或 `/C64`。
不使用 `CppMerge`、上游 `GacBuild.ps1` 或全局安装，不修改注册表。

## 资源接口

调用形式：

```cmake
aegisub_add_gacui_resource(target xml name [DEPENDENCIES resource_name ...])
```

XML 中的 `GacGenConfig/Cpp` 必须与 `name` 参数一致。例如：

```xml
<Folder name="GacGenConfig">
  <Folder name="Cpp">
    <Text name="SourceFolder">Source</Text>
    <Text name="NormalInclude">GacUI.h</Text>
    <Text name="Name">AegisubWorkspace</Text>
    <Text name="CppResource">AegisubWorkspaceResource.cpp</Text>
  </Folder>
</Folder>
```

函数向 target 添加生成的 `PartialClasses.cpp` 和 `Resource.cpp`，
并公开仅用于构建的生成头文件目录。调用方需另行链接 Lite runtime，
以获得 GacUI 头文件和 `VCZH_DEBUG_NO_REFLECTION` 使用要求。

资源 `.cpp` 自带插件注册，并嵌入不包含 Workflow 程序的二进制资源。
共享布局使用 OBJECT target，并通过 `aegisub_link_gacui_layouts` 向静态库
传递生成头文件和构建依赖。应用和相关 smoke 可执行文件直接链接布局对象，
以保留插件注册。这样也能避免静态库重复收录布局对象，触发 MSVC Release
IPO 的 4 GiB 归档上限。单个可执行文件也可以直接使用资源接口。

### 跨资源依赖

先声明依赖资源，再在使用方列出其资源名。例如共享 `integer_spinner.xml`
声明为 `AegisubIntegerSpinner` 后，表单通过 `DEPENDENCIES
AegisubIntegerSpinner` 引入。共享资源应提供具名的
`GacGenConfig/Metadata`（如 `ResourceMetadata Name="AegisubIntegerSpinner"`），
而不是仅靠生成的 C++ 类名连接。`CMakeLists.txt` 中的资源名、XML metadata
和生成配置名称必须一致。

`RunGacuiCodegen.cmake` 为使用方的 staging XML 注入具名 metadata 的
Dependencies、依赖头文件和资源映射，调用 GacGen `/P32` 或 `/P64`。
使用方不要同时手写这份由 runner 管理的 metadata。CMake 同时建立生成
顺序和依赖 stamp；运行时仍需保留依赖资源的 OBJECT 注册对象，不可只
在编译期找到头文件就视为资源已注册。当前 Style Editor 和 Preferences
共同依赖 NumericSpinner、ColorSwatch 和 WrappingLabel 资源。

## 产物与增量依赖

所有 staging、日志和生成文件位于构建目录的
`gacui-generated/<name>/<configuration>/` 下；单配置生成器不额外使用
配置子目录。Visual Studio 使用 `CMAKE_CFG_INTDIR`，保持项目的 CMake
3.16 最低版本要求。

主要产物为：

- `Resource.xml`：构建目录中的输入副本；
- `Source/<name>.h`、`Source/<name>PartialClasses.h`；
- `Source/<name>PartialClasses.cpp`、`Source/<name>Resource.cpp`；
- `Source/<name>Reflection.h`、`Source/<name>Reflection.cpp`：保留生成，
  但不加入 Lite target 的编译源；
- `Resource.xml.log/`、`stdout.log`、`stderr.log`：编译器诊断；
- `codegen.stamp`：仅在验证成功后写入。

生成步骤依赖 XML、GacGen target、对应位宽的反射元数据、项目调用脚本，
以及显式资源依赖的生成 stamp。
输入未改变且产物完整时不重新生成；缺少已声明产物时会重新执行。
无需把任何生成文件提交到源码目录，也不要格式化上游生成的 C++。

## 失败语义

`cmake/RunGacuiCodegen.cmake` 在每次生成前解析并核对 staging 路径，
只清理构建目录中该资源的专属产物目录。旧文件不能充当本次生成成功
的证据。

GacGen 子进程有 **300 秒总超时**；超时和非零退出码均导致构建失败。
由于上游编译器可能在记录资源错误后仍返回零，调用脚本还会检查
`Errors.txt`，并要求本次生成的六个 C++/头文件全部存在且非空，
最后才写入 stamp。失败时保留本次日志供诊断，不降级使用旧布局。

## 初次接入验证（2026-09-22）

- `build-gacui`，RelWithDebInfo/x64，wx OFF、GacUI ON、Skia audio ON：
  构建 `AegisubGac`、`gacui-workspace-smoke` 及下述相关 smoke targets。
- 工作区 smoke 的九组检查覆盖实际生成控件、命名挂载点、窗口尺寸改变
  与恢复、音频按钮事件，以及原有 Y4M/libass、编辑历史和关闭工作流。
- CTest：`gacui_workspace_smoke`、`gacui_media_commands_smoke`、
  `gacui_playback_smoke`、`gacui_timing_smoke`、`gacui_document_ops_smoke`、
  `gacui_hotkey_smoke`、`gacui_progress_smoke`、`gacui_skia_audio_window_smoke`、
  `gacui_video_session_smoke` 共九项通过；使用隔离桌面，不注入全局输入。
- 真实 GacGen：有效 XML 成功；未知控件和语法损坏均失败且不沿用旧输出；
  修复后恢复成功，六个输出文件哈希一致；外部文件资源明确拒绝。
- 真实 CMake 增量：无改动不生成；缺失生成文件或 XML 时间戳改变均重新
  生成，嵌入资源输出保持一致。
- `build-dir` 保持既有 wx 配置，RelWithDebInfo 的 `test-aegisub` 全套运行：
  2690 项，2654 通过、36 项按既有功能/运行库条件跳过、0 失败。
- 改动的 C++ 翻译单元使用独立 `build-tidy` 编译数据库检查；
  新增代码没有 modernize-/performance- 告警。

本步未运行或收尾待处理的复杂媒体 seek 验收，也未修改 Opus 时轴逻辑。
