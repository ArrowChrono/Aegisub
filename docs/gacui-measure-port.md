# GacUI Measure 移植

## 当前状态

2026-11-10，Measure 的 Segment 与 Perspective Quad 已完成共享实现和 Gac
接入。**wx Best Fit 的 Draw／Combined 性能门槛未通过，保留为已知性能问题。**
完整 C++、设置持久化、设置窗口、三种渲染配置的原生视频及 workspace 连续操作
已通过；wx 候选行为 10/10、图像 10/10 逐像素一致，但性能结论为失败。
用户于 2026-11-10 明确要求先记录该问题并提交，再推进后续能力。本批按这一
特定例外交付，九个主工具的功能移植为 9/9；原性能失败不改写为通过，
该授权不延伸到 Geometry Linking、Motion Track 或后续渲染改动。

移植起点为 Gac `94bd7babd`、exp `27e9814ba`。wx 捕获期间 Escape 的既有
输入问题先修复并提交 exp `53f60053b`，再合入 Gac `99466ce5d`。
共享功能已同步 exp `eaf86bf138`，并完成候选构建、完整单元测试及静态诊断。
全部失败证据保留；本批的提交授权来自上述用户决定，不借用此前其他批次的例外。

## 工具与共享边界

Measure 主按钮位于 Shear 之后，子工具栏保持**纵排**。两个模式按钮始终可见，
模式专属操作按 wx 顺序显示：

- Segment、Perspective Quad，随后分隔。
- Segment：Clear all guides。
- Perspective：Use Current Subtitle Quad、Fit Text、Best Fit (No Reduction)、
  Fax + Frz Only、Apply Perspective Quad、Clear Target。

Segment 使用 session-only `VisualGuideController`，存储脚本坐标端点、稳定 ID、
选中 ID 和 generation。创建、端点／线段／信息框拖动、Shift 吸附、Delete、
Clear 与取消均不会修改 ASS、标脏或产生字幕历史。已有 guides 在主工具切换、
字幕改写及同视频的字幕重载后继续显示；关闭视频或接受新的视频源 generation
清空它们，进程重启不持久化。上限沿用共享 controller 的 256 条。

Gac 的 Measure 手势拥有独立取消边界。Escape、capture loss、viewport、
帧或工具切换退休当前手势，恢复原 guide／target 或丢弃创建预览；不套用其他
Gac visual tools 的有效草稿 Finish／提交规则。鼠标释放包含最后的释放位置，
不依赖此前存在 Motion。新建 native capture 失败也必须回滚已开始的模型手势，
再由宿主报告原始错误。

Perspective 复用既有 `PerspectiveQuadEditState`、`perspective_*` 求解和 mutation
plan。角点、边中点、中心、Shift 轴锁、Ctrl 对称、Alt 可信边，以及目标创建、
重置和清除只改变临时目标。**只有显式 Apply 修改 active 行**；其他选中行，
包括折叠隐藏的选中源行，保持原文、元数据与选择。Apply 通过现有文档层核对
revision、行 ID、原文和完整来源指纹，只创建一次历史；提交后重新绑定实际写入
的 current geometry，立即再次 Apply 不重复提交。

同一来源内容更新或帧跳转会重新捕获 current 并保留可编辑 target；active 行
离开显示范围时 target 停放为只读，回到范围后恢复。真正的文件／行对象替换
会清除旧绑定，即使 ID 和文本相同。注释行不构成可编辑的当前显示来源。
求解器的 output mapping 来自视频存储分辨率与 PlayRes，zoom／pan／DPI
不改变输出像素误差预算。文本 bounds 使用真实 ASS 字体测量服务，
不是 overlay 标签字体或无字体服务时的 headless 近似。

共享 `visual_tool_measure_shared` 拥有 preview solve 输入、可达 quad、诊断、
Apply 结果解释及 Perspective 绘制。wx 保留 native capture、toolbar、订阅和提交，
并继续在 Draw 消费一次 pending solve。Gac 使用拥有 CPU 数据的不可变快照；
guide layer 先于主工具绘制，wrapper 向旧 controller 转发输入时解包原始工具
快照，保持 Vector Clip 自身的 source/type 检查。

Guide overlay 的颜色边界从 wx 类型改为 `agi::Color`，guide 模块移入 core。
Gac 在发布前调用 surface 拥有的真实文字测量服务，冻结七行信息框的精确矩形；
共享 hit-test 同时保留已选端点、其他端点、线段、信息框的原有优先级。
Draw 不修改快照，也不保存 renderer 借用指针。新输入使用实际已绘制的同源、
同帧、同 viewport 快照；Apply Final 只在对应 revision／snapshot 真正绘出后
退休。Automation guides DTO 同样复制稳定 ID、端点和未舍入指标，不借用 live view。

