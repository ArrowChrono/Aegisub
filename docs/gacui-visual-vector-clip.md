# GacUI Vector Clip 移植

## 范围与状态

本批接入 Vector Clip 的九个子模式：Drag、Line、Move、Bicubic、Convert、
Insert、Remove、Freehand、Freehand smooth。Gac 子工具栏保持纵排，
顺序和分组为 `Drag / Line / Move / Bicubic | Convert / Insert / Remove |
Freehand / Freehand smooth`。主工具位于矩形 Clip 与 Shear 之间。

共享层、controller 和宿主实现已完成本页声明范围的验收。移植基线为
Gac `ca70ea1db`、exp `833d98d7`；共享实现已提交 exp `27e9814ba`。
按 wx 九个主工具计数，Gac 已接通 8/9；Measure 与独立 Motion Track 尚未接入。

## 共享与宿主边界

`Spline` 持有坐标参数和曲线值，不再借用 wx `VisualToolBase`。
两端共享路径编码、控制点、曲线追加／转换／拆分／删除、自由绘制与平滑，
以及多轮廓遮罩、曲线辅助线和控制点绘制。路径仍使用逻辑画布坐标编辑，
写回时按 viewport 和 ASS drawing scale 转换。

wx 保留 native capture、live 编辑、选区和历史。Gac 保留草稿、源身份、
不可变实际绘制快照和 Final 呈现；控制点选择独立于字幕源行选择。
修改后的 active 路径应用到选中的源行，包括折叠隐藏、注释和帧外行。
active 未选中时仅提供路径，不加入写入目标。每个目标保留自己的 inverse。

矩形 clip 读取为四角路径，直到真实编辑才改写为向量形式。Gac 的选择操作、
零变化及返回原点保留原始 ASS 字节；wx 保留既有 live canonicalization。
Gac 背景操作保留字幕选区；wx generic 背景选择规则仍由 wx 拥有。
Gac inverse 来自已解析标签，wx 保留现有原文子串判断。

Gac 接受完整、有限的 `m/l/b` 路径及 scale 1–31；不支持的 `n/s/p/c`、
不完整标签和不可安全编码／采样的数值不被悄悄丢弃。无效 active 或 selected
输入阻止整批编辑。此范围是编辑器的准入规则，不代表字幕 renderer 的全部语法。

即时拓扑操作拥有一次 begin/end；拖动和自由绘制拥有一次 capture/release。
自由绘制在释放或强制 Finish 时保留最后有效端点，平滑只执行一次，并回到 Drag。
子模式切换等待本次 Final 和新基线实际绘制；过期输入不能复用旧模式的几何。
失捕获沿用 Gac 既有的有效草稿单次提交语义。

## wx 前置修复

移植前的原生和单元测试复现了以下既有问题，按 exp-first 单独修复：

- `be77dc8307d` 将追加贝塞尔时的前一条曲线替换成当前曲线，导致切线错误，
  相同坐标的重复 motion 还会继续改变控制点。
- `d86d56d816f` 的采样循环在短曲线上使用零个 subdivision，产生非有限顶点。
- 多个 move 的渲染与全路径关闭边不一致，插入会改错轮廓；删除前一轮廓
  的端点也会重连并移动后一个独立 move。
- `d001d66b122` 的 drawing scale 使用未定义的有符号移位；
  修复显式保留既有 32 位 wrap 行为，正常 scale 的坐标不变。

前置阶段的失败、修复及验证保留在
[前置修复报告](../artifacts/visual-vector-clip-port/prerequisite-report.md)。
它们不能替代共享抽取后的 wx 消费者及 Gac 完整工作流验收。
前置修复提交为 exp `c51ecbd3c`、Gac `3c50f747c`。

## Gac 遮罩表面

原生像素检查发现 Gac composited GL 表面只有颜色附件，向量裁剪依赖的
stencil winding 无法保留轮廓内部，导致整个视频区域被遮罩。该表面由
`5f04afb99fe` 引入；本批在表面拥有层增加同尺寸的 8 位 stencil renderbuffer，
随表面重建、绑定和销毁。正常／inverse、多轮廓的独立像素断言保持不变。
这是 Gac 表面问题，共享路径算法不负责补偿缺失的 GL 附件。

