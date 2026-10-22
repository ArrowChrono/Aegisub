# 共享编辑器：最小主线整合

证据归属更新（2026-10-22）：两个已完成 editor worktree 现已清理，证据已整体搬到当前主工作区 build-dir/artifacts/shared-editor/worktree-closeout 下，按 shared-editor-integration／native-editor-phase0 分 owner 保留原相对布局。本文其余历史路径仍按原 owner 解释，不属于 Git 提交；源码恢复 ref、raw ZIP、路径映射及清理结果见[证据保全记录](gacui-shared-editor-evidence-archive.md)。不要误清理该持久保全根，或直接重跑已耗尽预算的历史 runner。

## 当前结论（2026-10-22）

**合回前修正 fixture 的声明 Windows 组合为 12 passed / 0 failed / 0 NotRun，独立 1/1 已耗尽、无重试；最终审查未发现阻塞。** 最终提交 7052bef9c 已合回，以 c98647073 的恢复/拖放为父基线；合并树只追加离线构建与静态复核，不把旧候选运行结果外推为新恢复/输入组合已验收。覆盖 Tab、活动编辑器命令、菜单关闭、软换行、重绑定及生命周期连续工作流，见本次整合摘要 (`build-dir/artifacts/shared-editor/integration-fixture-followup/integration-summary.json`)。原候选的 5/1/6 与旧 1/1 (`build-dir/artifacts/shared-editor/integration/integration-summary.json`) 保持原判定。历史运行结果本身不是完整编辑器、完整 Phase 0 gate 或跨平台验收，也不替代最终整合树的新组合验收。下一批仅按[ASS 工作流差距](gacui-ass-editor-gap-plan.md)规划，本次不实施或新增 native 运行。

## 范围与来源（2026-10-22）

本批从已提交的 Gac 主线 4727bded7bac05285685266cca84202837affff5 新建干净 worktree，并按符号迁移实验能力；不是合并 scratch/native-editor-phase0 或覆盖其整份旧文件。主线已包含实验 HEAD b56552069c，二者相差 27 个后续提交，编辑器增量主要来自实验的未提交工作。

用户明确选择只整合已提交主线。原工作区未提交的 autosave recovery、其 UI、测试与文档保持原处，不作为本批前置基线；**恢复组合验收未覆盖**，本批不宣称保留了尚未合入的实现。已提交的草稿、选择导航、source generation 和 replacement/adoption 仍是本次必须保留的契约。

原附加实验 worktree 保留全部 artifacts、失败、预算锁和源码；本批不搬移或删除它们。最新实验 11/0/0（独立 1/1）、旧 6/1/4 和 5/1/5（各自 1/1 已耗尽）及更早记录均保持原判定。历史相对证据根为 build-dir/artifacts/shared-editor/phase1-active-editor-selectall-revision-followup、phase1-active-editor-menu-close-followup 和 phase1-active-editor-commands；这些目录属于原实验 worktree，不冒充新 worktree 的整合结果。

## 最小产品面

- ASS 正文使用 stock GuiDocumentViewer，配置单逻辑段落、软换行和 plain-text 粘贴。物理换行在应用替换入口复用既有 NormalizeDialogueText，Shift+Enter 插入源序列 \N；普通 Enter 保持字幕命令。元数据仍使用原单行控件。
- SubtitleDocument 继续拥有字幕源、保存检查点和全局历史；控件文档是投影，不增设竞争历史栈。保留当前草稿与 pending Unicode、选择 bookmark、独立选择导航、受控 Open/adoption 和 controller lifetime。
- 复用现有 tokenizer/palette 适配器，接口推广到 GuiDocumentViewer；语法、背景和 caret 随既有选项刷新，不制造源修订、dirty 或内容历史。
- edit/text/undo、edit/text/redo、edit/text/select/all 按实际焦点和能力路由；ASS 委派字幕 owner，其他 multiline viewer 使用 stock local history。edit/undo、edit/redo 和 subtitle/select/all 保持全局字幕语义。共享薄层没有 HWND、COM、UIA 或 Windows 坐标依赖。
- 本批不改 Preferences 预览项的启用状态；语法 option 的消费与投影不等于 Preferences 全面编辑能力。产品 XML 不带 editorTabs、editLua 或 Lua-specific page API。组合测试独占第二个 multiline viewer、临时呈现与模型寿命，不发布缺少文件/dirty/save/close 所有权的 Lua Workspace。
- 既有 GacUI pin 1351fc7fba67c467a058023a58abff1d1f4f6a83 不变；不改 vendor、不新增运行库补丁、不迁实验 stock-runtime 开关。使用主线既有 async-delay/window-extents 适配配置重新构建，历史 stock-profile PASS 不转移为本次通过。