## 设置与数值语义

七项设置均接入真实 Gac 控件、draft、Apply／Cancel、Restore 和持久化：

| 设置 | 默认值 | 有效范围 |
|---|---:|---|
| Fit Text | 开 | 布尔 |
| Best Fit (No Reduction) | 关 | 布尔 |
| Fax + Frz Only | 关 | 布尔 |
| Decimal places | 4 | 整数 0–6 |
| Shape tolerance | 0.1 | 0.001–100，最多三位小数 |
| Perspective 普通步长 | 1 | 0.01–1000，最多两位小数 |
| Perspective 大步长 | 10 | 0.01–1000，最多两位小数 |

Best Fit 开启时 Fax + Frz Only 与 Shape tolerance 控件禁用，保留其 draft
和已保存值；关闭后恢复可编辑。Fit Text 和 Decimal places 仍参与 Best Fit。
普通模式的 Decimal places 是精度**上限**，共享简化器可在误差预算内缩短数字；
不能将手工目标坐标当作最终 tag 的字面写回要求。

workspace 的 1:1 输出场景以 `x = 9.25` 为例：整数 `9` 的误差 0.25 超过
0.1 像素预算，一位小数按共享 `std::round` 提议为 `9.3`，误差 0.05 可接受。
测试仍要求临时目标精确等于 9.25，同时要求 Apply 写出 `\pos(9.3,8.5)`，
并将 current／target 重绑到实际写入的 quad。没有增大断言容差。

键盘沿用 K 主工具键。Segment 保留 Video 上下文及帧跳转；Perspective 使用
Visual Measure 的方向键、Alt 大步长和 Enter Apply。Escape／Delete 在实际
视频输入宿主、焦点及命令准入边界内路由，正文编辑与 modal 不得误触发工具。

## wx 前置 Escape 修复

Windows wxWidgets 的键盘 hook 在窗口持有 mouse capture 时不发
`wxEVT_CHAR_HOOK`。Measure 的 Segment 自 `ccc266ba54`、Perspective 自
`f05be5c284` 使用 capture 和 Escape 取消，但 VideoDisplay 只转发 CHAR_HOOK；
因此捕获期间 Escape 未到达自定义工具处理器，释放后保留了预览几何。

exp `53f60053b`／Gac `99466ce5d` 仅补上 canvas 捕获期间普通 Escape keydown
到自定义工具的转发；未捕获 CHAR_HOOK、全局快捷键和未处理按键继续原路径。
修复依据为原生输入失败、匹配的已安装 wx 实现 capture guard 和修复后的严格
guide／target 恢复验证。CDB 分支单步证据未取得，不能宣称已完成该调试验证。

## 实际验证与待完成项

以下结果来自本轮源码和构建配置；用例存在、旧版本通过或部分场景通过不代替
最终组合验收。

