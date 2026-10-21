# Gac 文档接入与 native 验收边界

- 普通 Open、Recent、启动文件等是不同消费者，应汇入同一个 replacement/adoption owner；不要复制 loader、dirty 决策、备份或 MRU 逻辑。输入选项阶段属于这次请求，取消不等于成功读取空文档。
- 当前视频字幕接入不是普通 Open 后再拒绝关联媒体：在共享 adoption owner 用显式策略区分普通 fresh UI、reload restore UI、current-video fresh UI；后两者在同一 RAII 边界保留媒体并禁止关联文件替换与 active-line seek。当前来源结果在备份、采用和 MRU 前核对 owned path、source generation、open revision 和 weak lifetime；同路径重开或取消的新 open 尝试也会使旧结果失效。stale success 不能触发采用后的编辑字段刷新。
- UI 对话框、异步 reader 和结果发布分别拥有状态。对话框的 open 与 deferred-completion pending 都须受门禁保护；交付时校验 lifetime 和原文档身份，不能让旧选择采用到新 owner。
- 主队列 FIFO 不保证前一任务已完成：native modal loop 可以重入队列。使用真实完成 callback；移交所有权与开始下一阶段应相邻。测试不能假定关闭只投递一个回调；dispatch 的异常转发也可能另投主队列回调，须在同一截止时间内观察真正错误交付；截取关闭前已有批次，避免顺带消费后来的 worker adoption。
- worker 使用独立拥有的配置快照。除解析选项外，还要追到默认分辨率、样式目录、实际样式内容及媒体 timecodes；只保存目录名或借用 FPS 指针仍依赖可变状态。复用现有初始化器生成拥有的 seed，不加全局覆盖或第二套默认规则。
- 旧 void reader 的正常返回未必表示成功，取消也可能留下默认样式、零行结果。新消费者须用显式结果区分取消与有效空输入，在 adoption owner 转译取消，不从行数猜测，也不顺带改写全部旧消费者的契约。样式导入只提供默认样式候选，不拥有文档 replacement；不要把普通文档的取消转译机械套到它。
- worker 等待 UI 选择时，取消、结果和异常须在同一 reply 状态结算；queued owner 失效也要释放等待，停止后不能再显示旧请求。UI 构造失败先在拥有层回滚门禁，再把异常交给 worker；worker 已返回后发生的意外 UI 异常不能存进无人等待的 reply。
- worker 同步借用 importer 栈执行 UI runner 时，须区分 queued 撤回与已接受运行：前者停止后可释放等待并禁止迟到执行，后者必须等实际任务和清理完成才能返回，不能以取消先释放借用栈。运行异常先于普通取消交付；元数据扫描、指纹和提取 progress 是不同边界，不从提取可取消推断全程有界延迟。
- reader 可成功读取不代表源格式有 writer；只读容器接入须核对默认启用的源备份与转换保存边界。UI fixture 中宿主拥有的 controls 必须先于其借用模型销毁，断言异常路径也一样；不能靠正常路径通过忽略 unwind 后的悬空引用。
- 区分 native 窗口出现、modal 结束、HTTP 可响应、主窗口句柄绑定、几何可操作和文档采用。原生通知可能阻塞 HTTP；先用实际 native receipt 处理通知，再恢复新鲜 Controls 与输入。
- 验证 HWND 的归属不等于绑定 helper 用于 Resize/输入的 HWND。恢复后从实际 Controls 绑定并核对同一 owner；Resize 后重新取得同一窗口快照再验证几何、截图和输入，不拿旧树对比新像素，不靠容差或重试绕过观测错误。
- 不从抽象按钮枚举猜测原生 child ID。核对当前平台的完整语义、控件集合、PID、owner 和 HWND；运行观察到的 ID 不应提升为跨平台常量。
- E2E 的 worker 与 supervisor 是两个契约。执行前对齐 case、process phase、退出数量和共享校验入口；报告校验可用真实保留 artifacts 离线验证，但必须与新 native 运行区分。
- 可滚动列表的标题、单个标签及正尺寸包含不等于 viewport 已排布；回收项可能暂时重叠在同一位置。须在原有截止时间内核对同一列表的实际可见行顺序、不重叠及祖先/native 裁剪，再发布 targets；截图前后的不同快照不能互证几何。
- 配置接受、worker 快照和正常退出落盘是不同边界；用真实对话框及内容证明内存设置，用不同于初值的设置验证退出和重启持久化，不为测试添加即时 Flush。
- `loading == false` 不等于完成 adoption 的所有 UI 发布；等待同一 source/revision/行身份的实际字段、模式、旧 UI draft 清除、MRU 和 owner 门禁全部 ready，再作精确最终断言。ASS 序列化的 extradata 引用前缀不是可编辑 Text；完整事件/元数据与 native 编辑正文须有各自独立 oracle，不能删除元数据断言或随意剥离标签。
- 测试对象也有契约：PowerShell 类型化参数与局部变量不能仅靠大小写区分；动态作用域中的场景局部变量也不能遮蔽共享 HTTP route、session、计时器等宿主状态；缓存序列化对象改字段后先更新缓存；精确写盘验证不能借用会 trim 的读取器。跨线程异常可被运行库复制，验证精确类型、消息和拥有的标记 payload，不用 exception_ptr 地址相等代表传播身份。时间值的隐式转换可能按 ASS 厘秒舍入，精确帧边界应读取原始毫秒，而非放宽独立 oracle。真实 UI fixture 应同时提供完整默认配置及其 Path 等 owner，不逐个补键或关闭备份来掩盖缺失依赖。
- 同一输入有多个交互阶段时，按 reader 的真实依赖排序；TXT 为 charset→选项→接受设置快照→worker，MicroDVD 为 charset→格式验证→内嵌或所选 FPS。接受的共享选项不是请求失败时可回滚的临时草稿；编码仍只属于本次读取。为 frontend 已选值提供明确的 owned 模式，不启动无意义 worker 或复制 replacement owner。
- 显式字符集是单次读取策略，不等于改变自动检测、MRU、重启或保存编码；只向实际消费该参数的 reader 提供该入口。编码名是数据，选择请求的 title/message 则可能是 msgid 或已本地化文本，按既有请求契约在呈现层处理，不能统一二次翻译。错误字符集未必报错，应以确实不可转换的输入验证错误路径。
- 字幕 renderer 的实例 revision 不是内容呈现 revision：可复用 provider 的文档替换不要求重建 renderer。要证明新字幕真实呈现，关联同一 source/frame 的新 accepted frame、upload、draw revision 以及无 pending／实际宿主；旧 provider 身份可以合法不变。
- 保留全部失败、原始退出码、源码/二进制/配置绑定和实际覆盖。worker 成功、离线校验成功不等于原始 CTest 绿色；额外运行不重置已用预算，耗尽后须重新授权。

具体证据与环境细节留在 [startup](../../docs/gacui-startup-intake.md)、[TXT](../../docs/gacui-txt-intake.md)、[MicroDVD](../../docs/gacui-microdvd-intake.md)、[Matroska](../../docs/gacui-matroska-intake.md) 和 [charset](../../docs/gacui-charset-intake.md) 记录；本文件只保存可复用规则，不保存机器路径、进程号或临时运行目录。