子模式可用性要求实际 viewport 与 controller 的缓存完全一致。分离宿主
完成新布局后、controller 定时更新之前，旧 snapshot 的 context 仍可能匹配；
单凭该匹配不能宣布新宿主已就绪。切换模式不消费控制点命中几何，因此
同一 context 的 hover 反馈重绘不必禁用按钮；新模式、Final 和新 baseline
的实际绘制边界仍保持独立检查。

## 验证协议

Windows x64 RelWithDebInfo。共享/controller 单元测试、原生绘制与编辑、
工具栏／快捷键／docked／detached，以及两分支完整 C++ 测试分别记录。
Gac 实际 renderer 按 OpenGL、强制兼容管线和 libplacebo 验证。
普通 OpenGL、兼容管线、libplacebo 的完整原生套件分别通过 36/36，
workspace SmallCommands 通过 7/7。普通 OpenGL 原生运行早于最终的
viewport 可用性查询修复；后两项原生套件与 workspace 使用最终 build12。
最终普通 OpenGL 的 workspace 覆盖纵排按钮、快捷键及宿主切换，不冒充
同版本完整原生编辑套件的重跑。

| Requirement | Evidence |
|---|---|
| scale、inverse、多轮廓遮罩和控制点像素 | `VisualToolsNativeVectorClipDrawsScaledInverseContoursAndHandlePixels` |
| 七个离散／拖动模式、隐藏／注释源行、无 clip 创建、精确历史和重开 | `VisualToolsNativeVectorClipEditsSevenModesHiddenRowsAndExactHistory` |
| 自由绘制及平滑收尾，自动回到 Drag | `VisualToolsNativeVectorClipFreehandReleaseSmoothsAndReturnsToDrag` |
| 控制点框选／Ctrl、Shift 约束和返回原文 | `VisualToolsNativeVectorClipPointSelectionAndReturnPreserveOriginalBytes` |
| Final 后排队子模式和过期输入拒绝 | `VisualToolsNativeVectorClipQueuesModeAfterFinalAndRejectsStalePress` |
| capture、source、frame、viewport、tool 失效 | `VisualToolsNativeVectorClipRetiresCaptureSourceFrameViewportAndToolOwners` |
| 不支持／非有限输入整批拒绝 | `VisualToolsNativeVectorClipRejectsUnsupportedAndNonfiniteSourcesAtomically` |
| 纵排顺序、分组、实际 bounds、九个命令／自定义快捷键、正文／modal 与 docked／detached | `SmallCommandsVectorToolbarSubmodesKeysAndHostsPreserveSource` |

原始结果、失败、版本绑定见
[最终收据](../artifacts/visual-vector-clip-port/final-receipt.json)。
子工具栏实际截图见
[docked](../artifacts/visual-vector-clip-port/final/docked-vector-toolbar.bmp)和
[detached](../artifacts/visual-vector-clip-port/final/detached-vector-toolbar.bmp)。

wx 在修改前冻结四个场景：多路径 Drag、50% inverse Convert、scale 3 Insert、
letterbox 下的 scale 3 Bicubic 预览。每场景 16 次预热、192 次实际绘制采样。
Draw P95 门槛为 `max(base × 1.10, base + 0.01 ms)`，Frame 为
`max(base × 1.10, base + 0.05 ms)`，不沿用前批性能例外。

基线与最终 exp 候选各运行一次，Draw／Frame 的原始门槛各通过 4/4，
八组有／无 overlay 的图像配对像素完全一致。测量使用 synthetic wx hover 和真实
native paint，覆盖 live preparation／Draw／Finish 及整帧；不代表解析、
编辑、物理输入或 GPU scanout 延迟。原始场景、版本及上限见
[性能基线报告](../artifacts/visual-vector-clip-port/perf/baseline-report.md)与
[候选配对结果](../artifacts/visual-vector-clip-port/perf/comparison.json)。

