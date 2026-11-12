# Visual tools 共享实现与移植经验

当前能力和阶段计划只在[移植清单](../../docs/gacui-visual-tools-next.md)维护；
transform 版本、运行、失败和性能例外在[收敛证据](../../docs/shared-visual-transform-port.md)维护，
离散命令的验证在[命令移植验收](../../docs/gacui-visual-commands.md)维护，
文字契约和验证在[文字基础验收](../../docs/gacui-visual-text.md)维护，
Cross 的行为、设置与有界性能配对在[Cross 验收记录](../../docs/gacui-visual-cross.md)维护，
Static Shear 的共享规则、消费者和验证在[Shear 验收记录](../../docs/gacui-visual-shear.md)维护，
Vector Clip 的九模式、纵排工具栏和验证在[Vector Clip 记录](../../docs/gacui-visual-vector-clip.md)维护，
Measure 的 session guides、显式 Apply 和当前验收状态在
[Measure 记录](../../docs/gacui-measure-port.md)维护，
Geometry Linking、Motion Track、外观设置和 detached 路由的已验收范围与剩余边界在
[后续移植记录](../../docs/gacui-visual-tools-followup.md)维护。
本页保存后续工具仍适用的设计与诊断经验，不以历史通过代替新消费者验收。

## 共享什么，宿主保留什么

- 共享实际相同的 ASS 读取／改写、交互与几何规则、不可变 overlay 数据和 GL 后端。
  wx 保留 native capture、live 编辑和历史；Gac 保留 draft、revision/source-generation
  准入、actual-drawn snapshot 和 Final 呈现所有权。不能为了统一接口复制两套算法，
  也不能把一端的整个宿主生命周期搬给另一端。
- 先观察成熟实现的工作粒度再抽象。历史 `66311309` 将旧 wx XY 的网格／轴／箭头三批
  GL 提交替换为 CPU 投影和逐段调用，网格最多约 992 次线段调用，构成最初退化链路。
  共享几何不要求逐线虚调用；`DrawPerspectiveBatches` 保留三批提交，同时保留
  近相机可见片段和端点渐变。未来后端的边界以当前几何和绘制职责为限，不预建框架。
- 后续工具接入时应避免重复完整解析：同一次 refresh／snapshot 尽量读取同一行一次，
  `SetOverride(AssDialogue&)` 可作为原地修改入口，避免字符串入口反复构造临时完整行。
  这是一条设计约束，不表示所有现有调用点已经合并为一次读取。Commit 并非总会进入
  自身 DoRefresh：本地 SkipSelf 路径必须先查调用链，不能用静态重复解析直接解释所有
  Commit 尾部。
- Static Shear 准入由 `aegisub::visual_shear::IsStatic` 共享，字幕行入口解析一次，
  parsed-block span 入口同步借用调用者拥有的块。保留原 scanner 的大小写、raw-prefix、
  首个闭括号和数值回退语义；不能用通用解析器“修正”行为保持提取。分类器测试分别
  断言两入口的明确预期，同时检查文本、元数据和块不变。现有 `ReadLine` 同次解析
  读取该状态；增加的 scanner 成本不在静止 Draw 性能采样内。
- Shear 的几何、80 屏幕逻辑像素杠杆、逐行增量和 overlay 由共享 helper 拥有；
  active 可不在 selection，不能把 active 系数覆盖选中行。Gac 命中实际绘制快照，
  保留精确数值 no-op 原文；wx 保留 live canonicalization 和 generic 背景选择。
  Reset 与 Scale Normalize 使用同一类型明确的待执行命令边界，等待 Nudge Final
  及 matching baseline 实际绘制。Pointer 复用已拥有 Begin/EndOperation 的命令
  写入时不能在外层再次 EndOperation，否则会重复发布 incremental edits。
- Gac 文字 renderer 由 surface 拥有，专用文字 adapter 只借用；CPU 测量不接触 GL，
  GPU mask 在所属 context 释放前销毁。逻辑字号／advance 与实际 DPI 栅格尺寸分离，
  overhang 和 outline 不改变测量契约。Cross、Shear 已接入实际消费者；Measure 已消费
  真实文字服务且功能组合通过；用户于 2026-11-10 授权记录 wx Best Fit 性能问题后提交。已有求解器、枚举、图标和文字基础
  均不证明工具 UI 已验收。
