# Aegisub Architectural Design Guidelines

本文档是本仓库的顶层架构规范，定义模块依赖与所有权边界、核心不变量、外部兼容范围与子系统退役门禁。文档职责分工如下：

- **[DESIGN.md](DESIGN.md)**：架构决策、所有权与并发不变量、外部兼容契约及子系统生命周期（唯一架构决策来源）。
- **[AGENTS.md](AGENTS.md)**：开发工作流、CMake 构建与测试命令、格式化、静态分析与规范入口。
- **[.agents/skills/deslopify/SKILL.md](.agents/skills/deslopify/SKILL.md)**：基于本文档发现、核验、报告并按勾选实施简化提案的方法。
- **`.github/Memories/*.md`**：特定模块易被破坏的行为契约与历史边界背景。
- **`docs/`**：公开 API 规范、专项技术设计与可复现的性能测量基线。

## 1. 定位与平台矩阵

- **Windows 一等公民**：Windows 10 (1903/2004+) / Windows 11 x64 是主开发、实测与性能验收平台，优先采用现代 Windows 原生能力以压低延迟、减少第三方依赖并提升桌面体验，同时保留**绿色便携版（Portable ZIP）**部署能力，不强绑 MSIX-only API。
- **Core 保持跨平台可移植**：`libaegisub` 与 `aegisub_core` 保持标准 C++20 可移植性，平台差异收口在薄抽象接口后端，不将 Win32/WinRT 或任何 UI 框架类型泄漏进核心数据结构。
- **诚实的验证边界**：非 Windows 平台仅维持代码层可移植与接口边界清晰，不假定未经实测的平台行为已通过验收。

## 2. 依赖拓扑与模块分界

系统存在 GUI、CLI 与外部 SDK 多个并列消费入口，按有向无环依赖关系组织，核心层绝不反向依赖宿主：

```mermaid
flowchart TD
    UI["Detachable UI Shell<br/>Aegisub (wx) / Future Host"]
    CLI["In-Exe CLI Subcommands<br/>(fontcollector, etc.)"]
    Native["Native Hot-Path Surfaces<br/>Video / Visual Tools / Audio / Grid"]
    SDK["Public C ABI / SDK<br/>aegisub_core_c_api / aegisub_fontcollector"]
    Aux["Lightweight Modules & Smokes<br/>aegisub_discord_presence / tools"]
    Core["aegisub_core<br/>Domain Core"]
    Foundation["libaegisub<br/>Foundation"]
    Platform["Platform Backends<br/>Win32 / DirectX / OS Services"]

    UI --> Native
    UI --> Core
    CLI --> Core
    CLI -.static facade.-> SDK
    Native --> Core
    SDK --> Core
    Core --> Foundation
    Aux --> Foundation
    Native --> Platform
    Core --> Platform
    Foundation --> Platform
```

