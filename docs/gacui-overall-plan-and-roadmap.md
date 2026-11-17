# Aegisub 从 wxWidgets 迁移至 GacUI 总体进度与后续推进计划

> **对账基线**：`9c211b2ac`（2026-10-26）。本文基于仓库当前源码、构建拓扑及专题验收证据整理，作为总体架构进度、功能完成度、推后/挂起边界与下一阶段推进方向的汇总入口。细粒度台账与单次运行证据仍以 [迁移主台账](gacui-migration-ledger.md) 及各专题文档为准。

---

## 一、 总体架构与核心解耦进度

项目采用**“无框架核心下沉（`aegisub_core`）+ 双宿主并存（`Aegisub` wx / `AegisubGac` GacUI）”**的演进策略（见根 [`CMakeLists.txt`](../CMakeLists.txt) 的 `AEGISUB_BUILD_WX_HOST` 与 `AEGISUB_BUILD_GACUI_HOST`）。

### 1. 已完成剥离并由双宿主共享的底层与核心（`libaegisub` + `aegisub_core` + `aegisub_app_runtime`）

`aegisub_core` 强制使用 `libaegisub/lagi_pre.h`（不含任何 wx 头文件）作为预编译头防火墙，确保任何向核心回流的 wx 依赖在编译期直接报错：

- **ASS 与字幕数据模型**：ASS 文件结构、解析器、导出/保存核心（`ass_io_core`）、样式与存储、卡拉 OK 音节解析、时间轴投影、自动保存恢复目录快照（`autosave_recovery`）、全套字幕格式读写（ASS / SSA / SRT / TXT / MicroDVD / TTXT / MKV / EBU3264 / Encore / TranStation）。
- **无 UI 编辑、网格与时间轴核心算法**：`subtitle_edit_ops`、`subtitle_editor_ops`、`subtitle_grid_ops`、`subtitle_grid_folding`（折叠投影）、`subtitle_timing_ops`、`timing_processor_plan`、`shift_times_plan`、`resample_dialog_policy`、`resolution_resampler`、`subtitle_history`（撤销/重做模型）、`selection_controller` 与选区导航历史（`selection_navigation_history`）。
- **视觉工具几何求解与运动跟踪核心**：`visual_edit_controller`、`visual_ass_edit`、`perspective_*` 四边形/标签求解器、`motion_track/*`（平面/相似/平移跟踪后端与几何应用计划）。
- **媒体解码、字幕渲染与缓存管线**：内置 Dummy/YUV4MPEG、FFMS2、LsmasNative、Avisynth 音视频 Provider 与管理目录；libass（运行时加载）、CSRI、PGS/VobSub 次字幕解码；libplacebo 运行时渲染后端；音频分析/频谱 FFT（FFTW3/PFFFT）/波形摘要缓存；SceneChange NativeAOT 关键帧检测运行时与缓存。
- **Lua 自动化与外部调试核心**：`auto4_lua*`、脚本集合、断点存储、DAP 调试服务（`automation_debug_service`）、LuaLS 进程与协议客户端（`lua_language_server*`）。
- **跨平台字体工程核心与 C ABI 门面**：字体收集核心（`font_collector_core`）、字体家族观测与缓存、变体解析与便携性审计（`font_portability_audit`）、名称规范化（`font_name_normalization`）、聚合字体使用清单与文件监听（`font_usage_inventory*`），以及对外 `aegisub_core_c_api` 与 `aegisub_fontcollector` SDK 目标。

### 2. 仍留在 wx 宿主待抽象或按宿主分治的旧耦合簇

以下旧代码因公共头文件暴露 wx 类型而保留在 `Aegisub`（wx 可执行目标）内，GacUI 宿主已通过独立宿主实现或共享核心策略绕开其阻塞：

