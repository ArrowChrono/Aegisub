# 普通 ASS 曲线端点下划线

## 范围与实现

本能力接入既有 `Colour/Subtitle/Syntax/Underline/Drawing Endpoint` bool（默认 true），只影响普通 ASS 正文中共享分类器已有的 `DRAWING_ENDPOINT_X/Y` token。Syntax 开启且该 bool 为 true 时，两个 endpoint run 使用 stock underline；关闭任一条件即清除端点 underline。Drawing X/Y foreground、spelling underline 与 shared lexer 分类保持现状。

投影策略由调用方显式传入 `ApplyAssSyntaxStyle`；通用投影不读全局配置。`EditorWindow` 订阅该 option 并局部调用 `RefreshBodySyntax`。Preferences 把原 bool 纳入 typed baseline、draft capture、read/write/reset 和 Colors 页 XML 控件。专用 Restore Editor Theme Colors 仍只恢复原 15 色；不读写此 bool。

## 关键语义与独立 oracle

固定正文 literal：

```text
你😀{\p1}m 0 0 b 10 20 30 40 50 60{\p0}尾
```

Expected 手写于独立场景，不从 lexer 或 projection 生成：

| 区间 | UTF-8 bytes | UTF-16 code units | 结果 |
| --- | --- | --- | --- |
| Endpoint X `50 `（包括尾随空格） | `[32,35)` | `[28,31)` | syntax 与 option 均开启时 underline |
| Endpoint Y `60` | `[35,37)` | `[31,33)` | syntax 与 option 均开启时 underline |
| 相邻 control Y `40` | `[29,31)` | `[25,27)` | 不获得端点 underline |

样式刷新不写字幕、不提交 metadata、不新增 native/document history；保留正文 source、selection、selected/active、committed metadata、modified、timing/Actor/Effect 草稿以及数字字段 raw text/caret。`+0042` 已提交数值 42，但 raw 文本与 caret 仍在编辑器中；它不属于未提交 numeric 草稿。成功的 mouse/key step 与 Enter 仍有既有 full-refresh 边界，建立需保留的草稿应在 step 后进行。

## 验证状态