## 验收与证据

本次实际构建为 Windows x64 RelWithDebInfo，GacUI host、wx host、WITH_TEST 和 WITH_SMOKE 均 ON，真实 GTest 1.17.0。wx host 同时启用是完整 suite 的既有前置条件；不把此配置当作 wx-free 配置或其他平台已单独验收。所有新产品 objects/libraries 均来自本 worktree，外部仅复用只读已安装依赖。

首轮整合独立授权最多一次隔离桌面启动，180 秒场景／200 秒 supervisor 总截止，不重试；禁截图、真实 IME、共享系统剪贴板和 UIA 专项，不切换工作桌面。单次启动前必须先完成必要构建、测试和离线准入。启动 reservation、原始失败、退出码和时序保留在本批 artifacts，不解除或复用任何旧锁。

首轮一次性验收入口为 tests/smoke/run-gacui-shared-editor-integration.ps1；维护性 smoke opt-in 沿用 AEGISUB_GACUI_ACTIVE_EDITOR_COMMANDS_ONLY。一次性预算运行器不注册为默认 CI，也不通过删除旧 reservation 使其可重跑。产品构建和组合验收属于新源码/配置的整合验收，不是重开 Phase 0 可行性循环。

| 检查 | 当前状态与证据 |
| --- | --- |
| 受影响 host/layout/video-surface/app/editor-smoke 构建 | 已完成 fresh link，Windows x64 RelWithDebInfo，当前主线 runtime adapters；见 实际输出清单 (`build-dir/artifacts/shared-editor/integration/final-build-inventory.json`)、配置 (`build-dir/artifacts/shared-editor/integration/final-config-flags.json`) 和 smoke 构建成功记录 (`build-dir/artifacts/shared-editor/integration/build-attempt-3.result.json`)。此前 timeout/编译失败保留 |
| 原整合候选完整 C++ suite | test-aegisub 一次完整无过滤执行 exit 0：2947 tests / 293 suites，2911 passed、36 skipped、0 failures / errors / disabled；GTest XML 时间 31.416 秒，含构建包装的监督区间 39,751.8869 ms。见 XML (`build-dir/artifacts/shared-editor/integration/cpp-tests.xml`)、摘要及跳过清单 (`build-dir/artifacts/shared-editor/integration/cpp-tests-summary.json`) 和 监督结果 (`build-dir/artifacts/shared-editor/integration/cpp-tests-result.json`)；不是空占位 |
| 精确工作流、菜单关闭、wide/narrow/restored、双 owner、重绑定和生命周期 | 修正 fixture 后独立一次 **12/0/0，通过本次声明组合**，见新结果 (`build-dir/artifacts/shared-editor/integration-fixture-followup/integration-summary.json`)。原 5/1/6 与其 1/1 保留；旧 11/0/0 不作为当前拓扑/配置证据 |
| 当前草稿、选择导航及门禁 | IntegratedAssViewerSyntaxDraftAndSelectionNavigation 在本次 12/0/0 中重新通过：palette 无历史副作用、invalid timing draft 导航门禁、取消 Open 状态保留及 Discard/选择导航；不等于所有 draft/intake 分区均已验收 |
| clang-tidy | 本次复用独立 DB 修正 include 参数传递，六个文件均完成 parse；项目要求的新增 modernize/performance 门禁为 NoNewChangedCodeModernizePerformance，新增或未归因候选为 0。全配置仍保留 4/6 完成、两个大 TU 各 90 秒超时；后两者使用仅关闭 clang-analyzer 的 subset 完成，不宣称全配置 warning-clean。见本次静态门槛摘要 (`build-dir/artifacts/shared-editor/integration/offline-fixture-tidy-followup/static-policy-summary.json`)。上轮 Partial_NotClosed (`build-dir/artifacts/shared-editor/integration/tidy-final-summary.json`) 原样保留 |
| 原未提交 autosave recovery 组合 | NotRun，用户选择不迁入此基线 |
| Linux/macOS、真实 IME/clipboard、像素呈现与物理菜单命中 | NotRun；Windows 通过不能替代 |

