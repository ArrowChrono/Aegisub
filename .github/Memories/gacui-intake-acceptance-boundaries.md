# 普通文档读取与 adoption

- Open、Recent、启动、恢复等复用同一 replacement/adoption owner，不复制 dirty 决策、loader、备份或 MRU。选项取消不是成功读取空文档，空行数也不能代替显式取消结果。
- 对话框 open 和 deferred completion pending 都属于请求门禁；发布前核对 lifetime、owned path、source generation、open revision。即使同路径重开或取消，也可使旧结果失效；stale success 不得触发采用后的字段刷新。
- 普通 fresh UI、reload restore UI、current-video fresh UI 用明确 adoption 策略；后两者按同一 RAII 边界保留媒体，禁止关联文件替换及 active-line seek，不在普通 Open 后临时补救。
- worker 拥有完整配置快照，包括选项、默认分辨率、实际样式内容和 FPS/timecodes；目录名或借用指针不够。接受的共享选项不是失败时回滚的临时草稿，编码只属于本次读取。
- TXT 顺序为 charset→选项→快照→worker；MicroDVD 为 charset→格式验证→内嵌／所选 FPS。显式 charset 不改变自动检测、MRU、重启或保存编码，只提供给实际消费它的 reader。
- UI 选择的结果／取消／异常在同一 reply 状态结算；queued 请求撤回可释放等待，已接受且同步借用 importer 栈的 runner 必须等任务及清理完成才返回。异常先于普通取消交付，不把异常写进已无人等待的 reply。
- 默认样式导入只提供样式候选，不拥有文档 replacement，不能机械套用普通文档的取消转译。reader 支持不等于 writer 支持；只读格式仍须核对备份与转换保存边界。
- loading=false／新 model 不等于完整采用发布；等实际字段、模式、旧 draft 退休、MRU 和同一 owner 门禁 ready，再作严格终态断言。异步线程与主队列完成边界见[自动化边界](gacui-automation-boundaries.md)。
- UI controls 必须先于借用模型销毁，异常 unwind 同样成立。真实 fixture 提供完整默认配置与 Path 等 owner，不靠关备份或逐个补键掩盖缺失依赖。
- ASS extradata 引用前缀不等于可编辑 Text；独立保留完整文件 oracle、实际正文和精确 bookmark，不能通过剥离标签或 trim 文件规避断言。

源码入口：[EditorWindow](../../src/ui/gacui/editor_window.cpp)的 OpenPath／BeginOpenPath、[SubtitleDocument](../../src/ui/gacui/subtitle_document.cpp)。
格式场景与原始证据：[startup](../../docs/gacui-startup-intake.md)、[TXT](../../docs/gacui-txt-intake.md)、[MicroDVD](../../docs/gacui-microdvd-intake.md)、[Matroska](../../docs/gacui-matroska-intake.md)、[charset](../../docs/gacui-charset-intake.md)。