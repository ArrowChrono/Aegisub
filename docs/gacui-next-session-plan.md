# Gac 整合后的当前计划与下一 session

## 1. 当前基线与实际整合范围（2026-10-26）

这是当前行动计划；[迁移台账](gacui-migration-ledger.md)仍拥有整体能力分类。四份只读专题继续固定在原调查 baseline，不能把历史报告行号当当前源码行号。

| 身份 | 提交与意义 |
| --- | --- |
| 原只读调查 | `1106cef1f1e0acd052b0cc5f46ea2f2801e65e09`；baseline `9a7c4b4179607b57f6ab3e0120765bf868c83339`；[四专题索引](investigations/gac-2026-10-26-baseline-9a7c4b4/README.md) |
| NumericSpinner 最终 Gac 基线 | `fd8bace5c0f556e6510d5e71ecac51c441063bbc`，连同其前置 `4b594c3e0`、`2894297aa`、`678a749aa`；不是未提交草稿 |
| A 的 exp-first 修复 | `7b2737f2819c5000d5f2494d47eeb9e8f9968078`，用户已选择 P1+W1，不再等待该政策决定 |
| Gac 对应移植 | `a83fcaa925cb008b7982c2eb2a144e8a88dbed2a`，完整 cherry-pick，带原提交来源；没有合入整条 exp 或覆盖七个文件快照 |
| 调查分支合并 | `f02592d5baefbfccd5c7baa33ecbaf6aab09bb3c`，将 `agent/gac-readonly-abcd` 合入以上 Gac-based 整合线；没有重写调查提交 |

本轮整合在独立 worktree 准备，再以 fast-forward 更新目标 `exp-probe-gac`。不改 exp 分支、不 push、不 stash/reset/clean 原工作区。六项既有 dirty 保持独立，不包含在整合提交中；实际收尾状态以交付核对为准。

自动合并仅对 `CMakeLists.test.txt` 的新测试源和 `ass_io_core.cpp` 的 writer hunk做了局部适配，无人工源码冲突解决。主代理核对了七文件差异，Gac reader 的 stop_token/取消检查、CMake host guard/现有测试及链接拆分仍保留。未改变 NumericSpinner、Gac 保存宿主或 ExportDialog 的接受时机。

**本轮执行的是 Git 整合、源码/历史与已有结果读取、文档整理。构建、测试、GUI/native/CDB、插件/.NET启动、网络、下载和依赖安装均未执行。下面历史结果不等于合入后结果。**

## 2. 证据分层：实现与验收不能合并措辞

| 工作线 | 当前实现状态 | 既有证据与本轮未覆盖 |
| --- | --- | --- |
| NumericSpinner / UI-06 数值步进子项 | 已交付，当前整合保留 | `docs/gacui-numeric-metadata-spinners.md` 与 `artifacts/gac-numeric-spinner-20261026/{validation-summary,final-delivery}.json`：Windows x64 RelWithDebInfo / DPI120；editor129、style12、workspace64、Preferences14组、Margin22组；完整C++2993=2971通过+22跳过；A3/I1通过，失败A1/A2保留。这里仅复核已有收据，不重新运行；其focused3/3、composition1/2不是可转借预算 |
| LUA-05 / A P1+W1 | exp 已修复，Gac 源码已整合 | exp 工作树内 `build-dir/artifacts/lua05/validation-summary.json` 与三份 XML 已按字段/用例数复核：红基线25项/15失败；最终相关36/36；完整2860=2858通过+2跳过。原构建停滞及后续结果保留。**整合后 Gac build/直接测试/完整C++/真实 Export→Save→关闭重开全部未运行** |
| PREF-04 / C endpoint underline | 仍缺有限 Gac consumer，是下一项唯一新产品能力 | 已对 `fd8bace5c` 重查：adapter/Preferences/共享分类未被 NumericSpinner 改动，host仅行号移动；stock gitlink仍为 `1351fc7fba67c467a058023a58abff1d1f4f6a83`。本轮未实施 |
| EDIT-14 / B | selection drag 已有；内部文本 move/copy/preview 缺接入；完整stock-only取消合同受阻 | [B报告](investigations/gac-2026-10-26-baseline-9a7c4b4/B-edit14-text-drag.md)的capture-loss/retirement边界不因 NumericSpinner 或 A 修复消失；不实施，不猜 offset，不造第二引擎 |
| LUA-04 / D Plugin Bridge | **用户明确延后，不实施** | [D报告](investigations/gac-2026-10-26-baseline-9a7c4b4/D-lua04-plugin-bridge.md)只保留依赖图；不再把首批CoreCLR/Native/UI切片选择作为当前待办，不抽新Host framework，不删wx guard |

