# Aegisub Gac 后续实施只读调查总索引

> **后续整合说明（2026-10-26）：** 以下四报告及原索引正文保留在固定调查
> baseline，描述的是当时的调查与建议，不是最新行动状态。用户已选择 A 的
> P1+W1；exp `7b2737f28` 已移植为 Gac `a83fcaa92`；NumericSpinner 已完成于
> `fd8bace5c`；调查分支已合并于 `f02592d5b`；Plugin Bridge 被用户明确延后。
> 最新排期、未运行的整合验收与下一 session 完整 prompt 见
> [当前计划](../../gacui-next-session-plan.md)。不要再执行原索引中等待政策决定或
> 等待 NumericSpinner 完成的步骤，也不要把原只读零运行收据扩写成整合后通过。

## 0. 固定身份与隔离收据

- 日期：2026-10-26（Asia/Shanghai）。本 chat 与「接入字幕数值步进箭头」是独立 session；本批使用新建的 managed worktree `gac-readonly-abcd`，分支 `agent/gac-readonly-abcd`。
- **调查 baseline 严格为 `9a7c4b4179607b57f6ab3e0120765bf868c83339`，没有偏离。** 新 worktree 从该已提交对象建立，初始状态干净，没有复制原工作区 dirty。报告中的当前应用行号均绑定此 commit；历史和 stock 版本另行标注。
- stock Gac gitlink 固定为 `1351fc7fba67c467a058023a58abff1d1f4f6a83`。新 worktree 的子模块保持未初始化；需要 stock 证据时只读现有本地 Git 对象，不 checkout、下载或修改共享 vendor。
- 原工作区状态仅作过只读观察，已经存在超出所述六项保护集的并行 dirty；没有复制、stash、reset、clean、暂存或修订其中任何文件。没有写其源码、热构建目录、GUI、profile、端口或 artifacts，也没有改写其他 session 的提交。
- 本批只新增本目录的 **四份专题报告和本索引**，不修改全局迁移台账、既有 Memory 或其他专题。文档使用仓库相对路径；没有产品实现、源码修复或依赖变更。
- **实际运行预算：setup / 构建 / 测试 / GUI / native / CDB / .NET 与插件启动 / 产品网络请求 / 下载 / 依赖安装全部为 0。** 只做源码、文档、本地 Git 历史和文档静态核对。文档 diff/路径检查不是产品测试；历史通过记录也不算本轮通过。
- 本批不自动合入原 exp-probe-gac、不 push。文档提交父节点应为上述 baseline；最终提交身份由 Git 与交付消息给出。本 worktree 保留以便复核，不归档删除仍需查阅的报告。

## 1. 阅读入口与可核验决策

| 专题 | 本批真正新增的知识 | 决策结论 |
| --- | --- | --- |
| [A · LUA-05 ASS 磁盘往返](A-lua05-ass-roundtrip.md) | wx/Gac Save/Save As/副本/恢复/Export/core facade 的真实路线及 options；不止 writer 漏 map，还包括 parser 多留一个协议空格、reader trim 与字符串尾空白的组合；原始引入为 `9c7119fdc29cf2bb306e8684d280cfe7ee78bd96` | **共享回归已定位，有限实施入口明确，但须先决定持久化/兼容政策。** 不是本轮运行复现。修复走 exp-first，不改 ASS Export 排除项目 metadata 的契约 |
| [B · EDIT-14 普通文本拖放](B-edit14-text-drag.md) | wx helper 有真实 preview/drop 消费链；stock dragging 是选区移动；公开内容坐标/子节点事件已有结构入口，不能误报缺 hit-test；完整 capture-loss/cancel 通知与退役合同才是 stock-only 停止边界 | **选区拖动已有，不重做；同正文 move/copy/preview 真缺 Gac 接入；完整 stock-only 生命周期受 SDK/宿主边界阻塞。** 不开始半成品 DnD，不提供无前置条件实施 prompt |
| [C · PREF-04 剩余消费者](C-pref04-consumers.md) | 逐 key/descriptor/真实 consumer 对照后，只推荐曲线端点下划线；共享分类、stock underline、wx syntax-off 契约已足够。Error 背景已有字符计数 consumer，不能整项称 missing | **唯一直接就绪的有限候选：普通 ASS 曲线端点下划线。** Gac owning 层实施，不需 SDK 或 exp-first；不重做已交付 syntax foreground/theme |
| [D · LUA-04 Plugin Bridge](D-lua04-plugin-bridge.md) | CMake target 绑定、真实 wx command/Context/renderer 依赖分别定位；host-neutral ABI/loader/model/store 已存在，console smoke 已是实际消费者；仅删 guard 不会发布 Gac 宏或接通文档/Undo | **先作产品切片与外部版本决定。** 仅抽 native boundary 不应重复立为新用户能力；缺固定 Adapter/SDK/代表插件时不承诺运行支持 |