| Requirement | Evidence |
|---|---|
| 完整共享 C++ 行为 | Windows x64 RelWithDebInfo，`test-aegisub` **3152 执行、3130 通过、22 跳过、0 失败**；271 项 guide／Automation／Perspective 中 254 通过、17 跳过。详见 [unit-report](../artifacts/visual-measure-port/build/unit-report.md) |
| exp 共享消费者与单元测试 | 14 个共享源码／测试 blob 与 Gac 相同，CMake 保留分支差异按语义同步；wx Aegisub 构建通过，完整 `test-aegisub` **3016 执行、3014 通过、2 跳过、0 失败**；九个 CPP tidy 均退出 0、无新 modernize／performance。见 [exp-shared-receipt](../artifacts/visual-measure-port/exp-shared-receipt.json) |
| 冻结真实标签矩形及命中规则 | `visual_guide_overlay.callable_measurement_freezes_exact_rendered_label_geometry`、`visual_guide_interaction.rendered_labels_preserve_hit_order_and_exact_rectangles`、`visual_guide_interaction.rendered_labels_require_matching_snapshot_and_valid_input` 均通过 |
| 设置进程持久化与恢复 | `PerspectivePreferencesApply`、`PerspectivePreferencesReopenAndReset`、`PerspectivePreferencesRestoredReopen`，以及既有 Visual Nudge 三阶段，共 **6/6**，两个有界 supervisor 均退出 0 |
| 实际设置窗口与七项消费者 | **16/16**，含 `PerspectiveNativeControlsAndComplexOwner`、四组非法数值／边界用例、`PerspectiveBestFitPreservesIgnoredDraft`、`PerspectiveApplyExactlySevenKeys`、`PerspectiveReopenLoadsIgnoredValues`、`PerspectiveDisableBestFitPreservesSavedValues`、`PerspectiveRestoreDefaultsAndOwner`；见 [preferences-report](../artifacts/visual-measure-port/preferences-report.md) |
| Measure 原生视频工作流 | 普通 OpenGL 第四次完整运行、强制 compatibility、实际 libplacebo 均 **44/44**，退出 0；新增八项含 `VisualToolsNativeMeasureCreatesSessionGuidesAndDrawsLabels`、`VisualToolsNativeMeasureEditsLabelsAndCancelsCapturedGuides`、`VisualToolsNativeMeasurePreservesGuidesUntilVideoReplacement`、`VisualToolsNativePerspectiveEditsTargetsWithoutSubtitleHistory`、`VisualToolsNativePerspectiveRejectsInvalidTargetsAndPreservesOptions`、`VisualToolsNativePerspectiveAppliesActiveLineWithExactHistory`、`VisualToolsNativePerspectiveRetiresCapturedAndStaleTargets`、`VisualToolsNativePerspectiveMeasuresStyledTextAndRejectsAnimatedSource` |
| Workspace／纵排／输入宿主组合 | 第三次完整运行 **11/11**，退出 0；含 `SmallCommandsMeasureSegmentToolbarPreservesSessionAndSubtitleOwners`、`SmallCommandsMeasurePerspectiveActionsPreserveTargetAndOptions`、`SmallCommandsMeasureKeysRespectFocusModalAndExplicitApplyHistory`、`SmallCommandsMeasureVerticalToolbarAndCustomKeysFollowNativeHosts` |
| 静态诊断 | 当前 25/25 CPP 退出 0，源码身份匹配，无解析错误、无新增 modernize／performance 告警；其他非阻塞告警和原始失败日志保留于 [tidy-report](../artifacts/visual-measure-port/tidy-report.md) |
| wx 最终行为及图像配对 | baseline 与 candidate 均 **10/10**，candidate 437 个具体检查；**10/10 RGB 对逐像素相同**。两宿主和 driver 退出 0、DPI 恢复；原始身份匹配 |
| wx 性能门槛 | **失败**：LiveToolDraw **4/5**、OverlayCombined **4/5**、Frame **5/5**；Best Fit active solve 的 Draw／Combined 超过冻结上限。见 [candidate-report](../artifacts/visual-measure-port/perf/candidate-report.md) 与 [comparison.json](../artifacts/visual-measure-port/perf/comparison.json) |

设置窗口 native 运行使用当前 Windows 私有非输入桌面，120 秒总截止时间、
5 秒请求边界未改变，首次启动通过。实际进程正常退出并确认不存在。Harness
没有独立 CloseDesktop 返回值或 DPI 恢复收据，本页不补造这两项动态结论。

普通 OpenGL 原生第 4 次运行的 180 秒 supervisor 未超时，实际 18.99 秒；
workspace 第 3 次运行的 120 秒 supervisor 未超时，实际 53.88 秒，输入为
AutomationService HTTP Controls／IO。对应原始结果为
[native4](../artifacts/visual-measure-port/native/attempt-4/gacui-visual-tools-aa90a9e1d5d641149e502ef6a5177eb7/visual-tools-result.txt)
和 [workspace3](../artifacts/visual-measure-port/workspace/attempt-3/gacui-media-commands-47a8610878564bf1b23b48b3382501c1/media-commands-result.txt)。
强制 compatibility 首次计划运行 18.64 秒、libplacebo 首次计划运行 18.13 秒，
各自 supervisor 退出 0 且未超时；libplacebo requested／actual 一致。结果为
[compatibility](../artifacts/visual-measure-port/native/compatibility/gacui-visual-tools-9c9a01db6aed4e249aa5796582884461/visual-tools-result.txt)
与 [libplacebo](../artifacts/visual-measure-port/native/libplacebo/gacui-visual-tools-7eadbeb001a34436ab7d62ef892fa6b1/visual-tools-result.txt)。
完整 manifest、build8 源码和最终二进制匹配已由离线核对记录：
[native-validation](../artifacts/visual-measure-port/native-validation.md)／
[native-verification](../artifacts/visual-measure-port/native-verification.json) 及
[workspace-verification](../artifacts/visual-measure-port/workspace-verification.json)。
这些记录使用 build8 的 `final_smoke_binaries` 字段，不使用收据中保留的旧
`binaries` 快照。
完整 C++ 收据对应共享抽取、Apply helper 与 tidy 修正版本，早于后续 Escape
前置提交；不能把它描述为该前置输入修复的单元测试证明。

原生视频失败集中在测试前置状态：读取旧 surface extent 早于新 allocation、
切主工具后未等待实际新快照，以及对已等于 current 的 target 再请求 Use Current。
修正添加实际边界等待或明确的 no-op 准入断言，保留原行为断言和总超时。
Workspace 失败为上述 reduced-policy 数字写回期望错误。所有失败、每次源码、
实际与预期 operands 保留在 [native-test-report](../artifacts/visual-measure-port/native-test-report.md)
与 [workspace-run-report](../artifacts/visual-measure-port/workspace-run-report.md)。