所有结果以实际 artifacts 和执行配置更新，不从编译成功推导运行通过。工作流时间含启动、调度、快照和 I/O，不作为纯输入/渲染 p95/p99。Lua Workspace、LSP、Debug 和新增 ASS parity 均非本批目标。

### 本批离线失败与限定修正

- configure 首次遗漏新 worktree 的 Ragbag header root；失败保留，之后补齐显式依赖根和 runtime staging，未更改产品实现或旧 cache。
- fresh build 的 25 分钟总上限真实触发：host、layout、video-surface、AegisubGac 和 gtest-run 已 link，但末尾 editor-smoke 未完成。保留 timeout 判定和 owned compiler 收口，不把部分 link 改写为整批构建通过。
- 只构建 editor-smoke 的第二次尝试因测试 API 适配遗漏失败：私有导航调用、缺 log header 和不存在的 SetBehavior。只修测试：改用公开 query/execute 和配置构造；没有公开产品 private API 或放宽业务 oracle。该失败原样保留，后续构建结果单独记录。
- 独立静态审查发现默认 EditorMultilineReverseBookmark 仍假设正文有物理多段。改为应用替换入口，精确要求单段 ASS 源、revision +1 和 UTF-16 反选 8→1；从首次 Ctrl+Z 至函数结束与主线一致，保留历史、保存与 pending/orphan Unicode 断言。该默认分支的实际 GUI 执行不因静态修正而宣称通过。
- C++ suite 监督脚本一处 Select-String 预检参数错误发生在任何进程创建前，记录为 supervisor preflight failure；修正后只执行上述一次真实 suite。XML 的路径脱敏 token 已安全序列化，未改变测试计数或失败内容。
## 首轮整合运行：5/1/6，预算关闭（保留）

原始结果 (`build-dir/artifacts/shared-editor/integration/run-911fe9fc0b2d4d39b4571f691693c4c6/result.json`) 与 产品报告 (`build-dir/artifacts/shared-editor/integration/run-911fe9fc0b2d4d39b4571f691693c4c6/editor-result.txt`) 记录 **5 passed / 1 failed / 6 NotRun**。前五项依次为 IntegratedAssViewerSyntaxDraftAndSelectionNavigation、WorkspaceMountedEditorsShareOneNativeHost、WorkspaceFocusedEditorRoutesUndoRedo、WorkspaceUnboundKeyFallsBackToFocusedLua、AssSingleParagraphReplacementNormalizesPhysicalLineBreaks。

WorkspaceEnterShiftEnterAndTabPolicy 在原冻结源码 smoke:6127 失败：body 文本等于 before_tab、domain 不 dirty、active viewer 离开 body 三项合并断言。现有状态 TSV 只有 header，failed.actual 为 null，未记录该点文本/dirty/focused target，**实际失败 conjunct 和实际 Tab target 未知**。不能把错误消息改述为已证实的文本、dirty 或焦点回归。

离线源码审计 (`build-dir/artifacts/shared-editor/integration/tab-failure-source-audit.json`) 确认新 fixture 仅隐藏 GuiBoundsComposition，与旧 GuiTabPage 控件的 SetVisible 契约不等价。固定 GacUI 的 IsTabEnabled 沿 GuiControl 父链检查，而 SetFocused 检查 composition EventuallyVisible；Tab manager 调用 void SetFocused 后便消费输入。composition-only 隐藏的 fixture viewer 可能仍 eligible、但拒绝实际迁焦。这是**已确认的 fixture 准入缺口及可解释路径，不是已证明的本次动态根因或 GacUI 新缺陷**。

