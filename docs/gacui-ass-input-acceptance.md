# GacUI ASS 输入：Phase 1 验收收口

## 结论与版本边界（2026-10-23）

本批最后一次完整 `gacui_ass_semantics_smoke` **通过，CTest 用时 3.71617 秒**，四个完整场景标记全部出现，随后为 `STATUS passed`。这关闭了本文件所列的 Windows ASS 输入 Phase 1 验收缺口；不是完整编辑器、物理鼠标、主题恢复或应用退出生命周期验收。

- 基线：`agent/edit08-frame-splitting`，HEAD `77c5fceaf8fcbf65c92bbbb5d490eaae11286a0b`；实际受测内容是该基线加保留的最终测试差异，不能仅凭 HEAD 复现工作区内容。
- 最终源码差异、EXE 身份及授权记录：`build-gacui/artifacts/ass-theme-lifecycle/ass/locale-fixture-final-source.patch`、`locale-fixture-binary.json`。
- 最终原始产物：`build-gacui-preferences-validation/artifacts/gacui-editor-4c5fa84ce64444a4b00816a7ecc66712/`。
- 最终收据根：`build-gacui/artifacts/ass-theme-lifecycle/ass/`；下文简称“收据根”。
- 配置：Windows x64、`RelWithDebInfo`，受影响目标 `gacui-editor-smoke`。场景源码总截止 120 秒、supervisor 150 秒、CTest 165 秒均未延长或重置。
- 本 ASS 问题链累计 **10 次 native 运行：8 次失败、2 次通过，其中 1 次通过仅为独立对照诊断**；自动重试为 0，授权剩余为 0。所有失败和各自源码／二进制证据保留，不因最终成功删除、改写或重置计数。

原实施与历史 CompileOnly 边界仍见 [ASS 智能输入实施记录](gacui-ass-editor-semantics.md)。本文件补充当前基线上的实际 GUI 结果，不把历史记录回写为当时已经通过。

## 完整场景与证据矩阵

以下标记均来自最终 raw 的 `editor-result.txt`；只有四者全部完成并具有最终状态才构成本批完整 ASS PASS。

| 完整标记 | 已执行的输入与精确契约 | 可复核证据及限制 |
| --- | --- | --- |
| `AssSmartBoundaryNavigationUsesSourceOffsets` | 真实按键路径下的 source-aware Home/End、Shift anchor 方向、Ctrl／Alt／OS-super 负例，以及 Unicode source offset；保留实际菜单 Alt host 行为 | `ass-semantics-caret.tsv`、`ass-semantics-state.tsv` 与场景内 source／history／owner 断言；不把 Alt 菜单路由等同普通 Home |
| `AssPairInputUsesOneGlobalHistoryOwner` | 大括号包反向选区、块内括号、closing skip、空对 Backspace 的 key/char 两阶段；selected-plus-active、第三行不变、精确单次全局 Undo/Redo；metadata 输入不受 ASS policy 接管，invalid timing draft 保持 | `ass-semantics-caret.tsv`、`ass-semantics-grid.tsv`、`ass-semantics-state.tsv`；metadata 先公开建立无效空 draft，未修改默认 overwrite 配置 |
| `AssDoubleClickSelectsEditingUnits` | pos/move 名称与完整 tag 的两阶段选择，参数值、普通 tag、完整正文 WORD 和 `\N`／`\n`／`\h`；仅 selection，不产生 source／dirty／history 改文 | `ass-semantics-selection.tsv`、`ass-semantics-targets.tsv`、`ass-semantics-mouse-events.tsv`、`ass-native-mouse-messages.tsv`；采用已对照的静止 native 消息输入，不冒充物理鼠标 |
| `AssPolicyRebindAndRetirementKeepOwnersIsolated` | 单击／导航／失焦／编辑／reset／切行／同源 Open 后重复状态失效；controller 退休后的 owner、bookmark、history 与另一 viewer 隔离 | 同上及 `ass-semantics-grid.tsv`；退休后 click22 的五消息完整。此 oracle 不独立证明退休后所有 stock 编辑和 local-history 能力 |

最终 raw 的离线字段核对结果：