A 的历史根因仍为 `9c7119fdc29cf2bb306e8684d280cfe7ee78bd96`。当前范围是普通 ASS project 输出既有 map、精确剥一处分隔空格、Lua字符串拥有层保护尾空白；ASS Export/core facade默认排除项目metadata，reader/global codec/typed acceptance/Save门禁/dirty/autosave/macro持久化不变。settings-only不会因此获得自动保存保证。详见[共享Memory](../.github/Memories/lua-export-settings-persistence.md)。

## 3. 整体排期与停止线

1. **P0：先验证当前整合版本，而不是再实现 A。** 下一 session 开始先构建Gac与必要测试target，执行相关及完整C++，检查新增Lua测试确实被发现/执行。失败先归因：整合引入的拥有层问题在其层解决，共享既有bug先exp；禁止删测试/改guard/吞错误求绿。P0不通过，不开始C产品改动或GUI结论。
2. **P1：唯一新能力 C——普通 ASS cubic endpoint underline。** 完成现有bool的run projection、局部option refresh和既有Preferences pending接线；不重做syntax foreground/theme，不改共享lexer/SDK。以纯样式不改source/history/drafts为验收核心。
3. **P2：在同一整合版本补有限 Gac 工作流证据。** focused分别覆盖A的真实Export参数磁盘重开、C的样式/Preferences；composition把它们与已经交付的NumericSpinner/现有正文工具组合。模块历史通过不等于本轮同会话组合通过。副本/recovery若本轮未覆盖，明确留下对应子项，不因此制造无限验收任务。
4. **继续停止：** Plugin Bridge已延后；GAC-EDITOR-MARKER-001继续搁置；EDIT-14完整stock-only受阻；swatch/karaoke/advanced visual/ZIP/ASSDraw不升级为实施；Lua Workspace/LuaLS、updater、额外平台/可访问性/发布义务仍按台账独立排期，不混入C。
5. **不重复立项：** NumericSpinner、已有calltip/spelling/thesaurus、syntax foreground/theme、Margin Step、Grid/CPS/字符计数、ASS块步进等已交付消费者；不按disabled数量或旧批次编号算完成度。默认host切换、wx退役及全部release gates均未关闭。

A共享修复已完成，不再要求用户重复选择P1/P2或W1/W2。当前无需为C另作语义决定：wx的syntax-off合同已有。B若将来恢复需独立选择SDK或明确平台范围；D只在用户重新指定优先级后再谈切片/外部材料。

## 4. C 最小 ownership 与 NumericSpinner 不变量

- `src/ui/gacui/ass_syntax_style.h/.cpp`：显式传入端点下划线bool，处理既有EndpointX/Y；保留spelling、foreground、Unicode/paragraph和history。不要让通用投影读全局config。
- `src/ui/gacui/editor_window.cpp`：scoped subscription与 `syntax_enabled && endpoint_option`，仅刷新body syntax；不调用全量RefreshRows，不ApplyDraft，不改metadata广播目标。
- `src/ui/gacui/preferences_options.h/.cpp`、`preferences_dialog.h/.cpp`、`resources/preferences.xml`及正常资源生成产物：只接既有key的typed baseline/pending/capture/read/write/reset；按真实binding而非preview编号定位，i18n沿现有机制。
- `tests/smoke/gacui_editor_smoke.cpp`及必要Preferences/真实入口fixture：只填真实行为缺口，新增必要测试先写再实现。新版本投影case在 `AssSyntaxProjectionPreservesNativeHistoryAndUnicodeRanges` 附近，不依赖旧行号。
- 不应修改 `workspace.xml`、`integer_spinner.xml`、`workspace_layout.*`、NumericSpinner request API、metadata写入算法或vendor；若看似需要，先停止解释范围变化。

NumericSpinner最终合同必须沿用，尤其：

