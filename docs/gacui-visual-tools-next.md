# GacUI visual tools：当前范围与后续移植计划

## 基线与状态

2026-11-08 的共享 transform／批量 GL 基线是 Gac `ae317f713`、wx `0ab0f2c59`。
本批继续接入已有工具的离散命令和六项步长设置，共享部分同步到 exp
`dfef672609`。范围、失败和实际运行见[命令移植验收](gacui-visual-commands.md)；
未发布到远程，不能用旧 transform 运行结果验收这些新增命令。

2026-11-09 已补充文字测量／绘制基础，契约、像素和生命周期验证见
[文字基础验收](gacui-visual-text.md)。工具模式仍为 5/9；本批没有接入
Cross、Shear 或 Measure UI。功能验证通过；用户于 2026-11-09 接受 wx 冻结 Draw
上限的 Neutral 差异并授权提交。原始门槛未通过的事实保留为本批验收例外，
不延伸到后续渲染改动。

文字基础已分别提交为 Gac `394b099703`、exp `883dd459fd`。后续
Cross／Standard 与坐标字号设置已接通，功能验收见
[Cross 验收记录](gacui-visual-cross.md)。共享实现已同步 exp。
wx 四场景渲染配对的 Draw／Frame 门槛各通过 4/4。原先测量后的 DPI
恢复失败完整保留；后续两次有界补验的宿主、修正驱动和 DPI 恢复均通过，
再次通过原始门槛。输入范围仍是 synthetic wx hover 和真实原生绘制，
不代表原生 hover 投递或物理输入延迟验证，也没有沿用上一批性能例外。

Static Shear 已完成共享准入、几何／绘制和 Gac 消费者接入，包括手柄、
逐行拖动／Nudge、两轴 Reset 及两项步长设置。完整范围、wx 行为保持与
新的性能配对见 [Shear 移植记录](gacui-visual-shear.md)。

2026-11-10 Vector Clip 的九个子模式已接通，子工具栏保持纵排及既有分组。
共享实现同步 exp `27e9814ba`，前置共享修复为 exp `c51ecbd3c`／Gac
`3c50f747c`。完整范围、分数坐标限制、失败记录与验收见
[Vector Clip 移植记录](gacui-visual-vector-clip.md)。

Measure 的 Segment／Perspective Quad 共享实现和 Gac 消费者已接通，子工具栏
保持纵排。完整 C++、七项设置持久化、设置窗口、三种 renderer 原生视频和
workspace 连续操作已通过。wx 候选行为 10/10、RGB 配对 10/10 相同，但 Best Fit
active solve 的 Draw／Combined 超过冻结上限（两项各 4/5、Frame 5/5）。
用户于 2026-11-10 明确要求记录该性能问题并提交，作为 Measure 本批的特定
交付例外，原门槛失败仍保留。共享功能已提交 exp `eaf86bf138`，
九个主工具功能移植为 9/9；当前结果、已知问题和后续边界见
[Measure 移植记录](gacui-measure-port.md)。

当前能力以[宿主模式](../src/ui/gacui/video_visual_tools.h)、
[命令绑定](../src/ui/gacui/workspace_media_commands.cpp)和
[共享 controller](../src/visual_edit_controller.cpp)为准。旧迁移台账和 roadmap
把旋转、缩放整体写为 Deferred 的条目是历史状态；它们不能覆盖后续已交付能力。
[首批工具记录](gacui-visual-tools.md)只描述当时的 Drag／矩形 Clip 范围。

| 已接通的编辑工具 | 当前范围与边界 |
|---|---|
| Drag／Position | 位置、move 起终点、已有 origin、双击定位；包含 `\pos`／`\move` 转换子工具 |
| 矩形 Clip | 创建与手柄编辑，保留矩形 `\clip`／`\iclip` 语义；不包含向量路径 |
| Rotate Z | Z 旋转、每行 origin／位置回退、修饰键、选中源行编辑；方向键 Nudge，Alt 大步长，上下键移动各行 origin |
| Rotate XY | X/Y 旋转与 origin、Shift/Ctrl、方向键 Nudge／Alt 大步长、已有 Z/shear 的投影及 LayoutRes 对透视尺度的调整、近相机裁剪和端点渐变；保留原 ASS X/Y scale 不等于网格使用该缩放 |
| Scale | X/Y 缩放、Shift 约束、Ctrl 吸附、Alt 比例锁定；Nudge／Alt 大步长和逐行保持比例的 X/Y Normalize 子工具 |
| Cross／Standard | 全画布十字准线、坐标文字、Shift 镜像标签、双击批量定位；坐标字号 6–72；实际消费和有界 wx 渲染成本配对已验证 |
| Static Shear | `fax`／`fay` 手柄、逐行增量拖动、普通／大步长 Nudge、X/Y Reset；整组选中源行静态准入，Nudge→Reset 实际 Final 交接，普通／大步长设置 |
| Vector Clip | 九个子模式、纵排子工具栏、控制点／框选、逐行 inverse、scale、多轮廓、无 clip 创建、精确 no-op／历史；Final 后切换及源身份失效，docked／detached 命令与自定义快捷键 |
| Measure | Segment session guides、真实标签测量／命中、跨工具保留；Perspective 四角／边／中心编辑、Fit／Best Fit、显式 active-only Apply 和精确历史；七项设置及纵排子工具栏 |