| 项目 | 实际结果 |
| --- | --- |
| 精确 caret 观测 | 30 条，expected/actual anchor、focus 与行号零差异 |
| 精确 selection 观测 | 20 条，expected/actual UTF-16 hex 零差异 |
| 正文 WORD | check8 完整选中 `Word`：`0057 006F 0072 0064`，anchor36／focus40；不是仅有前缀 `Wo` |
| 点击路由 | 22 次：21 次 `native_messages` 静止双击、1 次 `official_io` 单击 |
| native 消息 | 105 条；21 组各 5 条，组内 step1..5；最后 click22／step5 已记录 |
| locale 实测 | `before`：facet0、name `C`；`after`：facet1、name `*`。只有 after facet 存在是断言要求，before 和 name 均不是固定预期 |
| 完成与进程 | 四个完整 PASS + `STATUS passed`；supervisor passed、worker exit0、无 timeout、隔离桌面、`global_input=false` |

CTest 的 3.71617 秒是单次完整测试耗时，不是编辑响应延迟、分位数或吞吐指标。

### 版本、构建与结果绑定

| 证据层 | 收据根内的实际文件 | 本批能证明的范围 |
| --- | --- | --- |
| 最终行为结果 | `locale-fixture.xml`、`locale-fixture-ctest-result.json`、`locale-fixture-ctest.log` | 最后一次完整 ASS 通过；本次授权 1/1 消耗，累计 native10，自动重试0 |
| 最终源码与二进制 | `locale-fixture-final-source.patch`、`locale-fixture-binary.json` | 绑定受测基线、测试差异、目标 EXE 与关键指纹；匹配 EXE/PDB 保全，不以历史 binary 替代 |
| 配置与受影响目标 | `locale-fixture-final-configure-result.json`、`locale-fixture-final-build-result.json` 及对应日志 | 均 exit0；只声明实际受影响目标成功，不合成一次完整全平台或完整 C++ suite 验证 |
| 静态检查 | `locale-fixture-final-tidy-result.json`、`locale-fixture-final-tidy-owned.json` 及对应日志 | 仓库规则中排除 `clang-analyzer-*` 的检查完成；owned 方法新增 modernize/performance 为0，不是所有规则或 analyzer 全清零 |
| 独立实际差异审查 | `locale-fixture-independent-review.txt` | locale scope、输入／oracle 保持、直接依赖及日志契约的静态审查；不替代运行结果 |
| 最终 raw | 上述最终原始产物目录 | 完整 marker、caret／selection／target／event／grid／locale／message 表及 supervisor 状态；不从截断控制台推导完整覆盖 |

普通 `gacui_editor_smoke` 仅在最初一批历史运行中通过，精确用时 7.59007 秒，见收据根 `ctest.xml` 与 `first-failure-receipt.json`。它没有在最终 fixture／binary 下重跑，不能列为最终源码的另一项 PASS。

## 问题链、输入 owner 与最小修正

本批只修测试 owner：`tests/smoke/gacui_editor_smoke.cpp`、既有 runner 的专用模式／artifact 校验及 `CMakeLists.smoke.txt` 的测试依赖。没有修改产品、shared 算法或 vendor；没有证实需要 exp-first 修复的共享既有 bug。