- `+0042`完整可解析输入已经提交42，但raw/caret保留；不能当作未提交numeric草稿。空/非法/int32 overflow仍留草稿；可解析字段越界先clamp。
- 纯style/Preferences变化必须保留raw numeric/caret、Actor/Effect/invalid timing等其他草稿和精确全局history。
- 成功显式mouse/key step/Enter本来使用AllFields/full-refresh边界；不能错误要求其总保留timing草稿。先完成step，再建立需要被style变化保留的草稿，分开比较。
- metadata是selected-only，普通正文是selected＋active；样式不应触发任一广播。active值相同不证明所有selected目标no-op。
- modal退出后重取fresh controls/focus；intrinsic minimum、allocation、requested splitter height不得因新样式倒退，不用补像素或改窗口下限求通过。

独立literal：`你😀{\p1}m 0 0 b 10 20 30 40 50 60{\p0}尾`。Endpoint X=`50 `：bytes[32,35)、UTF16[28,31)；Y=`60`：bytes[35,37)、UTF16[31,33)；相邻control Y=`40`：bytes[29,31)、UTF16[25,27)，不得被装饰。expected不能由被测lexer/projection生成。endpoint-off且syntax仍on时移除旧端点装饰并保留独立spelling underline；syntax-off沿既有syntax/spelling门控移除相应样式；专用Restore Editor Theme Colors仅恢复既有15色，不暗改此bool。

## 5. 下一 session 完整 prompt

以下是待用户复制发送的新任务模板，不是本轮已执行命令或转借旧预算。模板建议的新GUI预算为focused最多2次、composition最多1次；若用户发送时另有限制，以其新授权为准。

