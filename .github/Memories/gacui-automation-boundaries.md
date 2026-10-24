# GacUI AutomationService＋HTTP

## 分清三层

- HTTP 是 AutomationService 的传输层。Controls 取树与 IO 执行依赖 UI 线程推进，IO 的 HTTP Queued 应答可先返回；IO 将合成事件送到指定 native window 的 listener，不是全局键鼠注入。它仍测试真实 GacUI 控件，但不等于物理输入、系统队列、IME 或剪贴板验收。
- 不需要把目标放在当前输入桌面：关闭／退出 fixture 已使用私有非输入 desktop 完成真实窗口、绘制和系统对话框流程。但 Windows 宿主仍需要 HWND、GUI 消息循环、可用的渲染环境及相应 desktop 权限，不能称为无桌面/headless。
- GacUI 控件优先用 Controls＋IO；系统 MessageBox／文件 chooser 不属于这棵控件树，用最小 owned-native handling。UIA 仅在需要证明系统控件语义时使用；CDB 是定位手段，不是每个 GUI 测试的前置。

## 桌面与所有权

- 不占用用户交互时，复用已有私有桌面 runner；目标进程、native worker 和 HWND 检查须处于对应窗口站／desktop 上下文。进程、线程、desktop handle 及关闭顺序由 session 拥有。HTTP 连接成功不证明 native helper 的上下文正确。
- 不切换输入 desktop，不以 SendInput、全局鼠标、真实剪贴板代替可定向的操作。隔离 desktop 不隔离系统剪贴板；真实交互/IME 必须另定范围。
- 系统窗口输入前核对本轮 PID、editor owner、活动请求、窗口角色、标题／消息、按钮与 live 状态；区分 API 逻辑答案和实际 child control ID，不按枚举或标题猜 HWND。
- UIA 按已证明的 native 行动 HWND 定点读取；完整 native 控件清单仍须覆盖重复／额外角色。定点 UIA 不是完整 Shell 虚拟树，不为无关 descendants 遍历扩大阻塞面。

## 输入与等待

- Queued 仅表示 IO 已排队；Controls 响应仅表示本轮树已返回。继续等待实际正文、草稿、owner、MRU 或作业身份发布，不能拿 HTTP 成功或旧状态文件证明动作完成。
- fixture 的嵌套等待必须允许服务的 UI 回调执行；主队列还可能有合法焦点和异常转发任务，不能以队列个数或清空代表 loader 完成。场景内输入／观察／作业等待受同一不可重置截止时间约束；失败后的清理另守有限 cleanup deadline，不能延长业务验收。
- 从同一实际窗口的新鲜 Controls 建立目标；验证控件 allocation、祖先裁剪和 native client 包含。Resize、重挂或 modal 返回后重新取树。正尺寸、EventuallyVisible 和 loaded 都不等于可操作／已绘制。
- 鼠标命中层、焦点 composition 与文本 owner 分别核对；纯观察层必须 mouse-transparent。菜单续键发给建立 Alt 导航状态的 owner listener，不能仅因 popup 可见就改发 popup listener。
- IO 命令名不保证与 Windows 消息序列等价。例如官方双击在 Up 前还有 held Move；需要静止双击语义时先做相同窗口／文本／坐标的有界对照，不以偏移、容差或修改选区求绿。
- 原生 modal 请求可能挡住 HTTP：按活动 native 请求处理系统窗口，再恢复新鲜 Controls。最终退出可先于最后 HTTP 应答，须以独立本轮进程 handle／退出及 teardown 收据判定，不能要求已退出 UI 继续应答。

## 读取、呈现与证据

- HTTP 正文用原始字节及严格 UTF-8 解码；入口已取消即拒绝返回，保留状态码和精确 IO 回应。JSON 保留数组、大小写键及 missing/null/false；按真实结构设有限深度，不把某个 fixture 的 256 推广给所有 reader。
- 进程内配置接受、worker 拥有快照、正常退出持久化是三个边界；不要为测试加即时 Flush。重启复用同一 profile，不能重新 seed。精确毫秒和 ASS 厘秒序列化的 oracle 分开。
- 读取、上传、绘制、布局和持续播放采样分别验证。初始 current-frame acceptance 不能套作后续每次捕获都必须等于旧 target 的条件；保留实际 source/frame/draw 身份及单调性。
- live 状态用带请求／sequence／transition 的不可变完整快照，避免覆盖正被读取的目标；不能将分享标志或原子 rename 当成并发覆盖必然成功的证明。日志不要写入被本轮文件监听器监视的输入目录。
- worker、supervisor、正常退出与清理是不同结果；空报告或缺文件不是零差异。保留原始失败、primary/cleanup/staging 和源码／二进制绑定。后来通过不证明旧 CloseDesktop 170 或底层 UIA provider 原因已修复。

源码入口：[IO／HTTP 实现](../../vendor/gacui/Import/GacUI.cpp)中的 RunIOCommandOnNativeWindow、MiniHttpAutomationService；[完整 fixture](../../tests/smoke/gacui_close_exit_http_smoke.cpp)、[HTTP helper](../../tests/smoke/gacui_close_exit_automation.ps1)、[native session](../../tests/smoke/gacui_close_exit_native.ps1)、[supervisor](../../tests/smoke/run-gacui-close-exit-smoke.ps1)。具体平台观察及历史结果见[生命周期证据](../../docs/gacui-close-exit-lifecycle.md)。