| 模块边界 / Target | 职责与真值所有权 | 边界约束 |
| :--- | :--- | :--- |
| **Foundation** (`libaegisub`, `agi::*`) | 跨平台基础原语（文件系统与原子 I/O、编码转换、JSON/配置、日志、动态库加载、调度与信号），供 `aegisub_core` 及轻量模块/smoke 独立链接 | **现状与目标分离**：现存领域代码（`ass/dialogue_parser`、`ass/drawing*`、`ass/time`、`audio/provider*`、`lua/*`）作为历史布局保留；**新增领域能力一律进入 `aegisub_core`**，仅当迁移能消除真实依赖、重复实现或所有权缺陷时才调整存量归属 |
| **Domain Core** (`aegisub_core`) | 唯一无 UI 业务核心：ASS 文档模型与全格式读写、编辑/选区/撤销/折叠算子、视觉与运动跟踪几何求解、音视频与字幕 Provider、LuaJIT 自动化/DAP/LuaLS、字体目录与审计 | 禁止链接任何 UI 框架或引入 UI/WinRT ABI 类型；新增模块按子目录归类，不再向 `src/` 根目录平铺堆砌 |
| **Public C ABI / SDK** (`aegisub_core_c_api`、`aegisub_fontcollector`) | 对外稳定 C ABI 门面与共享/静态 SDK 产物（主程序/内置 CLI 仅链接静态门面如 `aegisub_fontcollector_api`，不运行时依赖共享 SDK DLL） | 禁止跨 C ABI 暴露 C++ STL/异常或 UI 句柄；不因 GUI 展示分类改动既有 CLI/JSON schema 契约 |
| **Native Hot-Path Surfaces** | 视频、Visual Tools、音频波形/频谱、虚拟化字幕 Grid 等高频渲染与交互表面 | 直接消费核心快照与原生渲染表面句柄；禁止反向持有文档写所有权或退化为通用控件树逐格绑定 |
| **Detachable UI Shell** (`Aegisub`) | 窗口生命周期、菜单/工具栏/快捷键路由、工具对话框、正文编辑框绑定与系统服务桥接 | 同进程直接调用 `aegisub_core`（无需绕行 C ABI）；禁止复制核心业务规则，禁止长期并行维护双主线宿主 |

> **双核心编译目标保留原则**：`libaegisub` 与 `aegisub_core` 均在 [cmake/AegisubCoreCAPIConfig.cmake.in](cmake/AegisubCoreCAPIConfig.cmake.in) 的 `Static` 组件中导出且链接依赖重量差异显著，保持双目标，不为形式整齐做搬家式合并。

### Core 与 UI 的同进程解耦边界

- **同进程库级解耦，不做双进程 Core/UI 拆分**：帧精确视频呈现、低延迟波形滚动、Visual Tools 拖拽和万行 Grid 翻页要求零 IPC 序列化税。进程外隔离仅用于高崩溃风险或天然异步的外围工具（LuaLS/DAP、独立 CLI、外部进程插件）。
- **版本化投影 + 原生表面契约**：沿 [src/presentation/presentation_contract.h](src/presentation/presentation_contract.h) 演进，表格与命令状态通过视口窗口与增量 Diff 同步，重度媒体画布通过原生纹理/窗口表面句柄直接合成。
- **视觉工具交互**按[侧栏、底部工具条与非模态检查器约定](.github/Memories/visual-tool-ui.md)选择控件位置和窗口归属。

### ASS 语言核心与消费者

