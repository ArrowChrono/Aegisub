# Gac 文档接入与 native 验收边界

- 普通 Open、Recent、启动文件等是不同消费者，应汇入同一个 replacement/adoption owner；不要复制 loader、dirty 决策、备份或 MRU 逻辑。输入选项阶段属于这次请求，取消不等于成功读取空文档。
- UI 对话框、异步 reader 和结果发布分别拥有状态。对话框的 open 与 deferred-completion pending 都须受门禁保护；交付时校验 lifetime 和原文档身份，不能让旧选择采用到新 owner。
- 主队列 FIFO 不保证前一任务已完成：native modal loop 可以重入队列。使用真实完成 callback；移交所有权与开始下一阶段应相邻。测试不能假定关闭只投递一个回调；截取关闭前已有批次，避免顺带消费后来的 worker adoption。
- worker 使用独立拥有的配置快照。除显眼的解析选项外，还要追到默认分辨率、样式目录及样式内容；仅保存目录名仍会在后台读取可变共享状态。优先复用现有初始化器生成拥有的 seed，不加全局覆盖或第二套默认规则。
- 区分 native 窗口出现、modal 结束、HTTP 可响应、主窗口句柄绑定、几何可操作和文档采用。原生通知可能阻塞 HTTP；先用实际 native receipt 处理通知，再恢复新鲜 Controls 与输入。
- 验证 HWND 的归属不等于绑定 helper 用于 Resize/输入的 HWND。恢复后从实际 Controls 绑定并核对同一 owner；Resize 后重新取得同一窗口快照再验证几何、截图和输入，不拿旧树对比新像素，不靠容差或重试绕过观测错误。
- 不从抽象按钮枚举猜测原生 child ID。核对当前平台的完整语义、控件集合、PID、owner 和 HWND；运行观察到的 ID 不应提升为跨平台常量。
- E2E 的 worker 与 supervisor 是两个契约。执行前对齐 case、process phase、退出数量和共享校验入口；报告校验可用真实保留 artifacts 离线验证，但必须与新 native 运行区分。
- 配置接受、worker 快照和正常退出落盘是不同边界；用真实对话框及内容证明内存设置，用不同于初值的设置验证退出和重启持久化，不为测试添加即时 Flush。
- 测试对象也有契约：PowerShell 类型化参数与局部变量不能仅靠大小写区分；缓存序列化对象改字段后先更新缓存；精确写盘验证不能借用会 trim 的读取器。真实 UI fixture 应同时提供完整默认配置及其 Path 等 owner，不逐个补键或关闭备份来掩盖缺失依赖。
- 保留全部失败、原始退出码、源码/二进制/配置绑定和实际覆盖。worker 成功、离线校验成功不等于原始 CTest 绿色；额外运行不重置已用预算，耗尽后须重新授权。

具体证据与环境细节留在 [startup 记录](../../docs/gacui-startup-intake.md)和 [TXT 记录](../../docs/gacui-txt-intake.md)；本文件只保存可复用规则，不保存机器路径、进程号或临时运行目录。
