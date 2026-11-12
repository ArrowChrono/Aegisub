# Editor Theme Restore GUI 验收

> Evidence availability: some historical artifact paths in this document are no longer present at their original locations. See the [validation artifact index](gacui-validation-artifact-index.md) for the checked paths and archive locations.

## 状态与版本

2026-10-23：**本批 Windows Theme Restore GUI 组合验收完成。**

- 分支：`exp-probe-gac`；受测基线 `e1764a000ebce861b7047b81f14b16f4bc87a418`，加本批测试改动。
- `agent/edit08-frame-splitting` 的 tip `bf3cc02bb` 已包含于基线，已按授权安全删除本地分支；未删除提交、改写历史或推送。
- 受测 target：`gacui-preferences-http-smoke`，现有 `build-gacui-preferences-validation` 的 `RelWithDebInfo`、automation trial ON 配置。
- 本批只修改验收 fixture、独立 runner 和 CTest 接线；未修改产品或 vendor。用户原有文档及其他未提交内容保持独立。
- 专用 CTest：`gacui_editor_theme_restore_gui_smoke`。原预限完整轮次 **3**，均失败并保留；用户另授权 **1** 次完整验收，累计第 **4** 次通过，31.9101s、exit 0、1 selected / 1 passed / 0 failed / 0 skipped。额度全部消耗，没有额外诊断 GUI、自动重试或重置计数。
- 通过结果绑定上述基线加受测 C++/CMake patch 及独立 runner，而非旧分支结果。关键 EXE、runner、patch 身份保存在 `round-04-identity.json`；最终源码未在通过后修改，后续仅更新验收文档和离线审计记录。

## 契约与范围

专用 **Restore Editor Theme Colors** 只更新 Preferences 的 pending 15 色和实际绑定的 HEX/A 预览。Apply/OK 前，有效配置、磁盘和主编辑器仍保持原值；Apply 提交并保留 clean open baseline，之后 Cancel 不回滚已提交值；OK 提交后关闭。Cancel/native close 不提交，重开必须重新加载有效配置。

这不是全局 Restore Defaults。后者确认 Yes 后立即 reset/Flush，再关闭重开，不能套用专用色彩 Restore 的 Cancel oracle。

已有完整旧浅色和部分自定义 RGB profile 不应自动迁移。非零 alpha 在本批 pending 场景中使用 Options 支持的 `&HAABBGGRR` 输入；`#RRGGBBAA` 虽可被 Color parser 接受，却不会被 Options 的自动类型识别当作 Color。

**独立既有限制：** Options 接受带 alpha 的 ASS 配置，但共享 `Options::Flush()` 经 `Color::GetRgbFormatted()` 只写 RGB。因此不能宣称任意已保存 RGBA 值在普通退出后无损保留。本批普通退出保留场景采用 alpha=0 的真实 UI RGB 分区；非零 alpha 只验证到用户明确 Restore+Apply/OK 将其替换为 dark/alpha=0 之前。没有修改共享 serializer，也不把该限制称为“所有配置都不支持 alpha”。

## 固定组合矩阵

每个 producer 保持原有不可重置的 45 秒期限；worker 总计 420 秒，supervisor 435 秒，CTest 450 秒。每轮按以下顺序执行，任一失败立即停止，不跳过失败场景：

| 进程阶段 | Profile 与行为 | 当前动态结果 |
|---|---|---|
| `legacy-cancel` | 全旧浅色；Restore→Cancel，Restore→native close，再重开 | PASS；3 cases、7 snapshots、12 BMP、0 项持久化变更 |
| `legacy-restart` | 同 profile 新进程只读打开/重开 | PASS；1 case、2 snapshots、4 BMP、0 项变更 |
| `custom-cancel` | 部分自定义 RGB；取消/关闭/重开 | PASS；3 cases、7 snapshots、12 BMP、0 项变更 |
| `custom-restart` | 同自定义 profile 普通退出后新进程读取 | PASS；1 case、2 snapshots、4 BMP、0 项变更 |
| `custom-apply` | 独立部分自定义含 alpha；取消/关闭后 Restore→Apply→Cancel→重开 | PASS；3 cases、10 snapshots、18 BMP、精确 15 项 editor 色变更 |
| `apply-restart` | 同已 Apply profile 新进程读取 dark | PASS；1 case、2 snapshots、4 BMP、0 项额外变更 |
| `custom-ok` | 另一份部分自定义含 alpha；Restore→OK→重开 | PASS；1 case、3 snapshots、6 BMP、精确 15 项 editor 色变更 |
| `ok-restart` | 同已 OK profile 新进程读取 dark | PASS；1 case、2 snapshots、4 BMP、0 项额外变更 |