- **整合基线 P0**：ASS/Lua settings 新增直接测试发现并执行 25 项；完整 C++ 3012 项（2990 passed、22 skipped）。
- **独立配置重建**：首次编译因新配置漏 Unicode 失败并保留；对齐仓库 preset 后通过。最终完整 C++ 3012 项（2972 passed、40 skipped），多出的 18 项为可选运行时缺失 skip。
- **直接/组件验证**：ASS/Lua expanded direct suite 28 个 gtest + 1 个 setup，共 29/29 PASS；configured host 1/1、default Editor smoke 129/129、专用 Preferences 6/6、通用 Preferences 14/14 均通过并正常退出。最终 7 个静态分析上下文 exit 0；新增 modernize/performance 告警 0，另有 55 条其他新增行诊断保留。早期 direct smoke 红项、漏 Unicode 编译失败和测试 owner/fixture/event 修正均保留。
- **focused A 真实入口**：3 阶段 PASS，2 个进程均正常退出；业务运行 35.529 秒，cleanup 1 ms。真实 Export 表单参数、ASS Save/SaveAs、关闭、同 profile 新进程重开、重建表单并再次执行；pristine rebind 的 automation_settings oracle expected `{}` / actual `{}`，Export 输出排除项目 metadata，typed Lua assertions 保留。证据在 `build-dir/a/gacui-entry-persistence-73b2f4be4c934f0481480f0088ceec8d-profile Ω space`。本选择的真实入口链通过；副本/recovery 未覆盖，因此不关闭整体 LUA-05。
- **早期 focused C 真实入口失败**：第一次在 Preferences 阶段前失败（7.862 秒 + 91 ms cleanup），第二次已完成四笔 Preferences 事务，到第五笔 pending 状态并验证 Restore target 后，在把 target 赋给同名 typed switch 时失败（22.658 秒 + 100 ms cleanup，supervisor exit 1、无超时）。两次历史 focused C 失败分别保留于 `build-dir/c`、`build-dir/c2`；分别是 revision-equality 与 PowerShell `$Restore`/`$restore` 名称冲突，详见后续历史段落。证据在 `build-dir/c/gacui-entry-persistence-0bf42525e5ef49c18189ce84e57b42b7-profile Ω space`。helper 将正文 projection revision 错误地等同于整个文档 revision；shared `Spelling-State`（`4d0fb1010e2e3a217835b5a00e049ca1df1bcbbf`）维护 menu/current 全局 revision，而 NumericSpinner preserve-drafts（`fd8bace5c0f556e6510d5e71ecac51c441063bbc`）有意不触发 body refresh。seq6→7 的 12 条 Events 中，仅 row0/row1 两条 selected 行的 Layer 从 6 变为 42；其余事件字段、正文与 row IDs 均未变化，正文 source/viewer/line 也未变，实际 endpoint underline=false、拼写 underline=true。本次失败归因于新 helper 的观察假设，而不是已观察到的端点样式错误；不改变 revision safety boundary。未来观察应区分 body projection revision 与 metadata-only document revision，见 [shared editor route memory](../.github/Memories/gacui-shared-editor-route.md)。
- **早期 composition 真实入口失败**：运行 31.324 秒，cleanup 106 ms；原 composition 1/1 失败保留。前 2/5 阶段通过，覆盖 Numeric mouse/key、step Preferences、selected-only 与正文 selected+active union、block move、calltip、spelling/thesaurus、metadata Undo/Redo；随后在 `COptions` 的通用 `Entry-Field` self-label CheckBox locator 失败。证据在 `build-dir/m/gacui-entry-persistence-0c0d231a812f47dcb42814df0e9fb51e-profile Ω space`。Review 核实 checkbox 可见且 bounds 为 `[168,524,485,545]`，内嵌 caption 为 `[191,526,394,543]`，Colors viewport 为 `[160,36,513,653]`；helper 要求 field.left >= label.right，对内嵌 caption 不可能成立，场景随后 9 次向下滚动，将原本已可视的目标滚出 viewport，最终因错误 locator 条件持续不成立而超时。这是本批新增 test helper 的定位缺陷，不是 Preferences 初始布局故障的证据。当时的最小 stable-target / owned-caption 修正只做离线核对；下述补充 C 已实际越过该 locator，原 composition 失败不改写。
- **运行环境与剩余覆盖**：真实入口在 Windows x64 RelWithDebInfo、观察 DPI 120（125%）；现有 readiness receipt 的 Preferences client 为逻辑 520×720、物理 650×900。其他 DPI/平台未覆盖。新增 supplemental-2 的 C3 与 M2 在原预算之外，均使用同一冻结二进制。C3 覆盖 syntax-off、行重绑及精确 Undo/Redo；M2 覆盖本批选定的同会话 numeric、正文工具、端点设置和 A 保存/重启路线。总体组合场景经执行成功，artifact 独立像素复核仍由主代理完成；这不关闭整体 PREF-04、EDIT-13、LUA-05 或 release gate。Windows x64 RelWithDebInfo / DPI 120（125%）以外未覆盖。
- 构建、测试与失败材料用相对路径 `build-dir/h3`、`build-dir/e2`、`build-dir/p`、`build-dir/a`、`build-dir/c`、`build-dir/m` 和 `artifacts/gac-endpoint-20261026` 标识；不要求这些完整 artifact 文件进入仓库。

### 源码、二进制与剩余证据边界

最初三次真实入口运行绑定 SHA-256 前缀 `149516FF7F9D`。随后最终三 target 重建只重新编译含 `__DATE__`/`__TIME__` 的版本文件并链接，生成指纹前缀 `9331268225C6`。Supplement-1 的一次 C 失败和本次 supplement-2 的 C3/M2 均绑定该冻结二进制；冻结身份在 `artifacts/gac-endpoint-20261026/supplement-1/binary-freeze.json`。本次 follow-up 没有重建二进制，也没有重跑 C++、build 或 tidy。当前实测源码树在 `27c326255`，运行时干净；C3/M2 之间无源码变更。

原始 direct 红项、漏 Unicode 编译失败、原 focused C/composition 两次 GUI 失败、supplement-1 C 失败和所有 scenario 修正均保留。完整 C++ 相对热基线额外跳过 18 项：compressed Lsmas audio 12、lsmas provider common 1、libass perspective render 4、libplacebo runtime 1；可选运行时分支仍未执行。Supplemental preflight 为 40/40；AST/typed 观察报告 17/33/20，当前 switch collision 0，保留历史 f2b 正例 1；无源码改动。这些离线计数不是 GUI 通过。