1. **实际 Alt host，而非普通文本 Home。** `071bed3d1425edc8fa9e005e932bec48737a6561` 引入的 fixture 假定 Alt+Home 等价普通 Home，但真实 workspace 有菜单 Alt host，先于 focused text 接收输入。修正保留 interior caret 的 pure Alt 不移动负例、明确 `Esc` 离开菜单模式，并以 Shift+Alt 顺序覆盖真正到达 stock 文本接收器的 modifier 负例。新增输入曾误写 `Escape`，被 parser 拒绝；此新引入测试错误单独保留，按真实 key-name 契约改为 `Esc`，未增加 alias 或放宽 parser。
2. **metadata draft 前置条件。** `TimingTextInput` 在默认 digit-overwrite 模式且当前时间有效时会消费 `(`／`{`。fixture 通过公开 `SetText(L"")` 先建立无效空 draft，再进行真实字符输入，仍精确要求 `({` 与原 source/history/owner；未关闭默认配置或跳过负例。
3. **独立点击必须拥有独立 event args。** 两处 grid setup 曾复用 `GuiItemMouseEventArgs`。`GuiEvent::Execute(T&)` 不重置 `handled`；`SubtitleGrid::OnMouse` 会拒绝已 handled 输入。改为每次新建 event 的局部 click helper，保留 item1 中间与 item0 最终精确前置断言，并 flush 实际 grid 状态；不通过清除旧对象的 handled 模拟新事件。该 guard 早于 `071bed3d1`，不是本批产品回归。
4. **静止双击必须匹配其输入序列。** 第七次原 official IO 观测中，DoubleClick 后精确为 `pos[5,8]`，紧接的 held-button Move 将其改为 `po[5,7]`，Up 保留 `po`。logical/device 点虽有一次取整，实际 hit caret 恒为7，没有证明 offset 错误。第八次独立 A/B 在同一 window/model/line/source 下复现 IO 的 `pos→po`，同时 native 静止序列保留 `pos`。这确认 fixture 的输入序列与静止 oracle 不一致，不能据此宣称框架或真实鼠标拖动有 bug。
5. **共享 Unicode 分词需要正确 bootstrap。** 第九次首次到达正文 WORD fallback，`EditorWindow::OnBodyDoubleClick` 调用 `agi::ass::SplitWords`，其默认 global locale 缺少 `boundary_indexing<char>`，抛出 segmentation 异常。依赖源自共享分词契约 `10a88dfb52`；`071bed3d1` 新增 Word 场景和 fallback 后，使轻量 fixture 缺失前置条件可达。真实 Gac 主入口通过 `AppRuntime::InitializeGlobalLocale` 安装 Boost locale，通用 `tests/support/main.cpp` 也显式初始化。最终仅在 ASS 函数原 deadline 之后、输入之前按同式生成 global locale，以 RAII 恢复旧值并记录实际 facet；没有添加产品 fallback。
6. **直接 Boost API 必须有直接 target 依赖。** 新增 fixture facet 查询曾出现 `LNK2001`／`LNK1120`。`gacui-editor-smoke` 显式链接 `Boost::locale`，继承 `BOOST_LOCALE_DYN_LINK`／`BOOST_LOCALE_NO_LIB`，匹配现有 DLL ABI；不靠硬编码 import 宏或修改产品 targets 绕过依赖 owner。

实际源链见 [EditorWindow](../src/ui/gacui/editor_window.cpp)、[共享分词](../libaegisub/ass/dialogue_parser.cpp)、[AppRuntime](../src/app_runtime.cpp)、[Gac 主入口](../src/ui/gacui/main.cpp) 与 [通用 test bootstrap](../tests/support/main.cpp)。完整阶段观测和静态审查见收据根 `diagnostic-review.md`；其中旧“未执行／预算耗尽”段落按其当时版本有效，由后续显式授权结果追加，不被最终通过覆盖。

### 最终静止双击与 locale 契约

静止双击通过本进程、本 UI thread 拥有的实际 HWND，同步发送 `WM_MOUSEMOVE → WM_LBUTTONDOWN → WM_LBUTTONUP → WM_LBUTTONDBLCLK → WM_LBUTTONUP`；MOVE/UP flags0、DOWN/DBLCLK 为 `MK_LBUTTON`。使用既有公开 caret target，经 `native->Convert(point)` 得 device client 坐标，严格检查 client／SHORT 范围、隔离桌面、同 HWND/PID/UI-thread 与前后 capture/modifier 边界。不移动物理鼠标，不在最后 Up 前补 Move，不调用私有 handler／拖动 API，也不事后修 selection。唯一显式单击仍用原 official IO。

临时 mouse observers 仅观察实际 stock/product 处理后的状态，逐次 RAII detach；记录流按点击追加并显式 flush，不跨 controller 退休保留捕获其状态的 callback。locale guard 只在 ASS 函数作用域生效，位于原不可重置 deadline 之后；失败和提前返回同样恢复旧 global locale。它不是新的产品初始化路径，也不扩大普通 editor smoke 范围。

独立 `gacui_ass_native_mouse_diagnostic` 保持原 official/native A/B。其报告明确为 `diagnostic_status=observed`、`acceptance_status=not_run`、`physical_mouse_acceptance=false`，只包含前两个完整 case 加 diagnostic marker；第八次旧 patch 的对照通过不能冒充最终 patch 上重跑该诊断。

## 失败保全与有界授权

每次运行都有单独的源码／binary／日志和授权收据。下表为 ASS 问题链，不把最初普通 editor 的历史运行混入此计数；耗时来自各次 JUnit XML。

