# GacUI XML 布局构建链

## 当前边界

布局可以使用 XML 编写，在构建时生成普通 C++ 和嵌入资源，再由现有
GacUI Lite 宿主使用。XML 不承担媒体控制器、Presentation 或业务状态管理。
不移动现有源文件，也不引入运行时 XML 解释器、C# 或跨语言 UI 层。

本接入基于 `vendor/gacui` 固定版本 Release 1.4.1.2。
上游 `Tutorial/GacUI_HelloWorlds/CppXml` 示例已经使用
`VCZH_DEBUG_NO_REFLECTION` 和 GacUILite 编译 XML 生成的 C++；生成的反射
实现不需要编入 Lite 应用。

当前接口只支持自包含 XML、`ref.CodeBehind="false"` 和单一目标位宽，
不处理外部文件资源、跨资源依赖、RPC 或双架构合并。

## 工作区接入

`src/ui/gacui/resources/workspace.xml` 定义工作区的四个命名挂载区：
菜单、视频、音频和字幕编辑。`workspace_layout.h` 只为生成控件提供
C++ 挂载点访问器，`WorkspaceWindow` 把既有控制器接到这些区域。
主程序和工作区 smoke 使用同一份生成布局，不保留另一套手写布局回退。

本步刻意保持原有四行几何和编辑行为，以便分别验证构建链与交互迁移。
wx 风格的编辑区/表格拆分、音频/编辑器分隔条、正文即时编辑和视频分离
仍是后续步骤；引入 XML 本身不代表这些能力已经完成。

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
aegisub_add_gacui_resource(target xml name)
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
它必须进入最终可执行文件：不能仅把注册对象藏在静态库里，依赖链接器
碰巧提取。共享布局应使用 OBJECT target，把其对象显式传播到宿主和
相关 smoke 可执行文件；单个可执行文件也可以直接使用资源接口。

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

生成步骤依赖 XML、GacGen target、对应位宽的反射元数据和项目调用脚本。
输入未改变且产物完整时不重新生成；缺少已声明产物时会重新执行。
无需把任何生成文件提交到源码目录，也不要格式化上游生成的 C++。

## 失败语义

`cmake/RunGacuiCodegen.cmake` 在每次生成前解析并核对 staging 路径，
只清理构建目录中该资源的专属产物目录。旧文件不能充当本次生成成功
的证据。

GacGen 子进程有 **120 秒总超时**；超时和非零退出码均导致构建失败。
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
