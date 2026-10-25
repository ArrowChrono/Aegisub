# GacUI AutomationService＋HTTP

## 传输与桌面

- HTTP 是 AutomationService 的传输层；IO 将合成事件送到指定 native window 的 listener，不是全局键鼠注入。GacUI 控件优先用 Controls＋IO；系统 MessageBox／文件 chooser 不属于这棵控件树，使用最小 owned-native handling。
- Windows 自动化可在私有非输入 desktop 运行，不必占用用户当前桌面；但仍依赖真实 HWND、GUI 消息循环、可用渲染环境及 desktop 权限，不是 headless。目标进程、native worker、HWND 检查及其 handle 寿命由同一 session 协调。
- 不切换输入 desktop，不以 SendInput、全局鼠标或真实剪贴板代替可定向操作。私有 desktop 不隔离系统剪贴板；物理输入、系统队列、IME／clipboard 是独立验收范围。
- 系统窗口输入前核对本轮 PID、editor owner、活动请求、窗口角色、标题／消息、按钮与 live 状态。API 逻辑答案不等于实际 child ID。
- UIA 只在需要证明系统控件语义时，对已证明的 native 行动 HWND 定点读取；完整 native 控件清单仍覆盖重复／额外角色，不把定点观测当完整 Shell 虚拟树。CDB 是定位手段，不是 GUI 验收前置。

## 输入与完成

- Controls 取树与 IO 执行依赖 UI 线程推进，但 IO 的 HTTP Queued 应答可先返回。Queued 只表示排队，Controls 返回也不等于动作／作业完成；按专题不变量等待真实发布，不能读旧文件证明 UI 存活。
- SDK 的 IO 键名／modifier 语法与应用 dispatcher 是否受理是两层契约。配置快捷键前核对完整有效 seed、迁移和各 context/fallback 的冲突，以及文本、timing、菜单和控件的提前消费路径；合法键名或 Queued 不证明命令可达。Gac 的 Ctrl+Alt/OS 保留给 native 输入，不为 fixture 绕过 AltGr 边界。
- Inline thesaurus A1 的实际 Apps key name 为 `?` 且不能 round-trip，不能猜 numeric IO token 或用 Shift+F10 冒充 Apps。后续明确获准的有限入口使用受限例外：同一私有 session、fresh Controls→native mapping、live enabled main HWND/PID/thread、原始截止时间内，定向 VK_APPS down/up 一对；记录 nullable partial receipt，再验证真实菜单。它是 native-window-message 输入，不是物理键盘，也不构成其他 native 输入或诊断的通用授权。A2 的两对 partial receipt 不构成完整通过；A4/I1 才各验证三对 input/menu 关联及三次正常生命周期。A1/A2/A3 的失败证据仍保留，详见 [inline thesaurus](../../docs/gacui-inline-thesaurus.md)。
- fixture 的嵌套等待须允许服务 UI 回调执行；主队列可含合法焦点和异常转发任务，队列个数／清空不代表 loader 完成。场景内输入、观察、作业等待共享不可重置截止时间；失败清理另守有限 cleanup deadline，不延长业务验收。
- 命中层、焦点 composition 和文本 owner 分开核对；纯观察层 mouse-transparent。菜单续键发给建立 Alt 导航状态的 owner listener，不因 popup 可见就改发 popup listener。
- IO 命令不保证与 Windows 消息序列等价，例如官方双击在 Up 前还有 held Move。需要静止双击时先做同窗口／文本／坐标的有界对照，不以偏移或改选区求绿。
- 当前 IO 会在 popup 输入前显式激活目标，且直接 listener 鼠标分发不经过 Windows `ClosePopupsOf` 原生消息路径。交互菜单须区分自身 popup/submenu 焦点交接与外部离开，并在拥有主窗口交互的层次撤销旧意图；不把主窗口 LostFocus 一律等同于整个菜单会话失焦。来源与实际对照见 [inline spelling](../../docs/gacui-inline-spelling.md)。
- 非激活 owned menu 存在时，正文可仍有逻辑 focus，但 previewCharInput 会拦截字符，防止穿透；`!Type` 只派发 Char，不隐含 MouseDown/KeyDown/关闭菜单。Thesaurus A2 对打开菜单直接 `!Type:x` 后等待正文变化是新场景错误，而不是已证明的 stale-menu 失败。真实点击撤销菜单再编辑的流程，不能记成“文本突变导致菜单撤销”；保持因果与覆盖边界，不能放宽断言或延长等待求绿。
- 对这个同步单字符路径，await IO 的 Queued 后，单次 Grid-Observe 的初始 Controls 请求在同一 FIFO UI 队列中排在 Char 之后，完成后才请求 fresh workflow snapshot；可直接严格比较完整文档、历史、bookmark、fields 和同一菜单 target/interaction/native owner，不轮询直到“看起来未变”。A4/I1 随后通过真实正文点击撤销旧意图，再恢复实际 caret、编辑及 exact Undo；这个顺序不能泛化成异步词库作业完成，也不证明直接文本突变触发菜单撤销。
- Thesaurus A3 进一步确认：非 combo owned popup 的 OnKey 在 hotkey 查找前消费 Ctrl+S；先前的 modified=false 不能证明本次 Save 发生，须以真实保存 revision/产物/通知边界为准。打开词菜单后直接 Ctrl+S 并等待保存及撤销，是另一处新场景错误，不应改掉通用门控。菜单先退出再保存不等于保存事件导致菜单撤销；保留这个未覆盖因果。
- A4/I1 保留菜单内 Ctrl+S，并以单次 post-key fresh 观察及原磁盘 checkpoint 证明其被阻止；真实 File 点击先撤销词菜单，再点击实际 Save Subtitles。Save 完成同时要求新 document revision、当前 spelling projection 的 revision/source/line/完整文本一致及精确磁盘字节，不以 modified=false 单字段放行后续输入。组合 spelling 后也须等实际共享菜单不可见且 target 清空，不能只因正文已替换就抢跑 Undo。
- 原生 modal 可能阻塞 HTTP；按活动 native 请求处理后重新获取 Controls。最终退出也可能早于最后 HTTP 应答，以原 process handle、WindowClosed 和真实 teardown 收据判定，不能要求已退出 UI 继续应答。
- Inline thesaurus 的三个正常关闭均从 fresh Grid-Observe→Entry-NativeWindow 绑定实际 main HWND/PID/window ID，再走既有 CloseOwnedWindow/WM_CLOSE；不能以只检查 opaque ID 非零、随后回退 MainWindow 的 helper 代替这个映射。每次仍受原场景总截止时间及最多五秒退出等待约束，close receipt 的 phase/sequence/PID/HWND/exit/dispose 与相应 lifetime 关联，不把消息已投递当作正常退出。