这些模式通过真实 Gac 输入、共享 controller、不可变绘制快照、预览和文档提交接通。
None 保留为程序化关闭态；Standard 按钮明确映射 Cross。按
[wx 的九个主模式](../src/command/vis_tool.cpp)计数，功能移植 **9/9**，其中 Measure
保留用户明确接受的本批性能问题；若加入独立 Motion Track 对话框／ROI 工具，
功能移植为 **9/10**。该数量不是工作量完成百分比，
也不表示已接通工具的所有子命令都已对等。

## 尚未移植与已有工具的缺项

| 能力 | 缺口 | 可复用基础／前置边界 |
|---|---|---|
| Measure 已知性能问题 | 功能已交付；wx Best Fit Draw／Combined 冻结门槛失败，根因未知 | 本批按用户明确授权提交，保留原样本及失败；该例外不扩展到后续改动 |
| Motion Track | 对话框、ROI、任务状态、取消和结果应用的 Gac 接入 | 跟踪算法／session 已存在；宿主 UI、异步发布与单次历史仍需移植 |
| 已有工具的命令对等 | Geometry Linking、各工具明确需要的 Reset、detached 编辑命令路由 | Z／XY／Scale Nudge 和 Normalize 已接入；detached Ctrl+Z/Y 原有路由缺口未修复，不能宣布完整键盘对等 |
| Visual Tools 设置 | 自动隐藏及其余仍标注的 placeholder | 坐标字号、Rotate／Scale／Origin／Shear 八项步长已可编辑；Perspective 七项设置通过窗口、持久化及功能组合；不复活 Skia visual 设置 |

Static Shear 的 wx 四场景 Draw／Frame 门槛各通过 4/4，驱动正常退出。
Gac 保留背景点击选区及数值 no-op 的原文字节，wx 保持既有选择与
canonicalization 行为；这些差异和未覆盖范围已明确记录。

Gac 的 [`OpenGLTextVideoOverlayDrawContext`](../src/video_overlay_draw_context_opengl.cpp)
现已借用表面拥有的文字 renderer，支持逻辑测量、Unicode 整段布局、独立 DPI
栅格化和 GL 绘制；原有基础 context 保持其布局和显式拒绝文字调用的行为。
wx 保留原有文字实现。Cross 和 Shear 已有实际消费者；Measure 已接入实际标签测量、
绘制和命中，功能组合已通过，已知性能问题独立记录。前置文字能力通过不等于工具 UI 完成。
本批没有新增 Vulkan、D3D、D2D visual
后端，也没有恢复 Skia visual tools。

## 建议推进顺序

每阶段先冻结范围、对照基线和成功标准，再独立交付。下表是建议依赖顺序；
用户的实际工作流优先级可以调整独立项，不机械按旧 VIS 编号扩展。

| 阶段 | 范围 | 结束条件 |
|---|---|---|
| 1. 已有工具对等 | 已交付 Z／XY／Scale Nudge、Normalize、六项步长设置；剩余 detached 键盘组合 | 已验证 docked 默认键、正文焦点、modal、连续输入、no-op、Undo/Redo；Gac 以 500 ms 草稿批次提交，数值 no-op 保留原文，和 wx live canonicalization 的差异见验收记录 |
| 2. 文字与轻量工具 | 文字基础、Cross、Static Shear／Reset 和两项 Shear 步长设置已完成 | 逐行增量、静态准入、Final／Reset 交接、设置消费者及新的 wx 配对验证已通过；不延伸到 Measure |
| 3. 向量裁剪 | 九种模式、共享路径表示和两宿主消费者已交付 | 已覆盖曲线／控制点、inverse／scale、隐藏源行、历史、Final 与宿主切换；分数 viewport 下既有 float→整数截断限制保留，详见验收记录 |
| 4. Measure 与 Perspective | 功能交付，记录 wx Best Fit Draw／Combined 门槛失败 | 用户明确授权本批带已知问题提交；保留原始配对、全部样本及失败，不宣称性能门槛通过 |
| 5. Geometry Linking | 在被链接工具的编辑语义稳定后接入跨工具规则 | 每个受支持编辑组合只应用一次变换；未选中行、无关 tags、clip／move 时间及 no-op 不被误改 |
| 6. Motion Track | 复用共享 session／后端，接入 ROI、进度、取消及应用 | 重绑／退出取消作业，结果按 source/generation/revision/目标准入；预览和最终应用不重复提交 |
| 7. 组合收尾 | 跨工具切换、docked／detached、设置和 renderer 组合 | 同 profile/document/进程的代表性工作流通过；重启持久化另列，不用各组件通过替代组合验收 |