每份报告均列出固定版本、相对文件/符号/行段、数据流与生命周期、既知/新增、事实/推断/历史/未运行范围、未知原因、ownership、独立 oracle 和未来有限验证建议。A 的 prompt 是有条件模板，C 有可复制的有限实施 prompt；B/D 材料或前置决定不足，明确不凑完整产品实现 prompt。

## 2. NumericSpinner 后最值得实施什么

### 第一项：普通 ASS 曲线端点下划线

推荐使用 C 报告第 6 节作为下一批入口，**先等 NumericSpinner 最终提交并 reconcile，再在新干净 worktree 实施**。

- 用户可见效果明确：现有 `Colour/Subtitle/Syntax/Underline/Drawing Endpoint` bool 控制普通正文 cubic endpoint 的下划线。共享 tokenizer 和 stock run underline 已存在；不是新 lexer、第二文本引擎或通用装饰系统。
- 最小交付：Gac syntax projection 参数、真实 option 的 scoped subscription、既有 Preferences typed/pending/capture/read/write/reset/XML 接线。syntax off 必须移除端点下划线；既有 spelling 不变。
- 正文/selected＋active、bookmark、timing draft、modified 和全局 Undo/Redo 不因样式变化而改变；专用 Restore Editor Theme Colors 仍只恢复其既有颜色集。
- 独立 literal oracle 已给出 Unicode 前缀和 UTF-8/UTF-16 半开区间，特别包含端点 X/Y 之间的空格；未来不能以被测 tokenizer 生成 expected。
- 不需要本批追加产品决定，但仍需要新的实施/运行授权与明确有限预算。本调查的零运行预算不可转借。

### 第二项：用户选择恢复持久化后，推进共享 LUA-05

它比单纯 UI 接线更涉及兼容和输出范围，但根因与历史已足够明确，不应再做一次只查 writer 的调查。建议选择 A 的 **P1+W1** 后立项：普通 ASS 项目保存 accepted Export 参数；使用既有参数编码保护所需尾空白；保留 Export/core facade 无项目输出的既有范围。

必须先在 exp 独立 worktree 修复共享 IO/parser/必要参数拥有层，先保留独立 literal 红证据，再实施；形成共享原子提交后才迁入 Gac。不能只补 writer，也不能不经决定就扩大到 arbitrary raw metadata 字节协议、宏参数自动保存或 settings-only dirty/autosave。

### B/D 不排为紧接着的产品实现

- B：先决定继续 deferred、正式 SDK 契约工作或明确 Windows-only owning adapter 范围；不以“能拖一下”替代取消/重绑/关闭合同。
- D：先指定首批真实消费者与外部固定版本；没有消费者的架构整理和“完整 Bridge”不是同一可交付切片。

## 3. 可并行与必须串行的边界

此表是未来安排建议，不是本批启动后续工作的授权。