- **按语义决策归属代码**。先问同一输入、目标和操作下，谁最终判断这条规则。原文结构归无损语法树，目标消费与事件输入归绑定，继承、复位、时间、来源与影响归求值。编辑器、Lua、字体、几何和导出优先查询这些事实，缺少业务视图时增加窄投影。求解器容差、物理字体请求、交互和文件发布留在各自消费者。保留兼容路径的理由与替换条件见[消费者职责](docs/ass-language.md#consumer-responsibilities)。
- **区分原文、序列化输入、目标实际消费和可写范围**。源码坐标属于生成它的快照。按目标和输入路径解释事件，兼容读取保留严格语法诊断。按字段与时间传播真实依赖，保留已证明且后续输入无法推翻的事实。离线查询独立于播放 Provider 和 UI。语言核心提供布局输入及风险，实际塑形、回退、碰撞和像素由渲染器决定。
- **识别、求值、授权和发布分别判断**。新识别的形式默认不增加编辑权限。每项操作明确允许变化的范围、恢复方式和拒绝条件。默认双端保护下，候选按各目标重新解释，分别与该目标的原稿比较。保留目标、字段及可用的差异证据。宿主在发布前复核文档、快照、选区和授权，负责原子提交与撤销。优化导出只处理独立副本。
- **按实际依赖复用**。正文相同只说明有机会复用原文结构。事件输入、样式及其完整性、目标或时间变化时，重新判断受影响的结果。高频交互只取当前所需事实，确认时完成保护检查。先区分遍历、分配与对象存活成本，再决定是否引入缓存或增量索引。避免用统一 Session 混合第 6 节的四类状态。

#### 新增能力与替换旧路径的判断

1. **先明确问题与保证范围**。区分读源码、解释某个时刻、判断整个区间、生成候选和正式发布。相同数值可能来自不同继承链，命令存在本身也可能影响整行。局部修改需明确保护后续文字、未选事件、共享引用和时间依赖的方式。无法证明时保留原稿，返回具体原因。
2. **选择最小的实现位置**。已有事实足够时直接消费，缺少展示数据时增加只读投影，多处缺少同一条解释规则时修复其所有者。只有当输入、目标、问题和保证都一致时才合并最终决策。相同遍历的性能成本与两套规则分叉的正确性风险分别处理。独立业务状态不进入通用求值器，新增抽象应能指出消除的实际重复或隔离的依赖。
3. **用可区分的行为决定替换**。同一组输入对照新旧路径，覆盖正常结果、恢复、拒绝和失效。明确解释允许变化的结果，再删除已退出的旧判断。读取范围更宽、保护范围更大或承担独立事务的兼容路径，先证明相应保证都有接替者。
4. **限定证据的结论**。区分模型推导、宿主事务和指定版本实帧。点采样不能证明区间等价，分类完成不能消除未知，画面一致不能授予写权限。反例应只改变要验证的因素，并核对失败原因。样例、版本及未验证范围随验收记录维护。

日常改动先查[ASS 开发决策与回归样例](.github/Memories/ass-language-decisions.md)。具体判断和反例见[渲染器边界](.github/Memories/ass-renderer-boundaries.md)与[编辑边界](.github/Memories/subtitle-editing-boundaries.md)。公开能力以[语言合同](docs/ass-language.md)为准。

### 排版几何与视觉测量

- **几何求解只依赖操作所需的输入。** 路径求交、锚点贴合和等弧长分布使用脚本坐标。只有自然字距、可见边界或基线等目标才引入字体测量。画布缩放、DPI 和屏幕坐标转换归交互层。
- **生成的 ASS 参数独立于当前预览渲染器。** 固定文档、视频、字体资源、测量基准和操作选项后，切换播放 Provider 不应改变写入结果。Lua、视频检查器、路径与样式工具通过 `aegisub_core` 的 `AssMeasurementService` 显式选择测量后端。样式和字形工具默认 libass，路径与检查器使用 Kasane。后端缺失时保留未测量字段，不自动切换。新增 libass 公共测量操作须加入双后端契约测试。区分有效 ASS 属性、实际渲染观测和估计值。测量能力缺失时说明原因，保留无法确定的属性。跨渲染器标定与验收分别记录各目标的误差。

### 跨平台辅助能力的技术选型

- **优先复用现有跨平台实现**。文件枚举、路径处理、原子保存和 Provider 缓存维护等已有成熟抽象的能力，沿用 C++20、`agi::fs`、`agi::Path` 和 `agi::io`。仅为改用 C# 或复用已有运行时，不增加跨语言边界。
- **按可消除的维护工作评估 NativeAOT**。对目录监听等需要分别维护平台后端的非实时辅助能力，先确认 .NET 标准库能覆盖所需的平台行为，列出验收后可删除的后端、重复规则或依赖，再与新增的 ABI、资源生命周期、跨平台验证和发布成本比较。只有整体维护成本下降时才引入。
- **按实际消费者划分依赖**。宿主按需装配辅助服务，明确资源所有权和关闭顺序。不得通过宿主服务给无头核心、CLI 或公开 SDK 引入隐式运行时依赖。GUI 在启用远程 Lua 调试时注入同包 `Aegisub.Runtime` 的 DAP 回环传输，Core 保留令牌校验、会话和协议处理。仅 GUI 字体打包与显式 `fontcollector collect --zip` 按需使用同包 `Aegisub.Runtime` 的独立 ZIP 入口。C++ 负责去重、取消与原子发布，托管端顺序写条目。以此移除 wx ZIP 写入器，避免另引入 minizip。宿主维护私有版本协商、句柄生命周期、各 RID 的发布与回归，不可用时明确失败。

## 3. 子系统生命周期与退役门禁

| 状态 | 子系统 / 模块 | 架构要求与准入/退役条件 |
| :--- | :--- | :--- |
| **正式保留** | `LsmasNative` + `FFMS2` | 双视频/音频帧精确解码 Provider 均保留，保障多容器与片源兼容性 |
| **正式保留** | `libass` + `CSRI` | 主字幕渲染引擎与外部兼容字幕渲染插件接口均保留 |
| **正式保留** | `LuaJIT` + DAP + LuaLS | 唯一内置自动化脚本引擎与外部调试/语言服务协议 |
| **正式保留** | `Motion Track`、`SceneChange` (NativeAOT)、`Discord Rich Presence` | 保持清晰的模块边界与可选构建隔离，不侵入核心文档热路径 |
| **正式保留** | [GUI 目录监听](.github/Memories/file-watcher-boundaries.md)（.NET 11 NativeAOT） | GUI 在首次订阅时协商监听接口。Linux x64 `linux-vcpkg`、`linux-xclang` Release 和 Windows x64 `/MT` 的 `static-aot-x64` 静态链接 NativeAOT，其他配置默认按需加载随包库。C++ 保留订阅生命周期、主线程投递和业务策略。核心、无头命令及公开 SDK 不启动目录监听。选型和验证范围见[验收记录](docs/directory-watch-recovery.md) |
| **正式保留** | `aegisub_core_c_api`、`aegisub_fontcollector` | 稳定对外 SDK 与 CLI 契约，变更须维持 ABI、返回码与 JSON schema 兼容 |
| **默认关闭，保留可选实现** | `Skia Audio Display`（`src/skia/audio/`） | Windows 预设默认使用 wx 音频显示，不请求 vcpkg 的 `skia` 功能。其他平台可按需启用 Skia。待各平台替代路径通过下方四项验收后再移除。 |
| **已退役** | Skia 字幕 Grid | 经维护者明确要求移除。各平台默认使用 wx，Windows 可选 DirectWrite CPU 渲染，失败时仅当前窗口回退到 wx。[原生 Grid 对比](docs/subtitle-grid-editor-performance.md#windows-native-grid-trial-on-2026-12-21) 仍有像素、延迟和跨 DPI 验证缺口 |
| **已退役** | 内置 Lua Drawing 和 `shape` 兼容层 | 由维护者批准移除，脚本改用外部模块。宿主保留 ASS 解析、变换、序列化与边界计算。[脚本迁移说明](docs/drawing-lua-api.md) |
| **已从源码移除** | 两个 DirectSound 播放器以及独立的 ALSA、PulseAudio、CoreAudio、OpenAL、PortAudio、OSS 播放器 | 按维护者决定退役，保留旧配置迁移。原生 Linux、macOS 和物理设备仍需补验。[设备验证与配置迁移](docs/audio-known-issues.md#output-backend-validation) |
| **已从源码移除** | CoreCLR Plugin Bridge 及共用宿主的原生插件 | 专项批准包括随包 DependencyControl、Lua 服务与隐式字段回退。旧事务不重放、不清理。[升级与恢复说明](docs/plugin-bridge-retirement.md) |
| **已从源码移除** | AviSynth 音视频 Provider | 拒绝执行 `.avs`，保留 ASS 中的脚本引用、旧偏好回退和 SDK 注册契约。普通媒体继续使用 FFMS2 与 LsmasNative。[升级与验收记录](docs/avisynth-retirement.md) |
| **停止维护 / 直接清理** | Skia visual tools | Skia visual tools 停止维护，确认残余无调用后删除 |

### Skia 音频显示的移除条件

默认关闭后仍保留可选构建和测试。最终移除前，替代路径须同时满足以下条件。
1. **功能与交互等价**：波形、频谱、时间轴、音节标签与标记线显示正确，多 DPI 缩放、命中测试、选区、焦点与滚动交互一致。
2. **同机配对延迟不回退**：使用音频播放和滚动配对基准，在同机同配置下对比 P50/P95 帧时间与输入到呈现延迟。
3. **资源与稳定性健全**：CPU/GPU 内存占用受控，窗口缩放、销毁与显卡设备丢失/重建生命周期无泄漏或崩溃。
4. **跨平台实现成本可控**：非 Windows 平台的保底渲染方案清晰且不引入失控的新重型依赖。

## 4. Windows 技术路线：已确定决策 vs 待验证候选

- **已确定的架构决策**：
  - Windows 一等公民，Core 维持标准 C++20 可移植；
  - 同进程 Core/UI 解耦，UI 宿主可替换；
  - 保持 Portable ZIP 绿色分发；
  - Windows 播放线程从 System32 按需加载系统 XAudio2 2.9，打开失败时回退到 miniaudio。其他平台统一使用 miniaudio；
  - 视频默认使用 OpenGL，保留 Windows 的 GL 到 DXGI 呈现。选择 `libplacebo` 时 Windows 默认使用原生 D3D11，其他平台使用 OpenGL，详见[视频渲染后端](docs/video-renderer-d3d11.md)；
  - 保留帧精确媒体解码管线（绝不以 WinRT `MediaPlayer` / Media Foundation 取代帧精确解码，也不在核心文档与高频循环中使用 WinRT ABI 对象或 `hstring` 转换）。
- **待实验验证的技术候选**（仅代表探索方向，未立项实测前不得视为既定改写任务）：
  - `D3D11VA` 硬解与 `libplacebo` D3D11 后端零拷贝直连；
  - `DirectComposition` 独立交换链合成呈现；
  - `Direct2D 1.1 + DirectWrite (dwrite_3.h)` 共享 D3D11 设备替代 Skia Audio Display；
  - 利用 Windows 10 内置系统 `icu.dll` 与 UTF-8 manifest 缩减随包编码/本地化依赖；
  - 薄层 `C++/WinRT` 与现代 COM 服务集成（显示器 HDR/色域感知、系统主题/高对比度、离线图形字幕 OCR、SMTC）。

## 5. 所有权、生命周期、RAII 与并发契约（C++ Core Guidelines）

- **值优先与最小所有权层级**：生命周期与宿主一致时优先使用**值成员**；需动态或多态所有权时优先**独占所有权（`std::unique_ptr`）**；仅在确有多个独立生命周期的共同所有者时才使用 `std::shared_ptr`（禁止为逃避生命周期分析而泛用 `shared_ptr`）。
- **显式区分拥有与借用**：裸指针（`T*`）、引用（`T&`）及视图（`std::string_view`、`std::span`）默认表达**非拥有借用**，接口或模块契约须明确谁负责销毁、谁保证被借用对象在访问期间存活。
- **按资源归属区分异步与订阅退场**：异步任务、回调和事件订阅必须明确所有权、取消、解除及销毁顺序：
  - **访问宿主或借用原生缓冲的操作**（如借用跨语言回调接收端的[目录监听](.github/Memories/file-watcher-boundaries.md)）必须在被借用资源销毁前撤销监听、取消并完成 drain/join；
  - **拥有独立资源的后台任务**允许晚于宿主结束，但必须先撤销发布门控与取消旧请求，确保失效结果无法发布、已销毁对象不可访问（避免在 UI 线程盲目阻塞 join 引发卡顿或死锁）。
- **不为管理生命周期使用继承，继承严守 LSP**：生命周期由组合与 RAII 表达；多态继承必须满足里氏替换原则（LSP），子类型不得加强前置条件、削弱后置条件或破坏父类型不变量。
- **全路径 RAII 与异常边界区分**：内存、锁、文件及成对系统/GPU/音频句柄统一由 RAII 管理，覆盖正常返回、提前返回与异常路径，不在多个 `return`/`catch` 中重复手写清理。在 C ABI、线程入口、`noexcept` 回调/析构或脚本/插件隔离边界捕获异常并转为错误码或诊断属于合法边界转换；严禁通过无诊断空 `catch`、吞错或无意义的假恢复掩盖真实错误。
- **`crash early` 不免除 RAII**：尽早暴露不可恢复的不变量破坏不等于放弃资源管理；仅在明确立即终止整个进程且清理确无收益时，才可省略专为该终止路径额外增加的清理，绝不取消正常与异常路径的 RAII。
- **可失败收口显式执行**：需要报告失败的提交、刷新或关闭操作（原子写落盘 commit、配置 `Flush`、导出文件收尾、外部事务提交）必须显式调用并检查结果，析构仅负责 `noexcept` 回滚或底层句柄释放，绝不假定进程退出会自动恢复外部状态。
- **并发状态与同步协议**：并发代码须明确受保护的不变量、参与读写路径及同步协议；复合状态更新必须在维持不变量所需的范围内保持原子性。单个原子变量、局部互斥锁或 `shared_ptr` 均不能单独证明对象生命周期与跨线程复合状态一致性。

## 6. 状态真值、编译边界与热路径不变量

- **无 UI 编译期边界**：由 `libaegisub` / `aegisub_core` 的 CMake 目标依赖约束（禁止链接 UI 框架、禁止暴露 UI include 目录）与无 wx 预编译头 `libaegisub/lagi_pre.h` 共同构成。
- **四类独立状态真值**：不同频率与撤销语义的状态各自拥有唯一权威所有者，不混用单一事务或修订号：

| 状态域 | 权威所有者与更新/失效机制 |
| :--- | :--- |
| **文档内容** | Core 文档事务（`AssFile::Commit` / `PublishCommit`）与撤销历史 |
| **选区与活动行** | `SelectionController` 与选区/活动行变更通知（不进入文档撤销事务） |
| **UI 投影** | 对应视图投影的 `revision`（如 `BaseGrid::grid_revision`、`presentation::Revision`）与增量失效 |
| **异步请求** | 请求级 `generation`、取消令牌与对象 lifetime 门控 |

- **热路径与依赖克制**：键盘翻页、网格滚动、字幕输入和播放渲染的同步路径禁止全量重扫、冗余字体重建或锁内重型格式化/I/O；新增外部依赖前须先核查 C++20 标准库与现有底座。

## 7. 外部兼容范围与内部边界假设

- **外部兼容契约范围**：历史兼容性保护覆盖**用户数据格式（ASS/SRT/项目元数据）、公开 C ABI 与 CLI 契约、明确保留的 Provider，以及已发布的 Lua 公共 API、脚本可观察行为与有文档记录的兼容接口**。对已发布 Lua API 或公开契约做破坏性调整/裁剪须经**维护者明确批准**，并说明受影响脚本、迁移路径与替代能力。
- **内部契约与原子预检**：内部模块遵循 `.github/Memories/` 约定的线程归属与不可重入边界，不为违约路径堆叠热路径防御状态机；字体规范化、导出元数据落盘、撤销事务等具数据破坏风险的操作坚持“先完整预检、后显式原子提交”，无法证明安全时保守报告；内部过渡胶水在替代方案通过验收后即刻删除。

## 8. 文档与测试克制原则

- **活文档原则**：规范文件只记录当前有效的架构约束与边界契约；阶段性排查与验收过程记录随阶段收尾归档或清理，避免制造多套矛盾的事实来源。
- **测契约不测私货**：测试验证可观测行为、格式/ABI/Lua 契约、并发/生命周期不变量与真实回归，不为私有缓存形态、内部缓冲容量或无契约日志措辞编写脆弱白盒断言；性能结论一律以同机同配置配对实测为准。