- Measure 的 guide／quad 手势只修改临时状态，capture loss、Escape、viewport／frame
  退休时取消；不能机械套用 generic visual draft 的 Finish／提交。Guide owner 位于
  可替换主工具 controller 外，切换工具及同视频字幕重绑保留，实际视频替换／关闭清空。
  Perspective 只有显式 Apply 改 active 行，其余选中行保持；history 替换行对象后不能
  仅凭相同 ID／原文复活旧 target。
- Guide 信息框命中需要真实文字测量。Gac 发布前冻结 CPU label rectangles，Draw
  保持不可变；共享 hit-test 保留端点／线段／标签优先级。不要在异步释放的快照中
  留 renderer 借用指针，也不要以估算字宽替代实际绘制几何。wx 保留懒惰量测路径，
  新 preparation 成本要计入宿主验收。
- 普通 Perspective 的 Decimal Places 是上限，缩短 tag 的简化策略可使写出坐标与
  临时目标不同；target-only 精确断言和写出／重绑断言需分开。Best Fit 忽略 Fax/Frz、
  shape tolerance／held edge 时保留原值，不能通过清空设置“实现”禁用。
- wx 在 native capture 期间不发 CHAR_HOOK。Measure Escape 需要只在所属 canvas
  capture 下补普通 keydown 路由；非捕获和未处理键保留原路。该前置修复为
  exp `53f60053b`／Gac `99466ce5d`，不能用更换输入投递方式或增大等待绕过缺失事件。
- 模拟 `WM_DPICHANGED` 只证明 native 转换收到通知；新建 D2D canvas 从实际 OS
  查询 DPI。模拟绘制测试需在布局完成后单次设置所属 target 的 DPI，并持续检查
  target 身份、实际 DPI 和 logical allocation；不能把 message 参数当实际栅格比例。
- Cross 的精度策略由实际逻辑视频宽度与脚本宽度比较决定；不是统一三位小数。
  label 和 ASS 写回共享该规则，Shift 只镜像 label。测试需显式建立自己的 viewport，
  不继承前一 DPI／zoom 场景的比例；量测使用实际逻辑 allocation 与设备 extent。
- 字幕历史恢复会重建 controller；悬停状态属于宿主输入，重放时必须降为无按键
  Move，不能重放 DoubleClick。播放可继续发布 Cross 的非编辑反馈，编辑仍受门控。
- Geometry Linking 共享的是拥有原始 dialogue／有效姿态／prepared clip 的 Snapshot
  和整批 Plan；宿主继续拥有 capture、错误呈现和历史。`AssDialogue` 复制构造会
  生成新 Id，快照必须显式保留源 Id／Row。Snapshot 内不能借用稍后可能重绑的 style
  或 dialogue。实际联动才检查对应限制，Translation 可豁免 StaticPose，不能豁免
  UnsupportedSource；有 org 无 clip 的普通 XY 与带 clip 的 perspective 拒绝是不同分支。
- Controller 先规划全部 selected 文本和图形，再发布 active-only overlay；
  失败保留上次有效预览。连续 Nudge 从当前 draft 计算目标，却从同一 burst 原始
  snapshot 变换 clip。逐行 restore-source sentinel 不应序列化为空 tag。
  DoubleClick 会恢复第一击前的选区，捕获源应在恢复之后、变更之前，不能提前读取
  已收窄的宿主 selection。
- Gac native 双击会发送 Down/Up/Down/DoubleClick/Up；wx 型 controller 测试若只
  发送 Press/Release/DoubleClick，会遗漏第二次 Press 覆盖原选区的问题。
  使用真实 click 生命周期保存/消费目标，不猜时间或坐标阈值；独立普通 click、
  external selection/frame/source/viewport 变化必须退休旧目标。
  通用 document Revision 包含 selection 通知，单次内容历史应检查
  CommittedRevision 及完整 Undo/Redo，不能把 Revision+1 当作唯一事务。
- Geometry toggle 属于会话而非可替换 controller；捕获期间调用要在通用 pre-Finish
  路由之前忽略。错误状态行若在手势或 Final 中变为可见，会改变真实 viewport；
  由 activity owner 在退休边界发布布局变化，不能靠保留失效坐标或增加容差掩盖。