- **旧导出过滤器基类**：`ass_export_filter` / `ass_exporter` 公共签名含 `wxWindow*` / `wxSizer*`；GacUI 通过 [`subtitle_export.cpp`](../src/ui/gacui/subtitle_export.cpp) 与 [`export_dialog.cpp`](../src/ui/gacui/export_dialog.cpp) 直接驱动导出管线。
- **旧 wx 音频绘制簇**：`audio_renderer*` / `audio_marker` / `audio_colorscheme` 耦合 `wxDC`/`wxBitmap`；GacUI 使用独立的 [`aegisub_audio_content`](../CMakeLists.txt) CPU 内容管线配合原生波形视图（[`audio_waveform.cpp`](../src/ui/gacui/audio_waveform.cpp)）或可选 Skia GPU 合成视图（[`audio_skia_view.cpp`](../src/ui/gacui/audio_skia_view.cpp)）。
- **旧文档与窗口上下文**：`context.cpp`、`project.cpp`、`subs_controller.cpp` 耦合 wx `FrameMain` 与 `DialogManager`；GacUI 由 [`SubtitleDocument`](../src/ui/gacui/subtitle_document.h)、[`EditorWindow`](../src/ui/gacui/editor_window.h) 与 [`WorkspaceWindow`](../src/ui/gacui/workspace_window.h) 承担单一真值所有权。

---

## 二、 GacUI 宿主（`AegisubGac`）已完成并验收的能力版图

在 [`src/ui/gacui/`](../src/ui/gacui/CMakeLists.txt) 下，主工作流及 35+ 个 XML 对话框/组件已完成接入，并在 Windows x64 `RelWithDebInfo`（含 120 DPI / 125% 缩放）下完成了专项及多阶段跨进程组合验收（如 [Daily 组合](gacui-daily-integration.md)、[Final 13 阶段双生命周期组合 `ACCEPT-05`](gacui-final-integration.md)、[端点与导出参数组合 `M2`](gacui-endpoint-underline.md)）：

1. **工作区、布局与基础交互（`UI-01` ~ `UI-09`）**
   - 主窗口分栏布局、XML 菜单、主工具栏、Commands Bar、状态栏四字段、最大化状态持久化（`UI-05`）。
   - 四种工作区显示模式切换（`UI-02`）、工具栏显隐与全局时间轴热键（`UI-04`）。
   - Style / Actor / Effect 选择器，以及 Layer 与 L/R/V 边距的 4 个 [`NumericSpinner`](../src/ui/gacui/numeric_spinner.cpp)（支持鼠标步进、方向键步进及完整整数输入实时提交，`UI-06`）。
   - 界面语言切换（`app/language` 下次启动生效，`UI-08`）、About、Log Viewer 及 5 条全局 Help 链接路由（`UI-09`）。
2. **字幕正文编辑、网格与选区（`EDIT-01` ~ `EDIT-15`, `GRID-01` ~ `GRID-03`）**
   - 基于 stock `GuiDocumentViewer` 的共享编辑器：Unicode 正文实时编辑、粗/斜/下划线/删除线、字体与四色选取、Original 原文对照、独立时间草稿、全局 Undo/Redo 与保存检查点（`EDIT-01`）。
   - 结构化行操作：前/后插入、删除、普通复制、上下移动（`EDIT-02`）、交换与全文档行全选（`EDIT-03`）、4 种合并模式与 Recombine（`EDIT-06`）、按 Unicode 空白分词切行（`EDIT-07`）、**全部 8 条光标/当前帧/视频时间切分与插入路由（`EDIT-08`）**、连续时间轴衔接与前后导时间增减（`EDIT-15`）。
   - 排序与导航：原有 6 键稳定排序（`EDIT-04`）+ **新增文本/去标签文本/原始长度/渲染字符数 4 键排序（`EDIT-05`）**；普通选区与当前视频时间可见行选择（`EDIT-09`）；**稳定行 ID 选区历史回退/前进与显式 Pin 锚点（`EDIT-10`）**。
   - 网格与剪贴板：**折叠投影、全部 8 个 `grid/fold/*` 命令与折叠槽显隐（`GRID-01`）**；8 列自适应宽度、手动拖拽分隔、13 色调色板与 CPS 告警列（`GRID-02`）；Override 标签隐藏/简化/显示切换（`GRID-03`）；行复制/剪切/粘贴与字段选择性 Paste Over（`EDIT-11`）。
   - ASS 智能输入与辅助：Phase 1 智能 Home/End、成对符号补全/跳过/退格、按编辑单元双击选词、**ASS 标签块左右移动命令与可配热键（`EDIT-12`）**；**普通 ASS 参数 Call Tips、当前行拼写检查下划线与替换、当前行同义词（Thesaurus）三级状态菜单、语法高亮前景色与编辑器主题色恢复（`EDIT-13`）**；**普通 ASS 三次贝塞尔曲线端点 X/Y 下划线及 Preferences 实时联动（`PREF-04` / `9c211b2ac`）**。
