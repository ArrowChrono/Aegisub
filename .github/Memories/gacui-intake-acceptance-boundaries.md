# 普通文档读取与 adoption

## 请求与发布

- Open、Recent、启动、恢复共用 replacement/adoption owner，不复制 dirty、loader、备份或 MRU。取消不是读取成功的空文档，不能用行数推断取消。
- 对话框 open 和 deferred completion pending 都受请求门禁保护；发布前核对 lifetime、owned path、source generation、open revision。同路径重开或取消亦可使旧结果失效，stale success 不得刷新采用字段。
- loading=false／新 model 不等于完整采用：同一 owner 的字段、模式、旧 draft 退休、MRU 和门禁全部发布才是终态。通用调度／等待方法引用[输入与完成](gacui-automation-boundaries.md#输入与完成)。
- fresh UI、reload restore UI、current-video fresh UI 使用明确策略；后两者在同一 RAII 边界保留媒体并禁止关联文件替换／active-line seek，不在普通 Open 后补救。

## Reader 与选项

- worker 拥有完整选项、默认分辨率、实际样式及 FPS/timecodes 快照，目录名或借用指针不够。接受的共享选项不是失败可回滚的草稿；持久化测试引用[配置与结果](gacui-automation-boundaries.md#配置与结果)。
- TXT 顺序为 charset→选项→快照→worker，MicroDVD 为 charset→格式验证→内嵌／所选 FPS。显式 charset 只属于本次读取，不改自动检测、MRU、重启或保存编码，仅提供给消费它的 reader。
- UI 选择的结果／取消／异常在同一 reply 状态结算；queued 撤回可释放等待，已接受并同步借用 importer 栈的 runner 必须等任务及清理完成才返回。异常先于普通取消交付，不写入无人等待的 reply。
- 默认样式导入只提供候选，不拥有 replacement，不能套普通文档取消转译。reader 支持不等于 writer 支持，只读格式核对备份与转换保存。
- ASS extradata 引用前缀不是可编辑 Text；完整文件与正文各有 oracle，不能剥标签或 trim 文件规避断言。正文输入链／bookmark 单位见[共享编辑器](gacui-shared-editor-route.md#文本与历史)。

源码：[EditorWindow](../../src/ui/gacui/editor_window.cpp)的 OpenPath／BeginOpenPath、[SubtitleDocument](../../src/ui/gacui/subtitle_document.cpp)。
证据：[startup](../../docs/gacui-startup-intake.md)、[TXT](../../docs/gacui-txt-intake.md)、[MicroDVD](../../docs/gacui-microdvd-intake.md)、[Matroska](../../docs/gacui-matroska-intake.md)、[charset](../../docs/gacui-charset-intake.md)。