```text
请在已整合的 Aegisub Gac exp-probe-gac 上持续完成一个有限批次：先验证当前整合基线，再实施唯一新能力“普通ASS曲线端点下划线”，最后做有界的同会话组合验收与原子提交。不要重做A共享修复，不实现Plugin Bridge或文本DnD。

一、先核对版本与隔离
- 先读AGENTS.md、相关Memories、docs/gacui-next-session-plan.md、迁移台账、numeric-metadata-spinners专题、共享lua-export-settings-persistence Memory及只读C/A报告。旧调查固定9a7c4b4，不是当前源码快照。
- 当前Gac应包含NumericSpinner fd8bace5c0f556e6510d5e71ecac51c441063bbc、exp P1+W1 7b2737f2819c5000d5f2494d47eeb9e8f9968078的Gac移植a83fcaa925cb008b7982c2eb2a144e8a88dbed2a，以及调查merge f02592d5baefbfccd5c7baa33ecbaf6aab09bb3c和本计划。核对实际HEAD及增量；有后续提交就按符号/hunk reconcile，不覆盖旧整份文件。
- 优先使用从当前Gac HEAD建立的干净独立worktree，协调共享vendor/构建/GUI资源。原worktree六项dirty：docs/gacui-editor-colors.md、docs/gacui-shared-editor-evidence-archive.md、docs/gacui-host-probe.md、docs/gacui-shared-editor-design.md、docs/wx-ui-reference-report.md、tests/smoke/gacui_entry_request_rename_http_scenario.ps1；不得复制、stash、reset、clean、暂存或提交。实际dirty若增加也保护，不猜测归属。
- 不改exp历史、不push；不下载/安装依赖，不访问生产网络端点，不改共享vendor/生成Import。不运行CDB或新增native诊断/特殊native输入；GUI只使用AutomationService与已核对的既有最小owned-native handling。无可用依赖时报告阻塞，不自动安装。

二、P0整合基线先行
- 按仓库既有配置构建受影响Gac及测试target，运行新增ASS/Lua settings直接测试与完整C++单测；先确认配置实际包含Lua测试，不能用guard排除后报通过。原exp 36/36、2860项及NumericSpinner 2993项都是历史，不是当前基线结果，不预设新增后的测试总数。
- 核对共享writer输出map、parser只剥一个分隔空格、尾空白编码与Export/core无项目输出保留。A已实施，不重新扩大reader/global codec/typed parsing/Save门禁/dirty/autosave/macro范围。
- 保留全部失败。若基线失败，先定位源码/配置/依赖/场景拥有层，不删测试、不放宽断言。整合引入问题在拥有层处理，共享既有bug先exp。基线不稳先停C改动并报告，不以旧产物假装当前通过。

三、唯一新产品范围C
- key：Colour/Subtitle/Syntax/Underline/Drawing Endpoint，沿用bool/default。只有syntax on且该bool true才给共享EndpointX/Y设置underline；syntax off、option off、切行/rebind后清旧装饰。现有spelling underline遵守既有syntax/language/availability门控，foreground/theme不变。
- 只补Gac ass_syntax_style投影参数、EditorWindow scoped option subscription/局部RefreshBodySyntax、既有Preferences typed/pending/capture/read/write/reset/XML接线。投影不读全局config，不造通用装饰框架，不改共享lexer、SDK、文本引擎或NumericSpinner/布局组件。
- 新必要行为测试先写并确认真实失败再实现。独立literal：你😀{\p1}m 0 0 b 10 20 30 40 50 60{\p0}尾；X“50 ” bytes[32,35)/UTF16[28,31)，Y“60” bytes[35,37)/UTF16[31,33)，control Y“40” bytes[29,31)/UTF16[25,27)。X含中间空格；expected不调用被测helper生成。
- 覆盖syntax/option真值矩阵、重复on/off、Unicode/reverse selection、paragraph/text/history事件零增量、既有UndoRedo、spelling按既有门控保持，以及Preferences pending/Cancel/Apply/OK/Restore。专用Restore Editor Theme Colors只恢复原15色。

四、NumericSpinner与真实磁盘往返组合
- 纯style变化必须保留source、selected/active、committed metadata、raw numeric/caret、Actor/Effect/invalid timing等草稿、modified与全局history。
- +0042已live提交42但保留raw，不能当未提交numeric；显式step/Enter成功本来full-refresh，不能强行要求它保留timing草稿。先做step，再重建草稿检查纯样式变化。metadata selected-only与正文selected+active不可混用。
- focused A：真实Export表单成功接受含Unicode/分隔符/尾空白/数值的参数→正常ASS Save/SaveAs→关闭→新进程同profile重开→重建真实表单/再次执行，以手写typed和磁盘literal核对；包含取消/失败不污染accepted设置、无旧文档map偷带，以及ASS Export不输出项目metadata。不是只调用settings测试adapter。副本/recovery未覆盖则明确记录，不制造settings-only自动调度要求。
- focused C：实际Preferences/样式真值矩阵、Cancel/Apply、raw numeric及其他草稿保留、切行/rebind、真实可见绘制，不以run属性存在替代像素验收。
- composition：同profile/document/window/process串联真实numeric mouse/key、步长Preferences、正文块移动/calltip/词菜单、C样式切换、metadata/global UndoRedo、真实A参数项目保存与Export排除、正常关闭和不reseed重启继续编辑。按最终功能自然顺序设计，不要求原生popup允许穿透字符/Save。

五、预算、验证和交付
- 本任务GUI新预算：focused最多2次、composition最多1次；每个场景预先写明不可重置总deadline及独立cleanup期限，超时失败，所有失败保留，不重置计数。达到预算或同一关键假设连续两次修正无果就停止该路径并报告，不自动追加GUI/native权限。
- GUI前完成必要直接验证；最终构建受影响target，运行直接相关测试、完整C++、改动cpp静态分析；新增C++按仓库格式规则。报告实际target/config/平台/DPI及测试发现总数，不把未执行记通过。
- 保存可重复场景、独立literal/typed oracle、完整状态/配置/ASS与必要画面/正常退出收据；只对关键二进制/结果做少量身份核对。文档/fixtures不写本地绝对路径，产物在独立构建或显式artifacts目录。
- 先处理当前批次引入的问题，独立既有问题另记录。按功能/hunk审查，不以测试通过代替需求验收；可委派只读review并由主代理复核。
- 仅提交本批相关文件，具体路径暂存并核对stat。更新台账与专题区分A“整合后实际验证范围”和C“新增消费者”；不借此关闭整个LUA/EDIT-13/PREF-04、release gate或wx退役。Plugin Bridge明确延后；marker、DnD、swatch、karaoke、visual、LuaWorkspace/LuaLS均不扩项。
- 最终报告实际变更、红绿/失败/预算、关键未知、commit与产物位置、原dirty保护结果。不自动合入exp、不push；如要回合Gac主worktree，只在确认无并行写入且不触碰dirty后按获准范围整合。
```

## 6. 本轮收尾口径

本轮可以确认：调查已进入整合历史；P1+W1共享代码已移植到Gac；NumericSpinner最终提交被保留；当前计划与下一prompt已对齐。不能确认：合入后Gac编译/测试/GUI已通过、A完整磁盘UI链已验收、C已实现、B/D已解锁、全部迁移或发布已完成。