### 原 supplemental-1 失败（历史保留）

该次仅获准 focused C 一次，deadline 300 秒、cleanup 20 秒；冻结指纹 `9331268225C6`。它在 22.658 秒失败，cleanup 100 ms，`normal_exit=false`、supervisor exit 1、未超时；artifact 位于 `build-dir/c2/gacui-entry-persistence-2fb3077fe35d4c19a06e6c4a031da23d-profile Ω space`。四笔 Preferences 事务和三张 off/on/off capture 到达；failure 原因为 PowerShell `[switch]$Restore` 与局部 `$restore` 大小写不敏感重名，Restore 没有点击；缺陷由 `f2b881db0` 引入。该授权下 composition 的前置条件不满足，未运行。

### supplemental-2 最终有界验收

用户授权的顺序是：先离线 preflight，再在同一冻结二进制上运行一次 focused C；仅 C 通过后运行一次 composition。preflight 40/40 后 C3 通过 3 个精确阶段、2 个正常进程（PID 81256、21800），业务时间 42.001 秒，cleanup 1 ms。场景通过 7 个 Preferences 事务（包含 Restore 与 Cancel），实际验证 rebind、精确 Undo/Redo、pristine/saved rebind、no-reseed restart、syntax=false 的唯一配置 delta，并保留 source、raw text 和 caret。Artifact：`build-dir/c3/gacui-entry-persistence-21e45c67ca4e4254a3fc0150551c616c-profile Ω space`。主代理核对 endpoint option on/off/syntax-off 原图（capture 4/6/11），独立 reviewer 核对实际状态与文件；原 15 色 Restore 契约由直接 Preferences 测试覆盖，C3 验证其 pending/Cancel 不暗改 bool。

C3 通过后，M2 composition 通过 5 个精确阶段、2 个正常进程（PID 101904、85496），业务时间 86.625 秒，cleanup 2 ms。Artifact：`build-dir/m2/gacui-entry-persistence-d2de74cc30124cd9bebbec90aeb9a1d6-profile Ω space`。同一会话覆盖 numeric mouse/key、step Preferences、正文块移动/calltip/拼写/词菜单、端点样式、metadata Undo/Redo、A 参数保存、pristine rebind、restart 后 Export 与继续编辑。独立 M2 artifact review 已完成且无阻断：两次保存的完整 ASS expected/actual 逐字节相等，四个实际 Lua job/gate 的 source/revision/owner/busy 身份与磁盘字节一致，accepted/pristine/restart map 与 typed/literal oracle 相等，两份 Export 排除 project metadata；最终完整 config 仅 step=7、endpoint=true，173 条 hotkeys 不变。主代理复核组合 on/off 原图（capture 9/11）及重启 Export 表单（capture 16），并独立核对最终保存/Export 的手写 literal。

### Budget history

The original runtime artifact `artifacts/gac-endpoint-20261026/supplement-2/budget.json` is unavailable in the current worktree. This section retains the documented budget history, not a verified entry to the original file. The missing artifact does not reset consumed budget, revoke the recorded bounded acceptance, or authorize another GUI run.

原 focused 两个预算槽位（A通过、C失败）、原 composition 一次失败、supplement-1 focused C 失败及其条件 composition 未运行均保持原状；supplement-2 C3 与条件 M2 各运行一次并通过。没有重置预算、自动重试或覆盖旧失败。Supplement-2 使用冻结二进制 `9331268225C6`；源码快照为 `27c326255`，C3/M2 间无源码变更。本次未重建，也未重跑 C++、build 或 tidy。
## 边界

本记录不关闭整体 PREF-04、EDIT-13、LUA-05 或 release gate。Plugin Bridge 延后；marker、文本 DnD、swatch、karaoke、advanced visual、Lua Workspace/LuaLS 不属于本批。Windows x64 RelWithDebInfo / DPI 120 的有限动态范围如上；其他 DPI/平台、A 副本/recovery 及可选 runtime 跳过分支不作通过结论。本批约定的有限 C 工作流及组合已在上述边界内验收，不代表整体迁移或发布完成。