native 原 HANDLE 退出码 0 在 cleanup 前观测；无 timeout/kill/cleanup error，未切换工作桌面。22 条 runtime observer 中 21 次枚举成功、1 条启动时非 pass，无 runtime dialog。native-watch 846.4428 ms、supervisor 2077.2842 ms 仅是失败部分工作流区间，不是完成基线或输入/渲染延迟。

运行绑定 smoke source A32EC421…、EXE A0C5D2E6…、runner 4A274F01…，完整标识保留于冻结计划 (`build-dir/artifacts/shared-editor/integration/experiment-plan.json`)。该轮结束时源码和候选冻结；本次离线修改前已另存匹配旧指纹的源码、EXE 和 PDB，见旧候选保留映射 (`build-dir/artifacts/shared-editor/integration/offline-fixture-tidy-followup/previous-failed-candidate.json`)。独立 **1/1 已耗尽，无重试**。未启动 generic menu、软换行、重绑定与生命周期尾段，不从前五项通过推导尾段无回归。

后续按下文完成 fixture 的控件可见性/Tab owner 和首次失败观测的离线修正，保持原精确 oracle；这不补造旧失败的实际 conjunct 或动态根因，也不改变原 5/1/6 判定。再经单独授权完成下文 12/0/0；不是解除旧锁或改写旧运行，也不转向 UIA/CDB、修改 GacUI 或扩展 Lua Workspace/LSP/Debug。
### 上轮静态检查：未收口记录（保留）

已按改动行执行 clang-format，git diff --check 无错误。clang-tidy 独立 build-tidy 配置成功且没有改主 build cache，但三文件未完整 parse；setup followup 将两个 extra include 意外拼为单参数，保留失败后停止。7 个变更行候选涉及 designated initializers、coroutine nodiscard 与 default destructor，尚未作 baseline 归因，不能称已确认 7 个新增告警，也不能称 warning-clean。此项与 GUI 1/1 是不同边界；当前没有提交或合并，后续提交前必须收口，不通过隐藏诊断或变更冻结候选来改写此次运行。
## 纯离线收口：fixture 与静态门槛（2026-10-22）

本次仅修改测试 fixture、独立观测和等价静态整理；没有启动应用、GUI smoke 或单元测试，没有创建新 native 验收预算。原 5/1/6、耗尽的 1/1、旧失败及 artifacts 均不覆盖。完整 C++ suite 的 2911 passed / 36 skipped 属于上轮候选，本次不冒称重新执行。

### 控件可见性与所有权

ASS 和 fixture-only multiline viewer 各由非 focusable 的 GuiControl host 承担互斥可见性，不再只隐藏 GuiBoundsComposition。stock IsTabEnabled 沿 control 祖先检查 Visible/Enabled；隐藏 owner 可使其后代退出 Tab eligibility，同时保留 viewer 自身 Visible，避免改变现有 owner snapshot 的精确字段。没有 SetTabPriority/SetTabEnabled 绕过。

ASS 仍是原 XML 创建的同一个 viewer。仅在 fixture 内使用公开 RemoveChild/AddChild 重挂到同一 body cell allocation；脱离旧 owner 后以 unique_ptr 接管，成功挂入新 host 后才 release。Lua viewer 与 host 同样只在成功挂载后转交给 window control tree；controller 在重挂完成后构造。产品 XML、控件 API、GacUI 和共享层均未为测试增加新页面或平台依赖。

### 失败点独立观测

WorkspaceEnterShiftEnterAndTabPolicy 在 Tab key 前、key 后、字符后分别调用 WorkspaceTabReceipt，然后执行原精确合并断言：

- workspace-tab-state.tsv：20 列，独立记录 expected/actual/model 正文、文本相等、dirty、revision/committed revision、focused composition/control、active viewer、两个 owner 的可见性及 multiline 文本。
- workspace-tab-controls.tsv：17 列，记录公共 control tree 的 path/preorder、control/parent 身份、IGuiTabAction presence/priority/available/enabled/acceptTab、control visibility/enabled、focusable 与 EventuallyVisible。
- 所有可变文本使用既有 UTF-16 hex 编码，不让实际 Tab、换行或孤立 surrogate 破坏 TSV。
- order_contract 明确为 public-control-tree-preorder-not-manager-cache；候选 inventory 不是内部缓存、排序或已尝试目标。实际焦点结果只取真实 focused composition/control/active viewer，不推算内部命中。