3. **文件接入、恢复与工程关联（`FILE-01` ~ `FILE-07`）**
   - ASS/SSA/SRT/TXT/MicroDVD/TTXT 及 MKV 内嵌 ASS/UTF8 字幕打开、保存与关闭守卫（`FILE-01`, `FILE-02`）。
   - 显式字符集选择打开、从当前已加载 Matroska 视频打开内嵌文本字幕（`subtitle/open/video`，`FILE-03`）。
   - 自动保存/周期备份/原始副本发现与恢复选择器（`subtitle/open/autosave`，`FILE-04`）、字幕与媒体最近文件 MRU（`FILE-05`）。
   - 启动命令行多文件、单独媒体文件、`--media` 显式容器开关及原生窗口文件拖放（File Drop）的主/副字幕与媒体聚合接入（`FILE-06`），以及工程关联媒体与保存相对路径重写（`FILE-07`）。
4. **工具集、Lua 宏与导出（`TOOL-01` ~ `TOOL-09`, `LUA-01` ~ `LUA-05`, `EXPORT-01`）**
   - Subtitle Properties、Attachment Manager、Style Editor、非模态 Style Manager 与样式库 TXT 导入（`TOOL-01`）。
   - Find & Replace 及按行聚合的非模态替换报告对话框（`TOOL-02`）、Select Lines（`TOOL-03`）、Translation Assistant、Styling Assistant、独立 Spell Checker（`TOOL-04`）、Resample Resolution、Shift Times、Timing Post-Processor（`TOOL-05`）、Kanji Karaoke Timing Copier（`TOOL-06`）。
   - 字体检查、字体便携性/变体审计与安全规范化前端（`TOOL-07`）、Font Collector 目录复制前端（`TOOL-08`）、**非模态文件监听式聚合字体使用清单（`TOOL-09` `tool/font_usage_inventory`）**。
   - Lua Automation Manager、全局/本地脚本加载、动态宏命令、参数表单与历史提交（`LUA-01`）、外部 DAP Live Debug 监听与鉴权配置（`LUA-02`）、Export 对话框与 EBU STL 导出选项（`EXPORT-01`）、**Export 表单参数写入 ASS `[Aegisub Project Garbage]` 并在重开工程时恢复重建（`LUA-05` P1+W1，`a83fcaa92`）**。
5. **音视频、合成呈现与基础视觉工具（`MEDIA-01` ~ `PRESENT-01`）**
   - 音视频异步打开、轨道/Provider 选择、Dummy Video、Video Details（`MEDIA-01`）、时间码/关键帧读写与 MRU（`MEDIA-02`）、手动与自动 SceneChange 关键帧扫描（`MEDIA-03`）。
   - 全套音频播放范围路由、滚动/居中/缩放/自动提交/Medusa（`AUDIO-01`, `AUDIO-02`）、单声道波形与可选 Skia 多声道/频谱视图（`AUDIO-03`）、**Shift+滚轮垂直振幅缩放（`AUDIO-04`）**、选中字幕区间导出 WAV 音频片段（`AUDIO-05`）。
   - 音画同步播放/行播放/帧步进/Jump To/快进快退（`VIDEO-01`）、关键帧/行边界跳转与双向 `video/focus_seek`（`VIDEO-03`）、选中行自动 Seek 与字幕 Provider 循环切换（`VIDEO-04`）、副字幕条展示（含独立窗口生命周期）与当前时间关键帧高亮提示（`VIDEO-05`）、视频停靠/分离/缩放/宽高比别名路由/画面平移（`VIDEO-06`）、画面/原始帧截图、剪贴板复制、坐标拾取与取色放大镜（`VIDEO-07`）。
   - Visual Tools 基础三项：`None`、`Drag`（位置/移动子工具）与矩形 `Clip` 的预览/提交/历史生命周期（`VIS-01`），以及单父窗口 D3D11/DXGI 共享纹理合成 OpenGL/libplacebo 视频呈现（`PRESENT-01`）。