| 工作组合 | 代码并行条件 | 必须串行的整合/验收 |
| --- | --- | --- |
| NumericSpinner ↔ C endpoint underline | 不建议在 NumericSpinner 未完成时并行改同一应用层；C 已有调查文档即可 | `src/ui/gacui/editor_window.cpp`、`tests/smoke/gacui_editor_smoke.cpp` 直接交叠。等最终提交，按功能/hunk reconcile，不能覆盖整份旧文件；资源生成与实际组合工作流另验 |
| NumericSpinner/C ↔ A 共享修复 | 用户先选政策；A 在 exp 的独立干净 worktree 修改 `ass_io_core.cpp`、`ass_parser.cpp`、必要 `auto4_lua_dialog.cpp` 与其直接测试，可与 Gac owning 层分树开发 | exp 先提交；Gac 在 NumericSpinner/C 实际基线上顺序迁入，保存/Export/重开组合验证使用同一个整合版本。不得复用他人的热构建/profile/端口 |
| B ↔ C/其他正文工作 | 当前 B 不进入实施；将来解除前置边界后才可另树 | 都涉及 `editor_window.cpp/.h`、正文交互、输入 smoke；source/revision/history/cancel 合同须整合后验收，不并发修改正在验证的版本 |
| D 共享拆分 ↔ A | 产品/外部材料决定后，原则上可独立 worktree；coreclr 与 ASS map IO 主要 ownership 不同 | `src/automation/automation_features.*` 等共享接口、CMake/test wiring 可能交会；共享提交与 Gac runtime/菜单/lifetime 接入分阶段串行，不能混两版本 runtime 证据 |
| D ↔ NumericSpinner/其他 Gac Automation | 不碰 `numeric_spinner.*`；现阶段只保留依赖图 | workspace readiness、`automation_session.*`、`workspace_window.cpp`、Gac CMake/smoke 为后续整合热点；按获选切片重查实际 diff，不能因领域名不同视为零冲突 |

所有未来运行资源必须独立拥有；代码隔离不等于 GUI、native desktop、剪贴板、profile、端口、runtime 或构建产物自动隔离。合入后验证不能借用旧 worktree 通过记录。

## 4. 哪些先在 exp，哪些由 Gac/SDK 拥有

1. **必须 exp-first：A 已确认的共享历史回归。** 引入提交与旧持久化链已定位；未来 bug commit message 应写最终根因和问题链，不把 2026 IO extraction 错当原始引入。
2. **Gac 自有：C 呈现/Preferences 接线；B 将来的正文交互 adapter。** 当前没有为 C/B 找到必须先修的共享分类/planner bug，不为满足 exp-first 把新 Gac 功能倒灌 exp。未来若真发现共享 bug 再分开处理。
3. **D 分层：** 现有共享 engine/codec/宏接口中立化宜先在 exp 保留 wx 契约，再由 Gac 接 session/菜单/全局历史。它不是本批已复现的共享 bug；不要把整批新 Bridge UI 搬进 exp。
4. **SDK/平台 owner：B capture-loss/retirement 正式合同。** 若选择 SDK 变更，应在其源拥有层完成并更新 pin，不能直接改生成 Import；Windows-only native adapter 则是另一明确平台决定，不因 audio 的私有实现存在而自动获准。

## 5. 需要用户作出的具体决定

### A：保存范围及兼容策略

- **P1（建议）恢复历史项目持久化**，或 **P2 明确 session-only**。P1 会让已接受参数开始进入普通 ASS 项目文件，可能含私人文本/路径/令牌；不能静默扩大输出范围。
- P1 下选择 **W1（建议）实际 Lua typed 参数的 whitespace-safe 既有编码**，或 **W2 任意外层 map 字节保真协议**。W2 会扩大 reader/metadata 兼容边界，不是本批建议的最小修复。
- settings-only 是否产生 dirty/提示保存/自动备份是另一项独立决定，**不包含在推荐 P1+W1 中**。当前 wx 普通 Save 的 Validate 为 `IsModified()`，Gac 的 loaded Save 不要求 dirty；不能用直接底层 Save 调用冒充两个宿主的真实 UI 路线。

### B：完整生命周期的范围

- **建议继续 stock-only deferred**，等待可验证的 capture-loss/取消/退役契约；或明确批准 **Windows-only native owning adapter**；或批准 **正式跨平台 SDK 能力变更**。三者是首批路径的互斥选择，不自动授权任何 native/SDK 运行。
- 本文建议最小产品仍只限同一个普通 ASS 正文内部 copy/move，切行即取消；若要求跨 viewer/跨行传递/外部 text payload，须另定契约，不能从 wx 一个接受入口推出全部 parity。

### D：首批贡献类型与材料

- 选择 **仅 CoreCLR 普通 Automation 宏**、**仅 Native C ABI service provider + Lua invoke** 或 **含 declarative UI 的完整 Bridge** 作为首批，不能同时称最小任务。
- 指定真实代表插件、必须支持的服务集合、外仓固定 commit 与匹配预构建 Adapter/SDK/runtime 材料。Package 安装/网络权限仍须另外明确，不能随 Bridge 选择隐含获得。
- 只建立 neutral library target 不是推荐的下一项用户能力；只有服务明确切片/两个实际消费者时才有独立工程价值。