- Motion worker 独占 provider／mutable session，UI 只持 immutable snapshot 和 typed
  job/source/timing/target。progress 与 terminal 的 Notify 都可能同步重入源关闭或
  reset；terminal 要在 Notify 后再校验 epoch/source，不把旧成功发布给新 owner。
  Cancel 请求不等于作业已完成，busy 和 callback owner 保留到真实 terminal。
- modeless Motion 的 Close、overlay 脱离、native surface 销毁属于不同边界。
  销毁宿主先退休可发布 overlay 的 callback，再做 Close／Shutdown／join，不能在
  noexcept 析构里触发已销毁 surface 的 Publish；不吞掉 RequireUsable 的异常。
  普通 owner 重绑只重新 parent，显式 Show 才重新选择/附着 Motion overlay。
- Motion Apply 的原始 Analyze source 与当前输出 fingerprint 分开，Compact→Exact
  从原始基线重算；折叠边界按输出组重映射。共享 `MotionTrackApplySource` 的
  普通成功路径并不证明分配/commit callback 异常时的完整事务强保证；该旧边界
  在 `2913f462262` 已存在，本批没有 fault injection，不能宣称异常安全验收完成。

## GL 状态契约先于删调用

- Owned pass 必须由宿主真正拥有状态，建立并收尾到约定的 2D 基线；无需保存任意入口
  clip equation／shade。独立 unowned context 仍须保留调用者状态和严格自检。
  两者的测试契约不同，不能用人为跨 batch 改状态的测试反推 owned 热路径必须回读一切，
  也不能删除真实调用者仍依赖的恢复行为。
- 错误检查集中到明确拥有层，但必须可见。当前正常 wx `Finish()` 已只剩一次检查且
  没有恢复调用；Gac 还需恢复 alpha mask 并检查。删除、采样或把检查移出计时区间
  会改变契约，不是已证明安全的优化。异常展开仍恢复资源，意外错误不得吞掉。
- GL capability 缓存要有上下文所有权。`GL_MAX_CLIP_PLANES` 的查询不应每帧重复，
  但也不能未经证明跨不同 context／设备共享进程全局静态值。使用实际宿主初始化
  和有效性边界；clip、shade、颜色写掩码、client arrays、矩阵的后续 2D 行为有真实
  WGL 用例和像素证据。
- 投影省略必须有几何条件：当前 owned 且 `depth >= 1` 才省去投影压平／重建，
  小 depth 和 unowned 保留原路径。不能从常见 depth=1000 推广到任意输入。

## 静态数据、缓存与动态校验

- 编译期已验证的几何与验证结果绑定到不可变类型；不要给通用输入加可伪造的
  `prevalidated=true`。prepared 数据拥有顶点／颜色，动态 transform 的有限性、
  `perspective_z_scale > 0` 和溢出边界仍每次检查；通用动态入口继续完整验证。
- 颜色预打包依赖不可变 opacity 和 secondary colour，缓存必须跨帧存活且失效条件明确。
  每帧重建的 pass／context 不是跨帧缓存 owner；也不能仅凭数组长度或裸地址假定数据
  没变。初次构造和更新成本必须计入，不把 Draw 节省隐藏到 snapshot 更新中。
- 校验与颜色填充合并不一定更快。带 throw 的逐顶点检查和
  `std::max({ ... })` 曾产生不利的编译代码；源代码更短不是优化证据。只在有受控
  配对和实际反汇编证据时归因，不预设删除多少条指令就节约多少微秒。

## 测量不得改变结论

- Measure 本轮 wx 行为 10/10、RGB 对 10/10 相同仍不能替代性能门槛：Draw／Combined
  各 4/5，Best Fit active solve 的 P95 分别为 4.6310／4.7286 ms，超过
  4.39285／4.56434 ms 上限；Frame 5/5 通过不能将总体改判为通过。根因尚未知，
  不以代码行数、提取形式或低负载猜测成因。用户于 2026-11-10 明确要求先记录
  本问题并提交，再推进 Geometry Linking、Motion Track 和剩余设置／命令。
  此次授权仅覆盖这批已测差额，不扩展到后续功能；9/10 次累计启动后保留所有失败，
  没有 timing retry 或改门槛。共享实现为 exp `eaf86bf138`。
