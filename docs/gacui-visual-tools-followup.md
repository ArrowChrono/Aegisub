# GacUI visual tools：Geometry Linking、Motion Track 与设置收尾

## 当前状态

2026-11-11，Measure 之后的 Geometry Linking、Motion Track、外观设置和
detached 命令接入已完成本页限定的验收。最终 Visual 三种配置各 58 项、Motion
六项和同一工作区连续组合 16 项全部通过，源码与执行产物已有对应收据。
这些结果不代表所有模型、平台、设置组合或整个 GUI 迁移均已验收。

Measure 宿主提交为 Gac `f094a1aa1`，共享基线为 Gac `5c43fe73c`／exp
`eaf86bf138`。用户明确接受的 Measure Best Fit Draw／Combined 超限仍见
[Measure 记录](gacui-measure-port.md)；本批没有借用或扩大该性能例外。
共享功能先在 exp 提交为 `3688e575e`（Geometry）和 `c31845f3d`（Motion ROI）；
对应的 Gac 共享提交为 `e79eff170` 和 `cc98b4201`。Gac 宿主通过当前共享适配层
以及 XML／草稿所有权接入这些功能，本页随宿主接入交付。

| 层次 | 当前实现 | 验收状态 |
|---|---|---|
| Geometry Linking 共享规划与 wx 消费 | 源快照、姿态验证、逐行仿射、整批拒绝；wx 委托共享实现 | 共享单测及 wx libass 46 场景通过 |
| Geometry Linking Gac | 会话开关、纵排工具栏、四种工具及 Nudge／Normalize 规划 | 三种 Visual 配置及同工作区纵排／独立开关组合通过 |
| Motion Track 共享 ROI／preview | ROI 命中、编辑、投影、不可变绘制及 plan ghost，共享给两宿主 | 单测、wx 行为 10/10、RGB 14/14、性能 6/6 通过 |
| Motion Track Gac | modeless 对话框、worker 作业、取消／Continue、预览、应用／导出及宿主重绑 | 最终 source-bound native 六场景和 workspace 入口／宿主重绑组合通过 |
| Visual Preferences | Autohide、六项颜色、shaded alpha，沿用既有键名 | 12 个跨进程阶段及 11 个原生场景通过 |
| Autohide／颜色／alpha 消费 | 不可变 active overlay 可见性、guide 保留、空闲刷新 | 三种 Visual 配置的像素／capture／guide 生命周期场景通过 |
| detached 编辑命令 | 真实输入 owner 的共享编辑命令准入与执行 | 非菜单路由、实际 owner 准入及 pending Final 的原生组合通过 |

详细过程和全部失败保留在仓库相对目录 `artifacts/visual-tools-followup`；
此目录是运行证据，不代替下述配置、版本及未覆盖范围。

## Geometry Linking

开关由宿主会话拥有，默认关闭，主工具切换时保留，不写入持久化配置。
支持 Drag、Rotate Z、Rotate XY、Scale；Cross、Shear、Clip、Vector Clip、
Measure 和 Motion Track 不参与。工具栏保持纵排，开关与 mode 选择分开。
捕获期间按钮保持 enabled／checked，调用被忽略；命令路由不得先 Finish 再检查开关。

共享 [`visual_geometry_link`](../src/visual_geometry_link.h) 的 Snapshot 拥有
原 AssDialogue、有效姿态、准备好的 clip/org 和源验证结果，Plan 一次返回整批
`VisualTextEdit` 或本地化错误。原 AssDialogue 的复制构造会生成新 Id，Snapshot
显式保留原 Id／Row。样式只在捕获时读取，不保留借用；每次更新从原快照计算。