原正文不变、domain 不 dirty、活动 viewer 离开 ASS 的精确 oracle，以及旧工作流中段 126 个 Require 均保留；默认 smoke prefix 和 coroutine RAII destroy 不变。见最终 source-only 审计 (`build-dir/artifacts/shared-editor/integration/offline-fixture-tidy-followup/fixture-source-review-final.json`) 和定向所有权审查 (`build-dir/artifacts/shared-editor/integration/offline-fixture-tidy-followup/targeted-source-review.json`)。本次未生成新运行 TSV，不能回填旧失败点的缺失数据。

### 构建与 clang-tidy 的两个验收轴

受影响 aegisub_gacui_host 与 gacui-editor-smoke 以原 Windows x64 RelWithDebInfo/cache/runtime adapters 构建成功。fixture 修正后构建 exit 0，57,682.0604 ms；完整 parse 新揭示三项静态候选后，仅作两处 ActiveMenuClose designated initializer 和 expected_rows 精确 reserve，再构建 exit 0，36,176.9246 ms。两次均只编译/链接，没有执行测试，见首个离线构建 (`build-dir/artifacts/shared-editor/integration/offline-fixture-tidy-followup/build.result.json`)及最终构建 (`build-dir/artifacts/shared-editor/integration/offline-fixture-tidy-followup/build-static-cleanup.result.json`)。

LLVM clang-tidy 22.1.3 继续使用独立 build-tidy DB；普通 generated include 以 ProcessStartInfo.ArgumentList 逐项传递，旧双参数合成单参数的反例被拒绝。没有改主 cache、DB 或 .clang-tidy：

1. **全配置轴保留未完成**：六文件批次总 249,997.2063 ms，四文件 exit 0；editor_window 和 smoke 各 90 秒超时。没有阶段追踪证据，不能认定超时发生在 parse 后或已定位为 analyzer 耗时。见原批次 (`build-dir/artifacts/shared-editor/integration/offline-fixture-tidy-followup/tidy-run-60e41913efde4c3194f5a72c3f3dcbfd/result.json`)。
2. **完整 parse 与新增 modernize/performance 门槛**：只对两大 TU 追加 --checks=-clang-analyzer-*，保留其余原配置启用的 diagnostics/modernize/performance/readability 和原排除，分别 180 秒、共享 360 秒的唯一有界补查，均 exit 0；先保留发现的三项候选，修正后仅复查 smoke，一次 180 秒上限、实际 7,428.3392 ms、exit 0。其他五文件不重跑。见静态门槛摘要 (`build-dir/artifacts/shared-editor/integration/offline-fixture-tidy-followup/static-policy-summary.json`)。
3. 先前六项可等价整理为 designated initializers / nodiscard；非平凡 ActiveMenuTask 析构必须保留 handle.destroy()，完整 parse 后未再报告旧 equals-default 诊断。归因使用 git diff 行映射与 HEAD 源码对照，不声称执行过 HEAD clang baseline，也不以 subset 结果宣称全配置无告警。

最终源码 5FB9D1F8… 的 source-only 审计、source diff 与新二进制记录均放在独立 offline-fixture-tidy-followup。旧冻结计划/runner/结果/预算锁的六个关键记录经小范围保留核对 (`build-dir/artifacts/shared-editor/integration/offline-fixture-tidy-followup/preserved-records-after.json`)保持不变；不做全量指纹扫描。本次没有性能运行或成功工作流基线，静态/构建耗时不能充当输入或渲染延迟。

该纯离线阶段结束时，修正候选组合仍为 NotRun；下文记录后续另行授权的一次验收。全配置两大 TU 的未完成路径分析仍保留；恢复组合、Linux/macOS、真实 IME、UIA、Lua Workspace、LSP 和 Debug 均未扩大范围，没有暂存、提交或合并。