Visual Tools 设置跟随实际消费者分批关闭，不能一次把 placeholder 页全部宣布完成。
Geometry Linking 可在所需工具对稳定后提前做有界子集，但必须列出工具组合，不承诺未移植工具。

## 每批都要保留的验证边界

- **先对照旧 wx 的真实行为和成本。** 缺陷先明确根因、引入提交和所属层；
  已证实的共享既有 bug 按仓库 exp-first 规则处理，新抽取／Gac 集成问题在拥有层解决。
  不把整个宿主架构倒灌进另一个前端。
- **行为与生命周期。** 验证 source row 选择（包括折叠隐藏选中行）、active 在／不在
  selection、草稿、返回初值精确 no-op、Undo/Redo、Save/reopen、capture loss、
  active-without-capture、迟到 Motion/Up、切换帧／文档／工具和宿主关闭。
  命中只使用实际已绘制的 snapshot；终止性失败不自动重试。
- **几何与像素。** 非零旋转／shear、各向异性 viewport、pan／zoom、近相机、退化／非法
  输入、透明度与后续 2D 图元状态均按工具适用范围覆盖；截图变化不等于独立几何正确。
- **两宿主性能分别测量。** Draw P95 上限为
  `max(各自旧基线 × 1.10, 各自旧基线 + 0.01 ms)`，整帧 P95 上限为
  `max(各自旧基线 × 1.10, 各自旧基线 + 0.05 ms)`。继续检查准备、更新、收尾和
  wx 的 prepare＋draw＋finish 组合成本。已有更紧的冻结上限按原协议保留；
  不把 wx 比率套到 Gac，不借相位变化或移动计时边界求通过。
- **实际 renderer 与宿主。** 按改动范围覆盖普通 OpenGL、libplacebo、强制 fixed-function
  的实际选择证据，以及 docked／detached。Gac `OnRendering` 不含 parent Present、
  GPU completion 或 scanout，不能称为这些边界的延迟。物理输入、多 DPI／GPU／平台
  和未运行配置单独列明。
- **有界运行、可恢复结果。** 启动前固定次数／总截止时间；保留失败和原始 trace，
  绑定实际源码、EXE/PDB、驱动 DLL 与配置。恢复过实验源码后必须重建匹配二进制；
  .NET apphost EXE 相同不证明驱动 DLL 相同。

## 本轮验收如何供后续复用

详细数据由[共享 transform 收敛记录](shared-visual-transform-port.md)拥有。本页只保留
影响下一批决策的结论：

- 最终 Gac 构建与完整 C++ 验证通过：2,999 passed、19 skipped、0 failed。
  最近三个 renderer 的四姿态配对分别通过 Draw 与完整 `OnRendering`，合计各 12/12。
- docked Z/XY、detached Scale/XY 和 origin／修饰键／折叠源行有来源明确的真实 GUI
  证据。最终原子历史整理后的 Gac 二进制未重新执行全套 GUI；复用只限依赖代码未变的
  原范围，不是每个 renderer × workspace × 物理输入的完整矩阵。
- wx 原严格结果仍为 Draw 0/4、Combined 0/4、Frame 4/4。用户于 2026-11-08
  接受该**特定剩余差额**作为合入例外；阈值没有放宽。例外不自动延伸到下一批工具，
  也不能将本轮失败改写为通过。
- 旧 `66311309`／`322c35b` 是诊断历史，不是当前产品基线；本轮已分别从
  `33a2b455`／`e3bf38baf` 整理为原子历史。历史证据恢复使用交付归档中的
  manifest／bundle 和源码补丁，不依赖已清理的 worktree 或备份分支仍存在。

后续移植前先读[共享实现与性能经验](../.github/Memories/visual-tools-shared-port.md)；
自动化传输和桌面规则继续由[自动化边界](../.github/Memories/gacui-automation-boundaries.md)拥有。