## 呈现与几何

- 用同一实际窗口的新鲜 Controls 建 targets，验证 allocation、祖先裁剪和 native client 包含；Resize、重挂或 modal 返回后重新取树。正尺寸／EventuallyVisible 不等于可操作。
- Controls opaque window ID、框架 native identity 与 OS HWND 是不同身份域；通过同轮观测映射，再由当前 session 核对 live/PID/owner 与实际 client/DPI。不能因标识可转为数字就当作 HWND，也不能用返回 main HWND 的 helper 为 popup 作 containment 证明。
- 读取、上传、绘制、布局和持续播放采样是不同边界；关联本轮 source/frame/draw 身份与单调性。初始 current-frame acceptance 不要求后续捕获永远停在旧 target，loaded／drawn 也不证明布局 settled。
- 标签数据、BMP 结构和颜色集合不证明可读像素或语法角色映射；按场景检查实际可见内容与代表性图像。

## 配置与结果

- 数值 spinner A1 证明 Ctrl-click 最后一条 selection 仍保留该行，不能把错误空选假设归为产品 bug。需要真实空选时走 Select Lines 的精确 Actor 匹配＋Subtract，核验实际对话框全部选项及配置副作用。A2 的 PowerShell `@($x,$y+$delta)` 可生成三项坐标；明确括号算术，再检查实际 IO 字符串。resize 恢复后重新等待 normal root 并从 fresh geometry 取点击目标，不能复用 minimum 样本。两次失败和后续 A3/I1 通过均保留，见[数值步进验收](../../docs/gacui-numeric-metadata-spinners.md#retained-failures-and-corrections)。

- HTTP 正文用原始字节及严格 UTF-8 解码；入口已取消即拒绝返回，保留状态码和精确 IO 回应。JSON 保留数组、大小写键及 missing/null/false，按实际结构设置有限深度。
- 配置接受、worker 拥有快照、正常退出持久化分别验证，不为测试加即时 Flush。独立 seed 须提供完整 defaults／Path 等 owner；重启复用同一 profile 和真实保存产物，不重新 seed。
- pending／取消阶段核对原配置字节，正常退出核对完整 typed 数据；精确毫秒和 ASS 厘秒序列化使用各自 oracle。MRU 默认内存值不表示文件存在，未发生改变前保留其真实缺失／原字节。
- live 状态用带请求／sequence／transition 的不可变完整快照；共享读取标志或 rename 不保证并发覆盖成功。日志不写入本轮被监听的输入目录。
- worker、supervisor、正常退出及清理各有结果；空报告／缺文件不是零差异，primary/cleanup/staging 分别留证。
- 2026-10-25 inline thesaurus 的 A4 四阶段、I1 五阶段各通过三次正常生命周期，范围是 Windows x64 RelWithDebInfo／120 DPI、私有 desktop、上述受限输入和同 profile 重启；提交身份以 Git 和最终交付收据为准，不宣称提交后 GUI 重跑；本批归档已完成全项 CRC 与关键指纹核对，清理状态见 [归档收据](../../artifacts/session-closeout-20261025/thesaurus-archive-receipt.json)。该批 focused 已用 4/5、composition 已用 1/2，thesaurus A5/I2 未用；A1 token、A2 字符穿透、A3 Ctrl+S 穿透的场景失败不被后续成功抹去。其他平台／DPI、物理输入／IME／clipboard 及直接 text/save 触发 live-popup 撤销的因果仍未覆盖，EDIT-13 仍 Partial。

源码：[IO／HTTP 实现](../../vendor/gacui/Import/GacUI.cpp)中的 RunIOCommandOnNativeWindow、MiniHttpAutomationService；[fixture](../../tests/smoke/gacui_close_exit_http_smoke.cpp)、[HTTP helper](../../tests/smoke/gacui_close_exit_automation.ps1)、[native session](../../tests/smoke/gacui_close_exit_native.ps1)、[supervisor](../../tests/smoke/run-gacui-close-exit-smoke.ps1)。具体平台观察及历史诊断见[生命周期证据](../../docs/gacui-close-exit-lifecycle.md)。