## 修正 fixture 后的独立整合验收（2026-10-22）

用户另授一次短预算，最多一次 host 启动。独立 artifacts 根为 build-dir/artifacts/shared-editor/integration-fixture-followup，独立 1/1 已耗尽；原 integration 根的 5/1/6、旧 1/1 与所有失败保持不变。冻结计划 (`build-dir/artifacts/shared-editor/integration-fixture-followup/experiment-plan.json`)绑定最终 source 5FB9D1F8…、EXE 151D3069…、新 runner 61D21A2B…；没有重新构建或改源码。artifact runner 只改变固定根一处，逆向恢复后与原 runner 逐字符一致，parser/ValidateOnly/CompileOnly 全通过且不创建 desktop。

唯一运行 run-78af267ce71b4bbb85a083ae87c8e4fb (`build-dir/artifacts/shared-editor/integration-fixture-followup/run-78af267ce71b4bbb85a083ae87c8e4fb/result.json`) 为 **12 passed / 0 failed / 0 NotRun**；精确 12 个有序 PASS 与冻结库存一致，第 13 行为 STATUS passed。native 原 HANDLE exit 0 在 cleanup 前观测，worker exit 0，无 timeout、kill 或 cleanup error。私有 desktop 未切换输入桌面，禁截图、真实 IME、共享系统剪贴板及 UIA。

| 验收边界 | 本次证据 |
| --- | --- |
| ASS viewer、语法、草稿、选择导航及原输入链 | IntegratedAssViewerSyntaxDraftAndSelectionNavigation 与后续挂载/焦点 UndoRedo/unbound key/换行归一化均重新通过；不沿用旧前五项 PASS |
| Tab / Enter / Shift+Enter | WorkspaceEnterShiftEnterAndTabPolicy 通过；三阶段 expected/actual/model 精确相等、dirty 0、revision/committed 17/14 不变；焦点由 ASS 转到 path 0.3.5.0 的可见、enabled 非 viewer 控件，char 后保持。隐藏 multiline 自身 Visible 1，但 owner Visible 0、TabEnabled 0、EventuallyVisible 0。公共 preorder 仍不冒称内部 cache 顺序 |
| 活动命令与字幕全局语义 | ActiveEditorGenericHistoryAndSelectionIsolateBothOwners、ExplicitSubtitleCommandsRemainGlobalWithLuaActive、ActiveEditorCommandQueriesAndEditMenuRespectCapabilities 均通过；12 次菜单关闭、48 个阶段，同 popup/native，queued_actual_closed 全部实际关闭 |
| 软换行 | AssSoftWrapPreservesOwnerAndOffsets 通过，6 次公共渲染请求/3 次查询；16 份记录 × 16 个 source/model/bookmark/revision/dirty/history/focus owner 字段，0 差异 |
| 重绑定与生命周期 | WorkspaceOpenRebindKeepsBothEditorHistories、WorkspaceCloseReleasesInputCallbacks 均通过；controller 退休后 multiline local Undo 精确删除末尾 P、Redo 精确恢复，ASS history 28/24/1/1/0 不变。这是 owner 状态与声明操作证据，不是 callback invocation counter |

125% 缩放下 B_outer_after_query 的实际几何如下，不把请求 narrow 760 当作实际 allocation：

| 状态 | 实际 logical client | body bounds | body client | caret rect |
| --- | --- | --- | --- | --- |
| wide | 1280 × 760 | 13,182,1267,314 | 0,0,1254,132 | 625,34,625,51 |
| narrow | 1014 × 760 | 13,213,1001,314 | 0,0,988,101 | 209,52,209,69 |
| restored | 1280 × 760 | 13,182,1267,314 | 0,0,1254,132 | 精确恢复 wide |

原始 Tab、menu、geometry 和 lifecycle receipts 保留于运行目录；只读聚合 (`build-dir/artifacts/shared-editor/integration-fixture-followup/workflow-evidence-audit.json`)及独立审查 (`build-dir/artifacts/shared-editor/integration-fixture-followup/independent-evidence-review.json`)支持上述范围。runtime observer 32 条中 31 次枚举成功、无 runtime dialog；另一次在首个 assertion 前 117.6376 ms，BOOL 0 / Win32Error 0 / callback count 0，保留而不改述为全部枚举成功。