- 为两端分别冻结旧基线、计时边界、样本数和比较公式；同时看 Prepare、Draw（含
  Finish）、Combined、更新、整帧和外部同步输入总成本。不能相减不同样本的 P95，
  不能把一个宿主或 renderer 的门槛移给另一个。
- 观测器可以成为瓶颈。曾有 64 条 trace 的同步 flush 与每帧 12 条记录形成每
  16 帧一次的 Combined 尖峰；先按同帧原始 timestamp 和调用边界证明污染。
  延迟序列化／排空后仍保留物理采样点，报告排空及外部全成本；观测树优化不能当产品加速。
- Commit 内 UI／worker 会竞争同一日志锁。有界 flush deferral 必须覆盖所有相关线程、
  有容量／溢出／异常证据、证明作用域内未物理 flush，并在边界显式完成；转移到外层的
  成本继续可见。该实验不要求把诊断记录器或探针提交为产品框架。
- 本次 duration trace 的 `t_monotonic_ns` 是结束时间；listener 归属先核对生产者语义，
  用 `[end-duration, end]`，嵌套区间求并集避免重复计算。原始 Commit 顺序是
  PushState → AnnounceCommitDetails → AnnounceCommit；不能跨轮拼数据或倒置顺序归因。
- Scene 与 Swap 的 VSync 等待点可换相。保留全部样本并按相位辅助分析，不能挑快相通过；
  同相仍需两端对照。温度、低 GPU 利用率或等待位置不证明 CPU 频率／cache 根因，
  缺硬件计数时只报告观察。未插桩区间的静默也不能直接命名为某个 listener 或线程抢占。
- wx Cross 不捕获鼠标，不能沿用 XY 按住交互的性能驱动假设。live Draw 的计时应包括
  preparation、Draw 和 Finish；snapshot Draw 不是该路径。wx MSW 会过滤同屏幕坐标
  的重复 motion；显式 Leave 后发送同坐标 motion 可能无法恢复 hover。保留 native
  边界收据并发送实际不同位置的移动，不用 capture 或全局鼠标位移规避工具契约。
- 不同位置的 native motion 仍曾无法恢复 Cross hover，不能把重复消息过滤当作完整
  根因。可用已观测的合成 wx motion 独立测量真实 Draw／Frame，但须明确输入边界，
  不能借此宣布 native hover 投递通过。
- 2026-11-11 Motion ROI 的独立 wx 配对覆盖 idle 与 captured move：行为 10/10、
  viewport RGB 14/14、Draw／Combined／Frame 六个冻结门槛均通过。每 workload
  16 warmups 后 192 samples，额外静止 Draw 保留但不替代首个 motion Draw。
  这不测量 tracked projective ROI、ghost/轨迹/NCC 标签，也不延伸 Measure 的例外。
  同日 wx Geometry 46 个 libass 场景通过属于行为验收，不能当性能证明。
- WPF 位图辅助代码可能延迟初始化 PresentationCore 并改变驱动进程 DPI 默认值。
  线程 DPI lease 若先保存了继承上下文，退出恢复时可能不再等于进入前上下文。
  应先初始化辅助框架再获取 lease；应用正常退出、计时有效和驱动完整退出是不同结论。
  Cross 后续两次有界补验已完成完整驱动退出和 DPI 恢复，原失败记录保留。

## 输入、验收与收敛

- Vector Clip 的路径和坐标参数由值对象拥有，控制点选择独立于字幕源行选区。
  两端共享曲线编辑及 overlay，保留 wx 的 live canonicalization／原文 inverse
  判断与 Gac 的精确 no-op／逐行解析 inverse。Gac 的 `m/l/b`、scale 1–31
  准入不能被描述成 renderer 的全部语法。分数 viewport 下浮点投影再整数截断
  可能移动原本未编辑的坐标；本批继承该边界，没有证明它已修复。
- 多个 move 必须各自闭合；closing hit／insert 应传递该轮廓的首尾身份。
  前一轮廓删除不能重接下一独立 POINT。短 Bezier 采样至少包含两个有限端点；
  scale 的旧 32 位 wrap 需显式定义，不能依赖有符号移位未定义行为。
- stencil winding 依赖实际 FBO 的 stencil 附件。仅有颜色附件时，轮廓数据
  正确也可能整片遮罩；normal／inverse 的独立内外像素断言能定位此类表面问题。