| 编辑 | 主参数与附属几何契约 |
|---|---|
| 静态位置拖动／Drag 双击 | 相同脚本 delta 平移已有 org 和 clip；双击平移完整 move 轨迹并保留时间 |
| move 单端点 | 有 org 或 clip 时拒绝；没有附属几何时保留普通端点／时间行为 |
| Z／Scale／Nudge | 保留原主参数赋值规则，每行 clip 按自己的 before→after 姿态变换 |
| Normalize | 每行保持自身比例，不用 active 比例覆盖其他 selected |
| org 编辑 | clip 跟随真实文本姿态变化，不简单按 org 位移平移；无旋转时 clip 可以不动 |
| XY | 有 clip 的 perspective 编辑拒绝；没有 clip 时普通 XY 仍可用 |

仿射模型保持 Z rotation、nonuniform scale、static shear、org/pos 关系及
PlayRes/LayoutRes 比例。矩形／vector、clip/iclip polarity、曲线命令、空 clip、
多 clip precedence 和 decimal renderer 兼容规则仍由既有 prepared geometry
拥有，完整限制见 [wx Geometry Linking 契约](visual-tools-geometry-linking.md)。
animated geometry、含糊源姿态、不可证明的隐式锚点、非正 scale、singular shear
等在实际需要联动时拒绝，不能因为开关打开就阻止无附属几何的普通编辑。

Controller 的 Pointer、Nudge、Normalize 先规划所有 selected，再发布文本和
active-only overlay。失败保留上次有效 draft／图形；回起点恢复原 bytes。
Nudge burst 保留原源快照，目标值从当前 draft 读取，防止 clip 重复累积。
DoubleClick 必须在 controller 恢复原 double-click selection 后、变更前捕获源，
否则第一击收窄选区会遗漏隐藏或第二个 selected。Gac 实际 native 序列为
Press→Release→Press→DoubleClick→Release，不能只测 wx 型
Press→Release→DoubleClick。旧 controller 在第二次 Press 覆盖已保存选区；
本批按实际 release/recognized double-click 生命周期修复，四个回归用例先于
实现编写。最终 Controller 95 项包含这四个回归且全部通过，Gac native 已覆盖
完整双击序列与隐藏选中行。引入问题的提交是 `cce3f883c2e`。

Gac 保留 draft、revision、实际 drawn snapshot 和 Final 提交边界；wx 保留 live
commit 与合并历史。Gac 拒绝原因由宿主 activity 状态呈现，不在 mutation 回调里
打开 modal；新增状态行不得在 capture／preview／Final 期间改变 viewport。
wx 仍按既有契约在 release 后显示完整 warning。两端错误 UI 不完全相同。

## Motion Track

共享 [`visual_tool_motion_track_shared`](../src/visual_tool_motion_track_shared.h)
拥有 ROI frame identity、storage/canvas 映射、命中优先级、创建／移动／resize、
投影 pose、轨迹／ghost 绘制及 `BuildPlanPreview`。手势开始冻结 pose；
终点即使没有中间 Move 也必须处理。capture loss 保留已发布的 ROI 编辑；
源替换和非法映射退休交互，不捏造新的终点。

Gac 对话框使用 XML/EazyLayout，复用 NumericSpinner、进度窗口和文件服务。
已有方向、四种模型、template refresh、Compact/Exact、误差、精度、平滑、
Stabilize、边框／阴影／blur 增长、fad、preview、Analyze、Apply、Export 和
Close 均有实际消费者。禁用字段保留草稿，校验只约束该模型实际消费的值；
例如非 Translation 模型不因被禁用的 Smooth 非法草稿阻止 Analyze。
实际作业、原生 ROI 和终态／历史的验收范围见下方六个具名场景。

VideoSession 的 typed 作业绑定 job/source/timing/target 身份；worker 独占 mutable
tracking session 和 provider，使用 raw batch，不把 UI AssFile 或借用 frame view
交给后台。Cancel 后 busy 保留到真正 terminal；Continue 需要完整源身份、模型、
方向、domain、anchor 和 epoch 匹配。同步 Notify 可重新进入源关闭／reset，
terminal 在 Notify 后还须重新验证身份，不能发布旧成功结果。