native workflow interval **1223.9319 ms**，supervisor **2498.677 ms**；这是含 startup、调度、观测和文件 I/O 的单次完成工作流基线，不是纯编辑延迟或 p95/p99，不与旧失败部分区间作性能胜负比较。本次没有重跑完整 C++ suite，先前 2911 passed / 36 skipped 仍绑定其原候选；clang-tidy 新增 modernize/performance 门禁已闭合，全配置两大 TU 超时仍未完成。

本次关闭的是声明的 Windows 组合验收缺口：已修正已知 fixture 契约，指定 Tab 场景本次通过；旧失败具体 conjunct/动态根因仍未知，不能追认。full_editor_gate_passed/full_phase0_gate_passed 保持 false；恢复组合、其他平台、真实 IME/UIA/clipboard、像素呈现及物理菜单命中仍未覆盖。没有修改 GacUI、扩展 Lua Workspace/LSP/Debug、暂存、提交或合并，不再追加本批启动。

## 最终代码审查与原子整合（2026-10-22）

最终主线基线由 4727bded7 前进到 c98647073（包含 c12ed4319 的 autosave recovery 与 c98647073 的 native file drop）。在干净整合分支上先 fast-forward 到已提交基线，再按原候选 hunk 重放，未覆盖整份旧文件；没有冲突或手工改写产品行为。

- 产品审查：history/draft/selection/adoption 单一真值、syntax 不发 TextChanged、通用与字幕全局命令隔离、focus/option subscription lifetime、平台边界均无可定位 P1/P2。OpenAutosave/OpenPaths/RequestClose/CommandsBlocked/RefreshState/析构与最新父基线保持一致；fileUnbound2 启用、native drop 注册/销毁保留。
- 测试审查：新主线 recovery/drop 的测试函数与调用保留；canonical 1148 行、149 个 Require 与原已验收 5FB9 候选字面一致；默认 reverse-bookmark 的精确源、单段、revision、UTF-16 反选及其后 Undo/Redo/surrogate/save gate 保留。没有删除、放宽、跳过场景或用编译失败冒充行为反例。
- 最终树在原 RelWithDebInfo 配置下 build-only 完成 host、video-surface、AegisubGac、editor-smoke 四 target，exit 0、415063.791 ms、未超时；新增 committed 资源正常 codegen。仅整合 worktree 的既有 cache 按 CMake 自动重配置，未改原主工作区 cache；见 build-dir/artifacts/shared-editor/final-integration-review/build.result.json。
- 最终六 cpp 再以相同明确 subset 完整 parse，并按 c986 HEAD 源上下文区分既有诊断；不修改配置/DB，不新增 native/GUI/单元测试运行。门禁结果见 build-dir/artifacts/shared-editor/final-integration-review/static-policy-summary.json；此前全配置两大 TU 的 timeout 仍保留，不宣称全配置 warning-clean。
- 原 12/0/0 仍只绑定 4727 + 5FB9/151D 的候选，不等于 c986 + 本功能的新 recovery/drop/workspace 组合已运行。接受版本的源码/EXE/PDB 在重建前另存并匹配指纹，映射见 build-dir/artifacts/shared-editor/final-integration-review/accepted-candidate-preservation.json；没有重置原预算或再启动。
- 按单个功能提交纳入主线，提交只含共享编辑器实现、必需 CMake/XML、smoke 与路线文档；主工作区的未提交 project-input/secondary-view/恢复相关增量不纳入该提交。合回采用 fast-forward，只临时保护七个重叠 tracked 路径并恢复原 dirty patch；其他 tracked/untracked 工作不动，保护与合回记录保留在 final-integration-review。
- 原失败、预算、artifacts 和两个证据 worktree 均保留；不改 GacUI，不扩 Lua Workspace/LSP/Debug。主工作区 dirty 组合、跨平台、真实 IME/UIA、完整编辑器/Phase0 仍无新增运行验收，不自动追加验证。