- 模式按钮可用性同时核对实际 viewport 和 controller 缓存。布局已更新但
  controller Tick 未运行时，旧 context 匹配不代表就绪；同一 context 的
  hover 反馈重绘也不应被误当作模式切换的几何依赖。实际 Press 继续等待
  matching drawn snapshot，Final 和新 baseline 的交接边界保持独立。
- 测试宿主布局须保留准确的 native client extent，不能经 logical size 截断
  后无条件写回。125% DPI 的原生 IO 点转换另有整数往返边界；精确 ASS
  字面量场景应明确可表示的布局与绝对 viewport 原点，保留分数布局像素场景，
  不用偏移输入、容差或预期归一化遮掩问题。
- 程序化 Finish 释放 visual capture，不会释放自动化驱动自己的按键状态。
  在 Final callback 测试新 Press 前，应先发送原手势的 Up；否则 GacUI
  抛出的 `vl::Error` 是驱动重复 Down。异常报告须保留原始描述，不能把
  non-standard catch 的笼统文字当根因。
- Nudge 的规则不能统一为逐行加法：Z 水平、XY 和 Scale 使用 active 基准给 selected
  源行赋值；Z 竖直使用各行自己的 origin／position；Normalize 才逐行保持各自比例。
  工具 context 必须在 Video 的方向键逐帧 fallback 前查 exact binding，正文、modal
  和 detached 各有独立路由。API-to-renderer 通过不证明这些按键路径成立。
- Gac 连续 Nudge 保留一次 preview，500 ms idle、失焦或其他命令先收尾。Normalize
  排队只等自己的 Final 和新 matching baseline 实际绘制，pending 状态必须覆盖整个
  交接；不能在 Final reset 到新基线 drawn 之间报告完成。文档／选区／工具／帧／宿主
  变化撤销待执行意图。Nudge 后的 Press 先结束批次，仍按已有 actual-drawn 准入拒绝
  尚未完成 Final 的新命中。
- 构造 ASS 输入时注意正文自动配对：对已有选区直接 Type 以 `{` 开头的文本会包裹
  选区；需要替换整段的 fixture 应先真实删除选区并核对空正文，再输入并核对完整
  baseline。SetOverride 会移除目标 tag 再追加到首个 block，精确文本 oracle 须遵循
  序列化契约，不能只在原位置替换数字。
- generic tool 的 capture 中 Enter 曾落入拖拽／按住分支重复更新；Leave 则提前返回，
  但会清空坐标并请求反馈。修复只作用于有效捕获的活跃交互，并协调宿主 mouse_pos。
  Idle hover、正常 Motion／异地 LeftUp 的坐标和
  修饰键、capture loss／active-without-capture 均要保留各自语义。
  Measure 有独立 handler，不能为合成输入失败顺带改其提交／取消逻辑。
- SendMessage 的按键位不等于物理鼠标状态。仅凭 Enter／Leave trace 不能断定原生
  产生原因；需要 capture HWND、光标位置和消息来源。更新补充窗口的额外事件也不能
  直接解释不相交的 Draw cohort。UI 自动化共同规则见[自动化边界](gacui-automation-boundaries.md)。
- 在同一文档／进程验证选中源行、折叠隐藏行、origin／修饰键、精确 no-op／历史、
  工具切换与 docked／detached 生命周期。组件、不同 renderer、重启、物理输入和
  最终重建二进制分别绑定证据；未运行不当作通过。
- detached 快捷键由 detached GraphicsHost 的真实焦点和工具 context 路由；
  主窗口的 `KeyboardContext()` 查询不能代表 detached owner。返回 `char const *`
  的 context 需按字符串内容断言，不能依赖字符串池化后的指针相等。
- 不要仅看 detached 的 media dispatcher 就断言 Undo/Redo 缺失：
  `070e221cadb` 已镜像 XML editor 菜单，普通历史命令有路径。没有菜单条目的
  editor action（如 `grid/tag/cycle_hiding`）才会暴露 executor 缺口。共享
  `ExecuteShortcutCommand` 必须接收实际 originating owner 并复用 grid/body/text、
  repeat/modal 准入，不能以无条件 ExecuteCommand 使用 main 留下的焦点。
