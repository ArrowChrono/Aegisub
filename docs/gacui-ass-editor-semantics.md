# ASS 智能输入：实施与验证记录

## 后续状态入口（2026-10-24）

本文保存 2026-10-22 实施时的构建、CompileOnly／NotRun 与失败记录；三项语义后来完成了 [Phase 1 实际 GUI 验收](gacui-ass-input-acceptance.md)并已合入，不能将下文旧 checkpoint 当作当前缺失能力或尚待整块验收。当前排期查[迁移台账](gacui-migration-ledger.md#next-work-and-dependencies)，不追改原实施轮次结果。
## 范围（2026-10-22）

从已提交主线 7052bef9c 在干净 worktree 上创建 agent/ass-editor-semantics，实现[最小计划](gacui-ass-editor-gap-plan.md)的三项 ASS policy。创建时原主工作区的未提交 project-input／secondary-view／恢复增量不迁入、不覆盖；已提交 c12 autosave recovery 和 c986 drop 属于必须保留的基线。实施期间原主线另提交了9d5ab8622（project-input 聚合），本树未自动 rebase 或合入；本轮构建与测试只绑定7052基线加本批差异，后续整合须按符号保留新的 intake/gate，不能整份覆盖。

本批不改 GacUI、共享 helper 算法、runtime adapter 或产品 XML，不增加 Lua 页、LSP、Debug、editor framework 或另一套历史。旧实验／整合 artifacts、失败和耗尽预算仍由[保全映射](gacui-shared-editor-evidence-archive.md)定位；本批独立产物属于新 worktree 的 build-dir/artifacts/ass-editor-semantics，不改写旧结果，也不建立新 native 预算。

## 实现契约

- 智能 Home/End 在实际 ASS 源的正文／覆盖块／换行转义边界移动，Shift 保留 anchor；Ctrl、Alt、OS-super 及其他 viewer／metadata 的默认语义不改。使用 key-down-only 的既有 OnKey，在默认文本放行前接入，不复制 wx CallAfter workaround。
- BuildAutoCloseEdit 负责大括号插入／包选区、块内括号、右符号跳过和空对 Backspace。字符策略位于既有 previewCharInput 的命令／popup 抑制之后，Backspace 走按键阶段；实际改文由 EndTextEdit → UpdateText → EndTextEdit 收口，使 selected rows 与可能位于 selected set 外的 active row 都保持既有编辑语义。grid-only 刷新避免 LoadEditor 清掉 timing draft；native_edit_in_progress 保留既有重入边界。close-skip 不写内容历史。
- escape 优先选择为完整单元，随后复用 PlanTagDoubleClick 的 tag／参数选择规则，以及仅 pos/move 名称的两阶段规则，正文复用 shared SplitWords 的 WORD。鼠标经公开 composition 树唯一定位 document element，以 sender global→document local 坐标进入公开 CalculateCaretFromPoint；不依赖 HWND、COM、UIA 或平台像素补偿，不覆盖已 handled 的事件。
- 重复双击状态只保存 active stable ID、当前源文本和名称范围；文本编辑、命令／导航、其他位置点击、失焦、加载／重绑定、窗口关闭和 controller 退休会失效。同名范围内、构成下一次双击的 MouseDown 必须保留候选，符合 STC；不能为“清状态”使重复双击永远只选名称，也不使用跨生命周期的地址不等契约或额外 timer。
- 位置类型严格分开：共享 helper 使用 UTF-8 bytes；既有 SubtitleTextSelection 明确定义为 UTF-16 code units；GacUI TextPos 使用 native WString 单位。Capture/Restore 与 Automation selection 的必要薄转换复用 ByteOffsetOf/TextOffsetOf 及原生字符串编码转换，Windows 行为保持一致，不把 wchar 宽度假定为两字节。Linux/macOS 没有本轮实际行为验收。

## 测试先行与验收边界

测试先于对应产品修改落盘。新增 AEGISUB_GACUI_ASS_SEMANTICS_ONLY=1 维护性 opt-in，复用现有 XML workspace 和 fixture-only 第二 viewer，不创建产品 Lua 页或一次性预算 runner。四个 ASCII 场景标记如下；本轮均已随 gacui-editor-smoke 完整编译链接，属于 **CompileOnly／GUI NotRun**，不得从源码或历史 PASS 推导运行通过。

| Requirement | Evidence |
| --- | --- |
| Smart Home/End、Shift／反选、Unicode offset 与 default／foreign owner 隔离 | AssSmartBoundaryNavigationUsesSourceOffsets；真实 public key input，精确 caret、正文、revision、dirty、历史断言；本轮不运行 |
| 配对／包选区／skip／Backspace、metadata 负例、timing draft、selected+active 和精确全局 Undo/Redo | AssPairInputUsesOneGlobalHistoryOwner；active 0 位于 selected {1} 外，第三行不变，原反选与一事务撤销重做；本轮不运行 |
| escape／tag／参数／pos-move／WORD 双击，selection-only 不污染 history | AssDoubleClickSelectsEditingUnits；公开 caret hit-test、实际 allocation 与 mouse IO，非直接调用产品私有 handler；本轮不运行 |
| 编辑／点击／导航／失焦／切行／direct Open 的 armed span 失效，controller 退休后 owner 隔离 | AssPolicyRebindAndRetirementKeepOwnersIsolated；本轮不运行 |
| 共享 helper 与既有 C++ 行为 | 既有 subtitle_edit_ops 58/58 passed，完整 console suite 2919 passed／36 skipped／0 failed；本轮非空 XML 已核对，不能证明 GUI 接线 |

原有默认 smoke 入口和旧 integration 场景不删除或放宽。内部 research/plan/status 放在不可暂存的 worktree Git metadata，不作为产品文档提交；不为无窗口测试额外设计产品抽象或重复已有 helper 单测。

## 本轮构建／静态检查

构建独立产物位于 build-dir/artifacts/ass-editor-semantics/build；静态结果位于同根 static。最终必要构建和控制台测试已经完成，下面保留各阶段真实结果，不能汇总成首次全绿。

- Windows x64 RelWithDebInfo，Ninja／MSVC 19.51；GacUI+wx host、WITH_TEST、WITH_SMOKE ON，真实 GTest 1.17 已找到。wx host 是完整 suite 的既有前置，不是 wx-free／跨平台验收。
- fresh build-dir 与独立 build-tidy DB，复用只读已安装依赖，不复用已移除 worktree 的对象或 cache。既有 runtime adapters 继续启用，GacUI pin 保持 1351fc7fba67c467a058023a58abff1d1f4f6a83；调试符号保留，链接禁用 incremental ILK。
- 首次 fresh build 在87.299秒 exit 1：根 CMake 的 find_program(CLANG_TIDY) 分支以非 cache 变量覆盖空 CMAKE_CXX_CLANG_TIDY，自动插入的检查因异常支持配置而报错。仅修正本轮两个新 cache 的 CLANG_TIDY=OFF，并确认生成规则不再插入自动 clang-tidy；不改 CMake 或源码，不豁免手工检查。原结果完整保留。
- 继续同一固定25分钟截止的构建以 timeout 停止，未出现新的 compiler error；到达 host 中间对象，六 target 没有据此记为完整通过，suite 当时 NotRun。进程树退出后，仅搬迁本轮新 build-dir 缓存到有空间的本地卷，以同名 junction 保持仓库相对入口；1587文件的 count/length 和4个关键 cache/receipt 校验一致。旧证据不搬动、不删除。build-dir 现在有独立 backing，后续清理该 worktree 时须连同其实际链接目标核对保全。
- 搬迁后唯一一次20分钟离线续建实际284.110秒 exit 0，parallel 2／compiler MP1，未超时或触及真实 backing 的1.5 GiB下限；六 target 全部成功：aegisub_gacui_host、aegisub_gacui_workspace_layout、aegisub_gacui_video_surface、AegisubGac、gacui-editor-smoke、gtest-run。只复用本轮已编对象，原失败和 timeout不改写。随后一次无过滤 test-aegisub 在固定5分钟内 exit 0，耗时48.322秒，GTest实际36.790秒；原始 XML 与实际 testcase 元素计数一致：2955 tests／294 suites，2919 passed、36 skipped、0 failed/error/disabled，其中 subtitle_edit_ops 58/58 passed。36个 skip 全名单与58个 helper cases保留于 full-cpp-suite.summary.json；本轮不运行 editor smoke。
- 改动行 clang-format 22.1.3 和 diff whitespace 已完成。手工 clang-tidy 两 cpp 的完整配置各90秒超时，原日志保留；仅关闭 clang-analyzer-* 的 subset 均完整 parse、exit 0，分别6.239／7.535秒。自有源码 modernize/performance 只有1条既有 ShiftTimes 异常参数告警，五行上下文与 HEAD 相同；新增及未归因均0。没有执行 HEAD clang baseline，不宣称完整配置或全源码 warning-clean，见 static/static-policy-summary.json。

## 尚未验收与后续

本轮没有 GUI 宿主或 native smoke 验收启动、截图、真实 IME、UIA 或新性能运行。四个新场景、菜单／soft-wrap／rebind 的最终组合以及 recovery/drop + 本功能的新运行结果仍未覆盖；历史12/0/0不转移。没有新增输入延迟或 p95/p99 基线，configure／build 耗时不是编辑性能。

下一次运行如获授权，应使用本批实际 source／binary／profile 的单一代表性 AutomationService 工作流，保留精确 source、bookmark、selected IDs、metadata、dirty／revision／history 断言及有限总截止；不先重开几何／UIA 可行性循环。空白标记、swatch、calltip、Alt 挪块和拖拽继续后置。

## 原功能分支对齐主线记录（2026-10-22）

原7052离线构建、suite和静态结果按上文保留。本树已保全原始差异，再 fast-forward 到 cb5e6414e 后按符号重放，保留9d5 project-input 和cb5 intake验证。唯一冲突位于 BeginOpenPath：保留最新 InputRequest 参数与 exactly-once completion/Secondary分支，只加入 repeat-state reset。独立静态审查未发现 P1/P2；19个当前主线关键函数与cb5保持一致，本批18个语义/offset函数与原保全差异一致。随后固定对齐到9904a2534（detached-secondary测试/文档增量），本批产品diff未改变；保留023c059ef的重放前stash。最后固定对齐到5dccf3e03（sole-media启动整合），本批ASS/配色产品源码没有上游冲突；保留08112888e的重放前stash。本批不再追逐新的并行主线变化；仍无GUI启动授权。
### 原5dcc功能候选离线组合结果

- 最终候选为5dccf3e03加本批ASS与配色增量，Windows x64 RelWithDebInfo，shipping AUTOMATION_TRIAL=OFF、既有runtime adapters。独立10分钟窗口在固定截止前结束；configure 33.984秒、七target构建411.405秒均exit 0：aegisub_gacui_host、aegisub_gacui_workspace_layout、aegisub_gacui_video_surface、AegisubGac、gacui-editor-smoke、gtest-run、gacui-preferences-options-e2e。
- 一次无过滤test-aegisub exit 0、49.396秒；非空XML独立统计为2965项／295 suites，2929 passed、36 skipped、0 failure/error，subtitle_edit_ops 58/58。原7052的2919/36和9904的2927/36各自保留，不混为同一版本。
- 最终headless editor colors为8/0/0，既有grid colors为10/0/0；它们证明配置读写/重启与全局Restore契约，不是ASS输入接线或GUI呈现验收。source与HEAD在各stage前后保持不变。
- 本批八个changed cpp的手工clang-tidy在9904冻结源完成parse：四个full-config、四个30秒timeout后唯一subset；新增/未归因owned modernize/performance均0。5dcc未改这些产品TU；最终修正的options E2E另外一次full-config 12.954秒完成、无新增m/p。独立DB仍来自9904/TRIAL=ON，不宣称shipping OFF full-config warning-clean或完整路径分析完成。
- 最终收据根为build-dir/artifacts/ass-editor-semantics/mainline-theme-integration/final-5dcc；静态分别为同根的static与static-grid-oracle-followup。配色process artifacts使用短根build-dir/ec5d与build-dir/gc5d。此前编译失败、监督错误、过期窗口、path-too-long和grid旧oracle失败均保留于各自原目录。

四项ASS GUI场景仍为CompileOnly/NotRun；没有运行GUI宿主、旧native runner、截图、真实IME、UIA或CDB。没有新增输入性能或像素主题结论，Linux/macOS实际行为、恢复/intake与新输入的GUI组合继续未覆盖。

## 正式合回主树（2026-10-22）

本批从ec4fdcb13合入071bed3d1／37136c4b7，保留现有history、draft、selection、rebind、recovery以及新主线Matroska启动／视频布局owner。上文5dcc结果仍属于原功能worktree，不转移为当前主树验收。主树构建发现的editor-smoke链接依赖缺口、最小target修正及本次实际验证范围集中见[正式整合记录](gacui-editor-colors.md#正式主树整合2026-10-22)。旧失败与耗尽预算不覆盖；ASS四个GUI场景、Preferences Restore实际GUI、恢复组合、IME及其他平台仍须独立区分，不因merge或console测试升级为已验收。

主树六个Gac target真实构建通过；普通用户上下文完整test-aegisub为2944 passed／22 skipped／0 failed（2966项／295 suites），shared helper58/58，editor/grid headless为8/0/0与10/0/0。该target复用此前成功构建且绑定当前非Gac source的binary，不是fresh-build全部wx对象；首轮受限上下文51失败、重复构建Partial与headless启动前逾期拒绝全部另存，详见正式整合记录，不重写历史。