文档 bridge 捕获 Analyze 原始 selected source，计划和重复 Apply 从同一基线计算。
成功 Apply 重建行、保留无关 metadata／extradata、重映射受影响折叠边界、选择
全部输出，并记录一次结构／时间／文字历史。确认之后重新核对 full document
revision、capture identity、source/timecodes；选择变化也可能推进 revision，
不可静默改换目标。Compact→Exact 不二次叠加之前写回的变换。

modeless 对话框和 ROI 使用实际 drawn frame；换帧、源、viewport、owner 退休旧
capture。切换主工具可以保留窗口；显式 Show 重新附着 overlay，普通 owner
重绑不擅自切回 Motion。Busy Close 请求取消并等待 terminal；宿主销毁先退休
overlay callback，再 Close／Shutdown／join，避免 native surface 已销毁后发布。
Analyze 先调用实际 playback owner 的 stop，再做准入和源捕获。

既有共享 `MotionTrackApplySource`（`2913f462262`）并未证明对分配或 commit callback
异常提供完整事务强保证：部分容器增长／回调发生在事件列表变更后。本批未做
allocation-failure injection，未观察到该类运行失败；普通成功 Apply 的证据不能
被描述为异常安全已验证。此既有边界独立记录，不混入本次移植的成功声明。

2026-11-12 后续已复现上述分配失败及历史准备异常，并按 exp-first 引入
prepare/install/publish 边界；这段是移植阶段的历史结论，不再代表当前全部证据。
当前修复、逐点故障注入及仍未闭环的 wx UI 行借用边界，见
[Motion 专项验收](gacui-motion-acceptance.md#apply-transaction-and-render-follow-up-2026-11-12)。
提交后 observer 失败不等于可回滚，也不能普通重试 Apply。

## 设置、外观和 detached 路由

八项 Visual Preferences 为 Autohide、六项 RGB（primary/secondary lines、
primary/secondary highlights、Perspective invalid line/handle）及 shaded alpha。
已有默认值及键名不变，alpha 为 0..1。草稿只在 Apply/OK 时持久化；Cancel、
Restore No/Yes、reopen、picker Cancel 和配置精确差异均有独立验收。
Perspective／Nudge／坐标字号既有设置继续保持，不恢复 Skia visual 配置。

Autohide 只隐藏 active overlay，不改 toolbar 布局，session guides 的线与标签
继续显示。捕获期间移出画布保留当前几何；idle Leave 隐藏，reenter 等新的可见
snapshot 实际 drawn 后才允许编辑。隐藏 wrapper 仍保留 context，使 Final 可以
正常结束；不能通过 hidden 几何命中。颜色和 alpha 变化主动刷新空闲 snapshot。

detached Ctrl+Z/Y 不是本批新发现的普遍缺失。`070e221cadb` 已把 XML 编辑菜单
命令镜像到媒体表，普通 Undo/Redo 因此已有路径。真实基线失败是
`grid/tag/cycle_hiding` 已注册且 enabled、却没有媒体表条目；另外镜像 grid-only
操作直接 ExecuteCommand 会绕过真实 owner 的焦点准入。
修复让 main/detached 共用 `ExecuteShortcutCommand(name, info, key_owner)`，
保留 Visual→Video/Default→GacUI 优先级、repeat、grid/body/text/modal 门控，
unknown 命令继续走原 fallback，不把 detached 键伪造为 main 输入。

另一个已定位的状态所有权问题是 RebindWindow→DismissChoice 隐藏残留 Cancelled
activity；后续 Final Notify 又显示 18px 状态行，真实 viewport 变化清掉 queued
Reset。修复在 activity 拥有层停止让 choice 清理改写无关状态，不保留跨真实
viewport 失效的待执行几何命令。其原始三次失败保留；随后第四次才进入并复现
上述非菜单执行缺口。最终工作区第八次通过全部 16 项，涵盖真实 owner、
自定义 context 优先级、草稿焦点／modal 门控和 Nudge→Undo 单次 Final。

## 已完成验证

配置均为 Windows x64 RelWithDebInfo，保留各构建目录的现有选项。最终共享单测
已在 tidy 修正后重建；GUI／性能绑定实际 candidate，不用旧运行替代当前版本。

| 范围 | 实际结果／关键测试 |
|---|---|
| Gac 分支完整 C++ | 3182 cases／309 suites，3160 passed、22 skipped、0 failed/errors/disabled；完整 JSON 与进程 exit 0 收据已核对 |
| exp 完整 C++ | 3046 cases／297 suites，3044 passed、2 skipped、0 failed/errors/disabled；最终完整运行 exit 0 |
| Geometry 新单测 | 9/9；`affine_uses_source_pose_and_never_accumulates_preview`、`layout_aspect_and_origin_change_follow_the_text_transform`、`later_rejection_returns_no_partial_selected_edits` 等 |
| Controller 既有与新增 | 95/95；含 `planned_xy_rejection_keeps_selected_draft_and_unselected_active_overlay`、`planned_scale_return_to_start_restores_exact_source_without_inherited_tags`、`linked_scale_commands_reuse_burst_source_and_reject_without_partial_drafts` |
| Motion shared | 14/14；含 `move_and_crossing_resize_use_last_release_point`、`capture_loss_preserves_live_roi_and_ignores_later_release`、`plan_preview_keeps_covered_knots_and_last_covered_endpoint` |
| wx Geometry libass | 原 46/46 场景，各运行一次，无重试；191 ASS、74 个真实帧导出、20 个拒绝场景、30 条捕获开关记录；Scale 独立 expected ASS 为 0 像素差异 |
| Preferences 跨进程 | 四组各三阶段，共 12/12；VisualAppearance、CoordinateFont、VisualNudge、Perspective 的 Apply／reopen/reset／restored reopen |
| Preferences native | 11/11，normal_exit=true；`VisualAppearanceApplyExactlyEightKeys`、`VisualAppearanceReopenRestoredPaletteAndOwner` 等完整案例见下方证据 |
| Motion native | 最终 attempt 10 完整 6/6，精确 manifest 顺序且无重复；exit 0、无 timeout，video/window/runtime 清理均为 1 |
| Visual native | 普通 OpenGL、强制 compatibility OpenGL、实际 libplacebo 各 58/58；精确 manifest、exit 0、无 timeout，含 Geometry 10 项及外观四项 |
| 工作区连续组合 | attempt 8 完整 16/16，exit 0、无 timeout、cleanup PASS；含 Geometry 纵排、Motion modeless close→detach→rebind 和 detached 编辑命令 |
| 发布目标 | `AegisubGac` 和 wx `Aegisub` 均以各自现有 RelWithDebInfo 配置构建成功，exit 0；构建不替代上列行为验证 |

完整 C++ 结果绑定双击修复后的 production 源码；随后仅把回归 fixture 的枚举
底层类型显式设为 `uint8_t`，最终又执行 Controller 95 项且全部通过。
旧 3178／91 和 exp 3042 的结果保留为历史，不能冒充这次最终执行。

| Motion native 精确 PASS 名 | 实际观测 |
|---|---|
| `MotionTrackNativeRoiUsesDrawnFrameAndPreservesCaptureLossEdits` | 原生终点、移动和 capture loss 保留精确 ROI；无字幕／历史变更 |
| `MotionTrackNativeAnalyzeRunsFourModelsWithoutSubtitleMutation` | 四模型各 34 个 OK samples，真实 Y4M translation fixture；posed ROI 和禁用 Smooth 草稿边界通过 |
| `MotionTrackNativeCancelContinueKeepsJobAndCommittedPrefix` | 最终原生取消保留 14 个 OK Homography samples；Continue 在同一 source/target/seed 下完成 34 个 |
| `MotionTrackNativeCompactExactReapplyPreservesOriginalsAndHistory` | preview 像素、原生导出、Compact→Exact 原始基线、全部输出行选择和首行 active、折叠／extradata、Save/reopen 和两次 Undo/Redo |
| `MotionTrackNativeStaleSourceTimingAndRowsRejectApply` | comment-only fallback-active、替换行/timecodes/video 拒绝旧结果且不变更历史 |
| `MotionTrackNativeDialogOptionsAndReattachFollowCurrentHost` | busy close 取消后等 terminal、同进程 reopen、当前 parent、inactive close 不改变所选主工具 |

Exact 原始输出有 64 个 actor/frame 验算记录、最大 x/y 误差均 0（原上限每轴 0.85），
保存的 69 个 events 包括覆盖外保留的原文 tails。四模型使用同一个纯平移纹理，
不证明非平移模型的完整精度。最终第十次运行前的 build14 收据已记录 fixture
`48516bfd`、controller `63ac53df` 和 EXE `3AED575F` 的关键指纹，均与最终验收
产物对应；第九次缺少精确 build10 fixture 绑定的历史限制不被抹除。
提交前仅对 Motion fixture 修正两处缩进／换行，形成 `c665d0b1`，断言、manifest
和产品逻辑均未改变。原执行源码／EXE、精确格式差异及对应收据保留在
`resume/motion-attempt10-tested` 和 `resume/motion-format-only.json`。格式化后已
重建 target 并刷新 clang-tidy，但未突破 10 次硬上限再跑原生套件；不把新 EXE
指纹写成第十次运行的身份。

共享/Gac 的 22 skips 为 17 个本环境不可用 xy-VSFilter、3 个不可用 AviSynth、一个
Unix-only case 和一个启用 Skia 后不适用的 unavailable-backend negative case；
exp 的两个 skips 为后两项。不能据此宣布每个 renderer/runtime 组合通过。

wx Motion ROI 比较为同基线/fixture/libass/OpenGL：每 workload 16 warmups 后
192 samples，保留全部样本和额外静止 Draw。行为 10/10、实际 viewport RGB
14/14 一致；冻结上限未改，六项均通过：

| Workload | Metric P95 ms | Reference | Candidate | Cap |
|---|---|---:|---:|---:|
| Idle | LiveToolDraw | 0.2937 | 0.2505 | 0.32307 |
| Idle | OverlayCombined | 0.3241 | 0.2850 | 0.35651 |
| Idle | Frame | 16.6218 | 16.6134 | 18.28398 |
| Captured move | LiveToolDraw | 0.7184 | 0.7232 | 0.79024 |
| Captured move | OverlayCombined | 0.7593 | 0.7734 | 0.83523 |
| Captured move | Frame | 16.2029 | 16.1829 | 17.82319 |

这不是 Geometry Linking 或 Gac Motion 的性能测量，也没有覆盖 tracked projective
ROI、ghost、轨迹、NCC/lost 标签的成本。独立 Prepare/Finish 成本不可由现有 trace
分离，不能由 throughput 推导外部输入延迟。

## 失败保留与验收边界

- Visual 前三次普通配置失败均保留：新增 appearance witness 缺 perspective batch、
  native 双击第二次 Press 丢失原选区、诊断标题拉宽 native 窗口后破坏固定 viewport
  前提。分别在观测／共享 controller／fixture 布局拥有层修正，未放宽精确 ASS
  断言。第四次普通配置及后续两个 backend 角色才分别完整通过 58 项。
- Motion 前八次失败或未完成、以及第九次通过均保留。CDB 定位的 fixture 未分发
  WM_CLOSE 与产品 teardown callback 次序问题在各自拥有层修复；其后纠正
  SDK/visual capture 混淆、actual-drawn 准入、AssDialogue 复制改 Id 和 Exact
  oracle 错用 END。最终第十次通过已绑定源码，原 180/210 秒上限和数值断言不变；
  累计达到硬上限 10，不再启动该原生套件。
- detached 前七次记录保留。第七次已通过 14 项，随后宿主重绑组合把 Motion 关闭后的
  Cross 空 overlay 误当成尚未 ready；fixture 改按实际 mode 区分正快照与清空快照。
  第八次通过全部 16 项，composition 10 秒、suite 90 秒、supervisor 120 秒均未增大。
  普通 Undo/Redo 原已有路径；本批新增验收的是非菜单 executor、真实 owner、
  自定义 context、草稿焦点／modal 门控及连续宿主切换。
- Preferences 前两次失败分别来自新 fixture 的重叠 NumericSample 控件、Restore
  后仍使用旧 palette sentinel 的 oracle；第三次经显式追加预算通过，失败没有删除。
- 共享构建的 Motion 格式参数类型、测试 Vector2D 重载失败和 focused launcher
  空 GTEST shard 发现失败均保留。exp 最终完整运行前的额外启动及其来源错误见
  `exp-final-controller-validation.md`，只以最终 source-bound 结果验收。
- wx ROI 原始 harness/DPI/图像观测失败保留；修正后参考／候选按冻结角色执行。
  没有 timing retry，没有把 Measure 已接受的超限挪作本批豁免。
- 最终 clang-tidy 覆盖当前 31 个 Gac／共享 CPP，31 个 exit 0，源码收据无失配、
  parser error 为 0，无新增 modernize/performance findings；既有 readability 和
  initializer 建议仍保留，不称为零告警。exp 四个 host CPP 独立检查，六个完全
  相同的共享 CPP 复用匹配 Git blob 的结果，不混算为 Gac 的 31 项。
- 本批 Linux/macOS、CSRI Geometry、物理输入到呈现延迟和 UIA 验证未覆盖。
  当前 GUI 证据来自 AutomationService 与私有桌面的 native IO。同一 profile、
  document、进程的工作区连续组合已单独通过；Motion 的真实 playback/audio clock
  和 fresh-process 设置重载仍未覆盖，不与 Preferences 的跨进程验证混同。

主要证据索引（均位于 `artifacts/visual-tools-followup`）：
`final-controller-validation/summary.json`、`controller-enum-validation/summary.json`、
`exp-final-controller-validation.md`、`geometry-wx-report.md`、`wx-candidate-report.md`、
`preferences-native-report.md`、`motion-independent-review.md`、`motion-debug-report.md`、
`motion-native-report.md`、`motion-native-verification.json`、`geometry-double-click-fix-report.md`、
`detached-route-fix-report.md`、`tidy/summary.json`、`resume/final-native-verification.json`、
`resume/shipping-build.json`、`resume/wx-shipping-build.json`、`resume/motion-format-only.json`、`resume/integration-review.md`。
原始执行收据与失败没有因更新本页而重写。

后续范围更新（2026-11-11）：Motion 的完整设置 fresh-process 重载，以及实际
PlaybackController／AudioSession 配合确定性 SilentPlayer 的 Analyze 时钟退役组合
已另行通过；不是物理音频设备验收。另补 Similarity Exact 的独立 Apply→ASS 保存／
重读通道精度 0/2/6。原批次证据和限制不变，完整精度及平台边界见
[后续专项记录](gacui-motion-acceptance.md)。

同日后续精度矩阵：另补 Compact VFR／完整失败保持、Affine／Homography 的独立保存重读角点精度及双目标原子拒绝恢复；相关选集28/28、完整 C++ 3055通过／12跳过／0失败。仅新增测试，无生产精度行为修复；数值合同、实际覆盖和剩余边界见上述专项记录。

2026-11-12 专项补充：Motion Apply 的 prepare／install／publish 已通过空／已有历史
全量受控分配故障，以及提交后 observer／重入 ClearSource 故障。wx 各宿主在替换前
退休行借用，正常 Undo／文档加载恢复；Gac 分支独立 visual adapter 额外清理其 raw
map，并按当前文档行成员关系投射选区，修复 CDB 确认的 Undo 旧 ID 越界终止。
根分支 7 个真实 FrameMain 场景通过；独立真实 affine／homography 跟踪、保存重载和
drawn 2 项，以及 drawing／正反 clip／普通文字 libass 12 项（44 帧）通过。原始失败
和验证边界保留在 [专项记录](gacui-motion-acceptance.md)，不宣称完整 ASS／字体、
所有输入模式、Skia 实际交互或其他平台均已覆盖。