以上均为第 4 轮实际结果：8 个不同 PID、8 次正常退出0，全部 `exit_confirmed=true`；没有强制终止、超时、primary/cleanup/staging 错误。共 14 次用例执行、6 个不同 case ID、35 个 snapshots、525 项实际 preview render/allocation 记录、64 张 BMP 和 20 次 Preferences 关闭事务。计数只说明实际覆盖规模，不替代以下行为断言。

所有实际 GUI 阶段使用真实窗口和 bound controls。按钮分派为 `Clicked` 事件，native close 为 `INativeWindow::Hide(true)/WM_CLOSE`；**不是物理鼠标命中验收**。每项 preview 由真实 scroll owner 滚入实际 native client 的逻辑范围，经过 render 后观测。BMP 是真实 Direct2D composition capture，不用 render counter 冒充像素证明。

## 精确用例与 oracle

| Requirement | Evidence |
|---|---|
| pending Restore、Cancel 不改变已有颜色/配置 | `PreferencesEditorThemeRestorePendingCancelPreservesProfile`：完整 PreferencesOptions、完整配置树及在进程 config bytes，实际主编辑器 palette 保持 baseline |
| native close 后不泄漏 pending 色 | `PreferencesEditorThemeRestoreNativeClosePreservesProfile`：精确 WindowClosed/queued modal-owner 边界，随后实际重开 |
| 取消后重开加载 clean baseline | `PreferencesEditorThemeCancelReopenPreservesProfile`：15 个实际预览的独立 RGBA 值和禁用 Apply |
| Apply 后 Cancel 不回滚，重开保留 | `PreferencesEditorThemeRestoreApplyCancelAndReopen`：实际主编辑器切换 dark，Apply 后保持 clean open，Cancel→重开仍为 dark，精确 15-key delta |
| 独立 OK 提交与重开 | `PreferencesEditorThemeRestoreOkAndReopen`：独立非零 alpha 输入，OK→关闭→重开为 dark，精确 15-key delta |
| 同 profile 正常退出后新进程读取 | `PreferencesEditorThemeRestartReadOnlyPreservesProfile`：四份共享 profile 分别验证旧浅色、自定义 RGB、Apply dark、OK dark 的新进程只读打开/重开，完整配置不再变化 |

复合 owner oracle 保留完整 Unicode ASS、row identity/selection/anchor、revision、单一撤销 owner、caret、已提交 timing 与独立 1234–5678ms timing draft。该 fixture 自建草稿仅在所有断言后退出前退休，不假定设置关闭可以提交字幕草稿。

退出后由 runner 对完整 typed JSON 和 hotkeys 检查；不要求 Options 正常序列化后仍保持初始 JSON 字节排版。Apply/OK 的目标 delta 仍须精确为 15 个 editor color keys，不能排除其他分支来获得通过。

## 已保留的结果与失败链

受测源码 patch、关键 EXE 身份、构建/静态日志、CTest XML 和逐轮复核位于 `build-gacui/artifacts/ass-theme-lifecycle/theme-restore/`。原始 GUI 证据位于 `build-gacui-preferences-validation/artifacts/editor-theme-restore/`，各轮 GUID 目录不覆盖。

| 轮次 | CTest 结果 | 原始目录 | 证据与处理 |
|---|---|---|---|
| 1/3 | FAIL，15.86s | `run-ec7f42583ae94802a8c413454d1278be` | step0 实际 ASS run 颜色集合不满足前置。继承自 `37136c4b76` 的 fixture 直接改 document，却遗漏实际 editor projection 刷新；使用既有公共 `RefreshAfterAutomation()` 在建立草稿/owner 前补齐，并增加完整正文 literal 断言。runner 的后续文件移动 sharing violation 又掩盖其原始异常，具体初始 runner 操作已不可恢复，不能猜为产品 bug |
| 2/3 | FAIL，4.41s | `run-9a0d2664f01142779963711349357d63` | 已通过正文/live palette，随后 app/options 没有 open Preferences。旧 fixture 没有入口 ready 观测，又覆盖可能由 RunAction 报告的原错误；历史证据无法区分 command gating、button disabled 或 constructor 错误。增加同 owner 真实 command-ready、单次 in-flight 分派及原错误诊断，不宣称找到了本轮唯一根因 |
| 3/3 | FAIL，7.10s | `run-0088d13328a24e54912e38ba43a54c62` | `legacy-cancel` 的 3 个精确用例、7 个 GUI snapshots、12 张完整 BMP 和正常退出0均通过；完整 runner 在 `normal-exit-disk` 失败：19 项均为已保存颜色的等值拼写规范化，11 项 rgb 空格、8 项 Recent Colours ASS→rgb。该轮及原 diff 保持失败；其余 7 个进程未运行 |
| 4（另授权 1 次） | PASS，31.9101s | `run-d4557aabd8134733a24eb9503cc0c91b` | 上述 8 进程按顺序完整执行并正常退出；完整配置、15 色预览、owner/草稿/历史、取消/提交/重开及重启 oracle 全部通过。独立离线审计未发现差异；不回写前三轮失败 |