| 场景 | Draw P95 基线 → 候选（ms） | Frame P95 基线 → 候选（ms） |
|---|---:|---:|
| MultiPathDrag100 | 0.1090 → 0.0961 | 16.4441 → 16.4067 |
| InverseConvert50 | 0.1458 → 0.1110 | 16.4269 → 16.4175 |
| ScaledInsert100 | 0.1473 → 0.1272 | 16.4009 → 16.4593 |
| ScaledPreviewLetterbox | 0.1445 → 0.1186 | 16.3799 → 16.4178 |

每场景恰好 192 组候选 Draw／Frame 样本；没有剔除尖峰或因门槛重试。
宿主与驱动均正常退出，DPI 恢复成功。该测量不代表 wx 所有编辑子模式
或 Gac 的性能，也没有复用前批性能例外。

最终 exp 共享实现已提交为 `27e9814ba`。最终 wx 消费者另有 10 个原生场景、
193 条驱动断言和 25 项离线核对通过，覆盖曲线切线、重复 motion、两个轮廓
闭合边插入及删除后独立 move 保持；宿主／驱动退出和 DPI 恢复成功。
此驱动没有重放 Undo／Redo，也没有覆盖 wx 的全部九种编辑模式。
两个产品启动前的 wrapper 失败及离线 POINT 选区预期修正均保留，
没有把这些失败记成产品通过。详见
[wx 消费者记录](../artifacts/visual-vector-clip-port/wx-consumer-report.md)。

当前共享测试及完整 C++ 结果：

| 分支／范围 | 实际结果 |
|---|---|
| Gac 聚焦 spline、Vector helper 与 controller | 46/46 通过 |
| Gac 完整 C++ | 3,149 执行，3,127 通过，22 跳过，0 失败 |
| exp 完整 C++ | 3,013 执行，3,011 通过，2 跳过，0 失败 |
| exp 最终等价语法修正后的聚焦测试 | 46/46 通过 |

首次 Gac 聚焦运行有 11 个测试失败，原因是完整 ASS 字面量预期在 clip
右括号前保留了 codec 尾空格，而既有 override 参数解析会去掉该空格。
修正仅涉及预期字符串，实际输出和精确全文断言未作归一化；原始失败仍保留。

共享路径沿用 wx 的逻辑画布浮点坐标与写回整数截断。分数 viewport 下，
未移动点经过投影及反投影也可能损失一个 drawing 单位；本批未宣称解决
这项既有精度边界。原生精确编辑场景须先确认实际 viewport 的逻辑比例，
不能把关闭 DPI 缩放时的物理 zoom 值当作逻辑比例。

## 失败与未覆盖范围

全部失败保留在本批 artifacts：首次 native 的 stencil 遮罩问题、两种
坐标表示假设、平滑第一控制点的手算预期，以及 CDB 确认的驱动重复 Down。
Workspace 的 native size 往返、布局与 controller Tick 的就绪窗口也分别
记录；两次调试附加因诊断开销／会话边界未在原截止时间内完成，不能算功能通过。
修复没有放宽断言或延长每次运行的 deadline。

Native 原定最多 8 次，定位驱动异常后明确增加 2 次，实际 10/10 次；
workspace 原定 4 次，按诊断需要明确增加到总上限 10 次，实际使用 9 次。
旧失败没有删除、重编号或重置计数。wx 性能为 2/6 次，无失败或重试；
wx 消费者保留两个启动前 wrapper 失败，再以明确增加的第 3 次完成验证。

巨大但仍可表示的路径没有内存预算压力验证；超大投影 Bezier 的采样长度
保护仅做静态核查，不宣称直接边界运行通过。未覆盖其他操作系统、GPU、
物理输入、GPU completion／scanout、wx 全九模式原生编辑矩阵或所有
renderer × workspace × DPI 的笛卡尔组合。Skia visual tools 未恢复维护。