## wx 冻结性能协议与实测失败

完整 baseline 使用累计第 6、7 次启动；前五次失败仍在 append-only ledger。
本轮累计上限最终为 10 次，候选与重启已使用第 8、9 次；当前 9/10，
没有性能失败后重试、放宽门槛或删除样本。剩余启动次数未授权用于 timing retry。
每场景 16 次预热、192 个样本，全部 960 次请求有明确区间；两个 active 场景
另有 384 次静态 Draw，完整保留，不能代替每次首个 pending-solve Draw。

下表各指标依次列出 **基线 → 候选／冻结上限**，单位 ms：

| 场景 | Draw P95 | Combined P95 | Frame P95 | 门槛结果 |
|---|---|---|---|---|
| SegmentPersistentLabels100 | 1.1918 → 1.2383／1.31098 | 2.0132 → 2.1083／2.21452 | 16.6805 → 16.6301／18.34855 | 全部通过 |
| SegmentPersistentLabelsLetterbox | 1.1237 → 1.1947／1.23607 | 2.0327 → 2.1150／2.23597 | 16.6975 → 16.6901／18.36725 | 全部通过 |
| PerspectiveSolved100 | 0.1204 → 0.1256／0.13244 | 0.2381 → 0.2459／0.26191 | 16.3026 → 16.2895／17.93286 | 全部通过 |
| PerspectivePendingSolve100 | 2.0286 → 2.1815／2.23146 | 2.1288 → 2.2927／2.34168 | 17.8952 → 17.9608／19.68472 | 全部通过 |
| PerspectivePendingSolveBestFit | 3.9935 → **4.6310／4.39285** | 4.1494 → **4.7286／4.56434** | 19.8430 → 20.5846／21.82730 | **Draw／Combined 失败，Frame 通过** |

失败场景相对基线增加 Draw 0.6375 ms、Combined 0.5792 ms。本轮配对证明
声明门槛未通过，**根因尚未知**；不能在没有证据时归因于提取开销、CPU／GPU
调度或 tracing。只读源码／编译参数分析仍在进行，当前未授权新的产品修改、
测量启动或功能提交。

Draw／Combined 上限为 `max(基线 × 1.10, 基线 + 0.01 ms)`，Frame 为
`max(基线 × 1.10, 基线 + 0.05 ms)`。Combined 是同帧 direct scene render
结束到 swap 开始，包含 persistent guides 和工具的准备／Draw／Finish；
没有独立 Prepare 与 Finish 时长。求解仍在 wx Draw 内，未移动计时边界求通过。
外部 InputEnvelope 含调度与显式原生绘制，只是描述成本，**不是输入到屏幕、
GPU completion 或 scanout 延迟**。

保留历史场景名 `SegmentPersistentLabelsLetterbox` 以匹配配对身份；实际配置是
50% zoom、320×240 canvas、viewport 原点 (0,0)，不宣称验证了非零 letterbox。
参考细节、原始记录与限制见 [baseline-report](../artifacts/visual-measure-port/perf/baseline-report.md)
和 [candidate-report](../artifacts/visual-measure-port/perf/candidate-report.md)。

## 范围限制

本批在保留 Best Fit 性能问题的前提下交付，后续定位仍需线程 CPU 时间、
调度记录、求解内部计数及 Draw 子阶段计时。现有证据未发现重复顶层求解、
额外 callback 构造或优化等级降级，因果根因仍未知；局部指令相同也不能证明
完整调用树和运行成本相同。详细有界诊断见
[性能诊断记录](../artifacts/visual-measure-port/wx-perf-diagnosis.md)。
未运行的 VSFilter、其他操作系统、其他 DPI／GPU、物理输入及完整跨工具组合
不计作通过。Capture acquisition 失败回滚已做源码审查，没有注入该失败分支。

Gac 当前在每个接受的 Perspective Motion 中同步求解，wx 则在 Draw 消费 pending；
Gac 发布快照还会预量测 guide 信息框。该工作粒度差异必须按真实输入／准备成本
描述，不能将 wx 静态 Draw 比率套用为 Gac 性能证明。
本轮已有 Drag／Cross native trace 只是历史与当前的描述性观察，非安静窗口下
的冻结旧／新配对；部分 Drag P95 更高，而且 scheduled preview 次数不同，
不能据此宣称无回退或确定因果。Gac 没有既有 Measure 延迟基线和 guide-count
scaling 包络，详情保留于 `native-validation.md`。

本批不扩展 Motion Track、Geometry Linking、自动隐藏等其他未移植命令，也不恢复
Skia visual tools。九个主模式的完成计数不能代表这些独立能力均已完成。