- RebindWindow 清理 track choice 不能无条件隐藏 unrelated activity。
  曾有 retained Cancelled 状态被隐藏，Nudge Final Notify 恢复 18px 状态行后改变
  viewport，按正确失效规则清掉 queued Reset。根因在状态可见性 owner，不是
  Normalize/Reset 等待不足；不能放宽实际 viewport 变化时的取消规则。
- 原生 smoke 的异步回调轮询不一定分发 popup/modeless 的 WM_CLOSE。
  先核对实际 native owner 和事务，再用有界、指定 HWND 的 close-message drain；
  不增加全局 timeout 或把 hidden 控件当 native 已关闭。失败报告先写出并检查
  flush，随后 teardown，避免第二个异常遮住第一个。
- `AssDialogue` 复制不适合用作精确身份 oracle；需要保留 Id 的测试基线使用项目
  的 `AssDialogueBase` 值快照。折叠 endpoint 被替换后内部 marker ID 可重建，
  断言应保留 raw 行字段、无关 extradata、正确分组及 marker 个数，不要求内部 ID
  保持。这些不是放宽实际行身份或 Undo/Redo 原文要求。
- Motion Exact 验算使用具体 frame 的 EXACT 时间，而非 END 边界；END 可能选择
  下一 frame 或保留的原文 tail。覆盖帧样本数不等于输出 event 数；同时记录每行
  interval、actor/frame、采样 timestamp、解析出的 tags 和独立预期，不把时间边界
  错误通过扩大空间容差“修好”。
- overlay ready 必须按实际 mode 判断：Motion 显式关闭可回到 idle Cross，正确结果
  是清空 snapshot，而非等待非空 overlay。原生宿主重绑组合同时检查 owner、drawn
  frame 和模式对应的快照条件，不把窗口可见或旧图像当作输入就绪。
- 新建真实 Preferences 控件不属于旧 placeholder descriptor 清单。自动化要分别
  导出其实际输入 targets 和字段状态，并独立检查两者的准确清单；不能只增加
  expected editable 名字或等待不存在的 target。
- 每个优化先限定诊断问题、改动范围、启动次数与停止条件。无收益或不通过就撤回源码，
  保留失败证据，重建后才复用二进制。最终 wx 差额经用户明确接受才合入；
  这是一次例外，不是提高阈值或后续工具的默认豁免。
- 记录可复现的根因和最终行为，提交按完整依赖整理；不要留下巨大实验提交再叠 fix-up。
  不同历史不能整仓 reset／盲目合并。清理前保存 dirty 源码、ignored fixtures、原始
  证据和嵌套 Git 历史；junction 只处理链接本身，分支删除前保留可独立恢复的 bundle。

实现入口：
[交互策略](../../src/visual_tool_transform_policy.h)、
[overlay 与缓存](../../src/visual_tool_transform_overlay.h)、
[静态／prepared 批次](../../src/video_overlay_perspective_batches.h)、
[GL pass／context](../../src/video_overlay_draw_context_opengl.cpp)、
[Gac owner](../../src/ui/gacui/video_visual_tools.cpp)。

- 2026-11-12 后续验证取代上文 Motion 无故障注入的历史限制：Apply 先 prepare
  模型／历史／选区及持久化所需状态，再无分配 install，最后 publish；提交后的
  observer 异常须报告 committed，不能回滚或自动重试。wx 各行借用 owner 必须在
  替换前退休，不能依赖所有后续通知都执行。Gac 分支的 wx VisualToolEditAdapter
  还有独立 raw 行 map，退休须清它；Undo 的 COMMIT_NEW 早于 bookmark 恢复，
  故选区必须用当前文档行地址成员关系投射，不能读旧借用 Id 填入新 controller。
  真实故障／恢复、902 分配故障点及非平移独立渲染验收见
  [Motion 专项记录](../../docs/gacui-motion-acceptance.md)；有限组合不等于所有
  observer、字体／ASS 动画、平台／backend 已验收。

- 同次 retirement 审查发现 `BaseGrid::UpdateStyle` 不能整体放在 row-ready gate 后：
  独立字体／度量／brush 缓存仍须消费设置通知，只有依赖行的列宽／滚动工作等待
  重绑。真实 `motion-apply-style-rebind` RED→GREEN 验证通知发生在 retired 期间
  且 Undo 后仍保留真实缓存；不把此场景称为实际 DPI 切换验收。