| 次序 | 目标／结果 | 秒 | 当次实际达到的边界 | 收据根内 XML |
| --- | --- | --- | --- | --- |
| 1 | 完整 ASS 失败 | 1.68543 | 专用 `syntax-default-config.json` 未建立；无完整 case PASS | `ctest.xml` |
| 2 | 完整 ASS 失败 | 2.48727 | generic caret/source-offset 断言；缺逐次字段，不能回填具体失败 conjunct | `followup.xml` |
| 3 | 完整 ASS 失败 | 2.41021 | 新 trace 确证 check15 Alt+Home oracle 与实际菜单路由不符；不能把此详细字段伪装成第2次观测 | `trace.xml` |
| 4 | 完整 ASS 失败 | 2.80074 | 新增 `Escape` token 无效；无完整 case PASS | `fixture.xml` |
| 5 | 完整 ASS 失败 | 2.84622 | navigation 完整 PASS；pair 的 active/selected setup 失败，旧 raw 无实际 grid 字段 | `parser.xml` |
| 6 | 完整 ASS 失败 | 2.84616 | navigation、pair 完整 PASS；generic double-click 断言，具体 editing unit 当次未知 | `row-event.xml` |
| 7 | 完整 ASS 失败 | 2.77384 | 同前两个 PASS；逐事件证实首个 `pos→po` overwrite | `selection-trace.xml` |
| 8 | 独立 native 对照通过 | 2.69464 | 仅前两个 case + `AssNativeMouseContrastRecordsIoAndNativeOutcomes`；非完整 ASS | `native-contrast.xml` |
| 9 | 完整 ASS 失败 | 2.52751 | 前两个 PASS、30 caret 与前7 selection 精确；Word 首次 shared 分词缺 locale facet，click8 未完成 | `stationary-native.xml` |
| 10 | 完整 ASS 通过 | 3.71617 | 本文件四个完整 case、30 caret／20 selection 与全部输入消息边界完成 | `locale-fixture.xml` |

八次失败仍是失败，第八次诊断仍只是诊断；不把后续定位反推为早期未记录的动态状态。第九次没有最后 Up／native_end／后续 lifecycle 成功证据，也不因第十次通过补造这些旧字段。原始 patch、匹配 EXE/PDB、错误提取结果、before 快照与失败日志继续保留。

另保留两类非 native 失败：

- 对照诊断准备期间，`vendor/gacui` 与 `vendor/luasocket` 曾被观测为空，导致 `GacUI.h` 缺失的静态检查失败。安全恢复 preflight 执行任何恢复命令之前，目录已重新出现；随后核对两者均在 pinned commit 且 clean，`restoration_command_executed=false`。不能写成“本批执行恢复”，也不知道改变目录的 actor/cause。见 `native-contrast-environment-blocker.json`、`native-contrast-submodule-recovered-state.json` 与原失败日志。
- locale 直接 API 的首次链接失败和修正前差异保留于 `locale-fixture-build*`、`locale-fixture-pre-link-source.patch`；最终 build／tidy 收据另存，不覆盖首次失败。

## 未覆盖与后续边界

- 没有物理鼠标／真实系统消息队列输入、真实 IME、Linux 或 macOS 行为验收。同步 `SendMessageW` 只证明本 Windows fixture 的实际 WndProc 路由；不证明鼠标微移／double-click-and-drag 策略。
- 真实 Gac 主入口 locale facet 的动态状态没有单独观测；当前通过的是专用 fixture 的实际 `before/after`，不从源码链推导产品入口已运行通过。
- 普通 editor 未在最终 patch 重跑；独立 native 对照未在最终 patch 重跑；历史完整 C++ suite 不能替代本次 GUI，也不从本次 GUI 推导完整 suite 结果。
- 后续独立的 [Theme Restore GUI 验收](gacui-editor-theme-gui-acceptance.md)及 [Close/Exit 六场景验收](gacui-close-exit-lifecycle.md)均已完成并合入；它们的通过来自各自运行，不是本文件的 `window->Close()` 或 policy retirement。当前新增缺口是[合并后组合 ACCEPT-05](gacui-migration-ledger.md#acceptance-and-release-obligations)，不再按“Phase 2/3 尚未开始”排期。
- 本链授权已全部消耗，不自动重试；后续独立工作按各自范围明确有界授权，不沿用本批次数。