首轮静态分析的 move-only Cajun JSON 编译错误、为修正它而明确停止的自有构建，以及后续成功的受影响 target 构建均保留。最终 C++ 静态分析使用独立 `build-tidy` 数据库及仓库规则（排除 clang-analyzer-*）；不是 full analyzer 清零声明。新 source modernize/performance 告警为 0。本批为测试接线，未重跑完整 C++ suite 或旧 ASS GUI 预算。

退出序列现使用原 `CreateProcess` handle 的有限 wait。primary ErrorRecord、cleanup 和 staging 错误分别保留，`actual-exit.json` 在文件移动前独立写出；未确认进程结束不移动仍可能被写入的产物。任何清理或存档错误仍使验收失败。

## 输入修正、离线复核与复现

通过前作了**外部 fixture seed-only 修正**：在设置自定义测试 palette 前，将共享/platform defaults 的等值颜色拼写写成既有 serializer 的规范形式。root 与独立只读审查均复核：seed 恰好改变原失败的 19 个拼写路径，与第 3 轮实际退出配置的完整 diff 为 0；随后设置的 4 项非零 alpha sentinels 仍保持原值，Restore 目标 delta 仍是 15 项。完整配置比较、pending 字节断言和精确 15-key delta 不变；不在实际报告比较端添加忽略名单或颜色 normalize。无关数值变更仍会被检测。该离线检查只是输入表示的红绿验证；第 4 轮完整 native 执行才补齐剩余 GUI，不把旧轮次改成通过。

独立离线审计保存在 `round-04/independent-offline-audit.json`：逐项核对 8 个退出记录、精确 phase/case/stage/cycle/close/dispatch 顺序，完整比较 42 份阶段配置与 4 份最终 profile 配置，区分 missing/null/bool/number/string/object/array。46 次严格 typed 比较均符合预期：Apply/OK 各精确 15 项变更，其余 6 阶段为 0。所有保存 ASS/hotkeys、snapshot/report 一致性和 64 张 BMP 的清单、header、尺寸及像素数据 extent 均通过。

**可选摘要缺省：** PowerShell `Save-Json` 对空数组使用 pipeline，导致成功的空 `*-diff.json` 与 6 份零变更 `persisted-option-delta.json` 没有生成。不是从缺少文件推导“零差异”：在线比较确已执行，离线审计再从保留的完整原始配置独立计算为零。Apply/OK 的非空 15 项 delta 文件存在且与原树对应。没有在通过后补造 native 收据或修改受测 runner。

从仓库根目录，在既有配置下重建 target 后可复现专用测试（本次已无额外运行额度，后续运行须另定上限）：

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target gacui-preferences-http-smoke --parallel
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_editor_theme_restore_gui_smoke$' --output-on-failure
```

需使用本机配置的 CMake/CTest 程序，不覆盖既有 cache。每次自动生成独立 `run-<guid>` 目录；保存完整结果、逐阶段配置、`actual-exit.json`、composition BMP、ASS 与 hotkeys。审计目录中的逐轮 XML/日志和关键身份与原始目录共同构成证据。

## 视觉复核与明确未覆盖

root 查看了第 4 轮 custom Cancel 重开、自定义含 alpha 的 baseline、Apply 前后实际 owner、OK 重开及 Apply/OK restart 的代表性 BMP：自定义 #112233 与非零 alpha 预览保留；pending 时主 editor 仍为原 palette，提交后实际 editor 为 dark，Unicode ASS 与 timing draft 仍在。不是宣称所有 15 项在每张图同时可见。

没有自动逐像素颜色 oracle；实际 run RGB 集合也不是所有 syntax span→role 的映射证明。Tags/Parameters 角色互换只是静态可存活候选，未执行 mutation。尚未覆盖物理输入、UIA、IME、分数 DPI/device-pixel 边界、其他平台、新/稀疏 profile GUI、全局 Restore 或任意 alpha 的普通退出无损保留。本批 Theme Restore 组合验收完成，不替代其他关闭/退出工作流的后续独立验收。