C 不需要另选语义：wx 的 syntax-off 行为已由源码确定。token ERROR 背景不凑第二候选；默认保留已有字符计数 consumer，不借机恢复搁置 marker/error-hint。

## 6. 不应重新立项的内容

- 已有选区拖动、现有 UTF 转换与 shared text-drag planner 算法；算法存在不等于 Gac DnD 已接入。
- 已交付的 syntax foreground/theme、calltip、spelling、thesaurus、Margin Spin Step、Grid palette/CPS、计数背景、既有 timing/font/height 等消费者。readonly checkbox 数和 preview 编号均不是完成度。
- 明确搁置的 **GAC-EDITOR-MARKER-001**；不重新找 SDK 绕过、不恢复草稿、不解锁配置。swatch、karaoke、advanced visual 维持 deferred，不审计整套高级 visual tools。
- 未确立普通 ASS autocomplete 需求，不扩展到 LSP/Lua Workspace/Debug。
- 既有 host-neutral Plugin Bridge ABI/loader/console consumer，不以重新包装它宣称 Gac 已支持插件。

## 7. 主代理复核记录与未知

主代理阅读了四份实际报告，并直接复核下列关键证据，不以子代理结论代替最终判断：

| 关键判断 | 固定源码/历史复核范围 |
| --- | --- |
| A 的组合缺口/引入提交 | `src/ass_io_core.cpp::Writer::Write(ProjectProperties):109-132`；`src/ass_parser.cpp:123-125`；`src/automation/automation_features.cpp:8-20`；`src/text_file_reader.cpp:36-43` / core reader `180-190`；`src/string_codec.cpp:43-52`；`9c7119fd...` 与父 `auto4_base.cpp` 的 SetScriptInfo 链 |
| A 的真实 Save 门控 | `src/command/subtitle.cpp:430-457`、`src/ui/gacui/editor_window.cpp:2734-2735`、`SubtitleDocument::Save/SaveAs:2043-2084`。审阅中已要求 A 报告修正无条件“显式 Save 可达”的歧义 |
| B 的 stock/坐标/捕获边界 | pinned `Import/GacUI.h:19562-19822,4220-4270`、native listener 输入声明；`.cpp:18941-19079,19525-19532,4765-4797`；当前 `EditorWindow::BodyDocumentComposition/OnBodyMouseDown` 与 `audio_waveform.cpp::CaptureProc/CancelInteraction`。没有把公开 hit-test 缺命名误报 SDK 缺口 |
| B 的 preview 与提交 | wx `src/subs_edit_ctrl_stc.cpp:820-934`；Gac `EditorWindow::UpdateBody:3073-3104`；两者不能把 UI preview 与真实正文提交混为一谈 |
| C 的有限候选 | `src/subs_edit_ctrl_stc.cpp:1096-1099,1212-1227`；`src/ui/gacui/ass_syntax_style.cpp` 完整投影；`editor_window.cpp:1005-1016,1073-1116`；`libaegisub/ass/drawing.cpp:540-581`；`PreferencesOptions` 的 Apply/Flush 路线 |
| D 的构建/真实宿主边界 | `cmake/AegisubPluginBridge.cmake:81-100,140-159`、根 include/guard；`dotnet_subtitle_bridge.cpp::BuildDotNetMacroContextJson/ApplyDotNetMacroMutation`；`dotnet_automation_engine.cpp` 的 invocation registry 与 `Shutdown:1107-1167`，与报告的 command/feature registry 边界对照 |

**仍未解决的未知：** 实际运行行为、性能、真实 UI/像素/DPI/物理输入与 OS DnD；wx 外部 Scintilla 完整取消时序；wild 旧 ASS 的非 canonical metadata；未来 SDK 合同；外部 Bridge 固定版本/发行/插件要求；NumericSpinner 最终源码/提交及组合整合。它们分别需要未来运行、固定外部材料或用户决定，不能靠本轮重复字符串检索消除。

本轮没有发生产品修复尝试，也没有创建失败后重试的运行记录。结论是 **四条调查已形成可核验的实施入口或停止边界**；不是功能完成、bug 已修复、GUI 验收通过或任何 release gate 已关闭。