---

## 三、 明确推后（Deferred）与挂起（Shelved）的边界清单

为保持工程聚焦，以下项目已由用户或架构边界明确列为**推后（Deferred）或搁置（Shelved）**，**不纳入近期开发批次，也不通过修改 vendor 或半成品 UI 强行绕过**：

| 编号 / 专题 | 功能项 | 当前决定与边界说明 | 参考文档 |
| :--- | :--- | :--- | :--- |
| **`UI-08` / `PREF-07`** | **自动更新检查器（Update Checker）** | **用户明确推后（2026-10-26）**。`app/updates` 与启动自动检查预览保持只读/未接入；待后续明确可信更新源、版本比较契约、HTTPS 传输边界与用户授权策略后再启动。 | [更新检查器决策材料](gacui-update-checker-decision.md) |
| **`LUA-04`** | **Plugin Bridge / .NET 插件桥接** | **用户明确推后（2026-10-26）**。底层无宿主 ABI/loader 已存在，但 Gac 宏绑定、文档适配器与声明式 UI 暂不立项，不单删 CMake 守卫。 | [Plugin Bridge 调查](investigations/gac-2026-10-26-baseline-9a7c4b4/D-lua04-plugin-bridge.md) |
| **`EDIT-13` (`GAC-EDITOR-MARKER-001`)** | **当前行特殊字符标记与错误提示** | **用户明确搁置（2026-10-25，不改上游 SDK）**。stock GacUI 按 shaping cluster 提供 caret 几何，无法在原文无损前提下为密集零宽序列提供独立可命中且不遮挡正文的标记。 | [技术限制](../.github/Memories/open-issues.md)、[SDK 已知问题](gacui-sdk-known-issues.md) |
| **`EDIT-14`** | **正文选中文本拖放（Text Drag-and-Drop）与自动补全** | **Stock-only 阻塞 / 推后**。鼠标拖拽选区已存在；但同正文选中文本移动/复制预览缺少 stock capture-loss / cancel 公开通知契约。未作平台专属或 SDK 扩展决定前不开发半成品 DnD。 | [文本拖放调查](investigations/gac-2026-10-26-baseline-9a7c4b4/B-edit14-text-drag.md) |
| **`VIS-02` / `PREF-05`** | **高级视觉工具与几何链接** | **推后**。包括 RotateXY/Z、Scale、Vector Clip、Measure、Perspective、Motion Track UI、Static Shear、Geometry Linking、Perspective Best Fit 及 Visual Tools 页 15 项配置。 | [视觉工具范围](gacui-visual-tools.md) |
| **`AUDIO-06` / `TOOL-10`** | **交互式音频卡拉 OK 切分与 ASSDraw** | **推后**。工具栏与工作区保留禁用占位，不将 Kanji Karaoke Copier 冒充为完整音节切分器。 | [工作流验收范围](gacui-workflow-acceptance.md) |
| **`TOOL-08` 子项** | **Font Collector ZIP 归档输出** | **推后**。目录复制与检查模式已可用，ZIP 打包保持延后。 | [字体收集器](gacui-font-collector.md) |
| **`EDIT-13` / `PREF-04` 子项** | **正文内联颜色色块（Color Swatches）点击编辑** | **推后**。需独立设计呈现与点击编辑策略，当前不立项。 | [编辑器颜色](gacui-editor-colors.md) |

---

## 四、 接下来推进方向与阶段规划

在核心日常工作流已成型、且上述推后项明确排除的前提下，接下来的推进方向按**“一、已交付能力的收尾与边界加固 → 二、需前置决策的独立架构特性 → 三、组合/环境验收与最终替换 wx 门控”**分三步走：

```mermaid
flowchart TD
    subgraph P1["第一阶段：现有能力收尾与轻量边界闭合"]
        A1["LUA-05 副本/Recovery 恢复链验证与 dirty 策略确认"]
        A2["VIDEO-02 播放中中键 Seek 语义对齐评估与保留缺陷核销"]
        A3["AegisubGac CLI 子命令入口对齐与 Color Alpha 契约拍板"]
    end

    subgraph P2["第二阶段：需前置架构/产品决策的中型特性（按需择一立项）"]
        B1["UI-10 多窗口/多文档生命周期 (app/new_window)"]
        B2["LUA-03 内置 Lua Workspace 源码编辑与 LuaLS 生命周期"]
    end

    subgraph P3["第三阶段：全量验收、跨平台与 wx 退役 (Release Gates)"]
        C1["ACCEPT-01~04 配对工作流 / 真实 IME 与剪贴板 / 多 DPI 与 GPU / 物理音画同步"]
        C2["PLATFORM-02 Linux/Wayland 与 macOS/Cocoa 宿主移植"]
        C3["RELEASE-01~03 无障碍 / 独立安装包部署 / 性能对标与切换默认宿主"]
    end

    P1 --> P2 --> P3
```

### 第一阶段：现有能力收尾与轻量边界闭合（近期优先）

无需改动上游 SDK 或引入庞大新子系统，聚焦于打磨已合入主线功能的未覆盖边界：

1. **`LUA-05` 导出参数持久化的剩余路径闭环**
   - **现状**：普通 ASS 保存→关闭→同 Profile 重开→重建 Export 表单并重执行的真实入口（Focused A 与 M2）已验收通过。
   - **推进内容**：补齐**自动保存副本 / Recovery 恢复路径（`FILE-04`）**下的 `automation_settings` 元数据保留验证；同时由产品层面确认“仅修改并接受 Export 参数（未改字幕行）”是否需要触发文档 `IsModified()` dirty 标记或保持当前行为。
2. **音视频交互细节对齐与历史挂起缺陷核销**
   - **`VIDEO-02` 波形中键 Seek 语义对比**：对照 exp 先前修复的连续音频播放中 Seek 行为（`5d7e482e3`、`6bda38bd4`），评估是否调整 [`PlaybackController`](../src/ui/gacui/playback_controller.cpp) 在播放态下 Seek 时重启 Begin/Stop 门控的策略。
   - **`GAC-VIDEO-001` / `GAC-VIDEO-002` 原始报告场景复核**：在具备明确输入/请求/接受/实际绘制帧身份记录的前提下，对早期挂起的两项视频交互报告执行受控验证与销项。
   - **`VIS-01` 十字准星路由（`video/tool/cross`）**：核对 `None` 模式与 wx `video/tool/cross` 的命令别名及坐标辅助线显示差异，完成轻量收口。
3. **配置契约与入口对齐**
   - **Color Option Alpha 契约拍板**：针对 [`open-issues.md`](../.github/Memories/open-issues.md) 中 `Options::Flush` 仅序列化 RGB 的问题，明确产品是否承诺配置持久化保留 Alpha；若确定为 RGB-only 则转为正式格式契约并关闭该遗留项，若需保留则另开兼容序列化修复。
   - **`AegisubGac` 命令行入口对齐**：评估是否让 `AegisubGac` 接入与主程序一致的 `fontcollector` / 字体使用清单 CLI 子命令分发，消除双入口 CLI 差异。

### 第二阶段：需前置架构/产品决策的中型特性（按需单独立项）

以下两项是除推后项外仅剩的“未实现（Missing）”完整功能块，必须在完成前置设计决策后，以独立 worktree 专项推进：

1. **`UI-10` 多文档窗口 / `app/new_window`（需先拍板生命周期策略）**
   - **前置决策**（详见 [`docs/gacui-new-window-decision.md`](gacui-new-window-decision.md)）：
     - 确认采用**同进程独立工作区（推荐，对齐 wx `NewProjectContext`）**而非多进程启动；
     - 解决 Windows 下 `GuiApplication::Run(firstWindow)` 绑定首个主窗口 `HWND`、关闭首窗口即触发 `WM_QUIT` 的框架边界，设计应用级消息泵与窗口集合拥有者；
     - 明确单窗口 `Close` 与全局 `Exit` 的取消策略（顺序关闭 vs 预检）、最后活动窗口几何/最大化写回策略。
2. **`LUA-03` 内置 Lua Workspace 源码编辑与 LuaLS 集成（需先定义文档/进程所有权）**
   - **现状**：共享 `LuaLanguageServer` / `LuaLanguageServerProcess` 与 `LuaWorkspaceDocument` 已在核心中存在，但 GacUI 尚无源码编辑器窗口消费者，Preferences 中 5 项 Lua Workspace/LuaLS 选项保持只读（见 [`docs/gacui-service-preferences.md`](gacui-service-preferences.md#lua-workspace-not-implemented)）。
   - **推进路径**：若决定在 GacUI 提供内置脚本工作区，需先定义源码文档生命周期、dirty/关闭守卫、编辑器字体/换行绑定，以及 LuaLS 进程的启动/重连/错误呈现与随宿主退出的确定性回收，再解锁 `preview183..187` 首选项控件。

### 第三阶段：全量组合验收、跨平台与替换 wxWidgets 门控（Release Gates）

在功能范围冻结后，转向面向默认宿主切换与 wx 退役的系统级工程任务：

1. **环境与真实外设验收矩阵（`ACCEPT-01` ~ `ACCEPT-04`）**
   - **`ACCEPT-01` 配对工作流对标**：在相同代表性输入下对比 wx 与 GacUI 的完整编辑+媒体工作流、面板比例与键盘焦点流转；
   - **`ACCEPT-02` 原生输入法与跨进程剪贴板**：验证真实 OS IME（中文/日文等候选窗跟随、组合文本提交）、真实跨应用剪贴板传输及非美式/OEM/Dead-key 键盘布局；
   - **`ACCEPT-03` 显示与图形环境矩阵**：覆盖多显示器跨屏移動、动态 DPI 切换、集成/混合显卡、RDP/虚拟机环境及显卡设备重置恢复；
   - **`ACCEPT-04` 物理音频输出与长时音画同步**：在实际音频硬件上验证长时播放漂移、Seek 响应延迟与可感知的视听同步。
2. **跨平台 GacUI 宿主实现（`PLATFORM-02`）**
   - 移除 [`cmake/Gacui.cmake`](../cmake/Gacui.cmake) 的 Windows/MSVC 专属限制，接入 Linux/Wayland 与 macOS/Cocoa 的 GacUI 平台后端及对应的 OpenGL/libplacebo/Skia 合成表面。
3. **无障碍、发行打包与默认宿主切换（`RELEASE-01` ~ `RELEASE-03`）**
   - **`RELEASE-01`**：全应用 UIA 角色/名称/焦点/选区暴露、高对比度主题与全语种/RTL 布局检验；
   - **`RELEASE-02`**：构建独立的 GacUI 安装包/便携包部署流水线（含运行时 DLL、语言包、字典、许可证文件）；
   - **`RELEASE-03`**：完成同等工作流下的耗时与内存基准对标，将 `AEGISUB_BUILD_GACUI_HOST` 设为默认开启，最终移除 wxWidgets 宿主代码与依赖。

---

## 五、 执行与工程纪律约束（持续适用）

后续每一批次推进均严格遵循仓库 [`AGENTS.md`](../AGENTS.md) 与台账纪律：

- **exp-first vs Gac-owning 边界**：已证实的共享核心既有缺陷先在 `exp` 独立修复并提交，再合入 Gac；Gac 自身 UI/绑定/集成问题在其拥有层解决，不将新功能倒灌进 `exp`。
- **单一真值与布局规范**：优先使用 XML 与 EazyLayout 表达布局，定位意图由实际拥有职责的宿主节点承担；异步任务使用独立快照，发布结果时核对 generation / revision / 行身份与实际 drawn frame 身份。
- **有界验收与证据绑定**：每次实施先明确获准的构建/测试/GUI 运行预算与不可重置的场景总截止时间，区分“已修复、指定场景未复现、根因未知、未覆盖环境”，保留原始失败材料，不以配置落盘或单模块通过代替跨生命周期组合验收。
