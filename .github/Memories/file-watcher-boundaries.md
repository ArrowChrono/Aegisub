# 文件监听的平台与 GUI 边界

## 依赖边界

- `FileSystemWatcherBackend`、事件契约及 `WatchedFile` 的目标过滤／去抖核心保持与 wx 无关。平台 I/O 和 GUI 投递放在公共 core 之外。
- `src/watched_file_win.cpp` 当前是 Windows **GUI 宿主后端**，不是完全不依赖 wx 的 Win32 库。它使用原生目录 I/O，但仍依赖 `wxEvtHandler`、`wxThreadEvent` 和 wx 应用的待处理事件管理，将通知投递到 GUI 线程。“使用原生 I/O”不等于“完全 wx 解耦”。
- `WatchedFile` 由调用方显式注入后端，方便无 wx 的核心测试使用可控后端。保留 `CreateNullFileSystemWatcherBackend()`，供非 Windows 且缺少 wxFSWatcher 的构建回退。
- 现有 `CreateWxFileSystemWatcherBackend()` 工厂在 Windows 分派到该后端，非 Windows 保留 wx 实现。修改会影响现有主／副字幕监听及字体清单，不只影响新增窗体；不能把公共单元测试通过等同于所有调用者的 native E2E 已验证。

## 所有权与事件契约

- 后端独占目录／事件句柄、overlapped 操作及缓冲区、工作线程和 GUI 事件接收端。listener 为借用，仅在 GUI 线程访问；排队通知拥有自身路径和错误文本，不借用原生缓冲区。
- Reset 先撤销 listener，再发停止信号、取消并 drain 未完成 I/O、join 生产者，随后从 wx pending-handler 列表移除接收端并清理排队事件，最后释放句柄和存储。首次读请求已提交但线程构造失败时，回退路径同样必须 drain。
- 快速删除／同名重建时，检查旧句柄的 `DeletePending`。当前路径重新存在，不能证明旧句柄仍对应有效目录。确认删除则发目录 `Deleted`；后台监听期间的 I/O 错误通过调用者错误通道保持可见，不经全局日志弹出模态框；初始化失败仍走既有日志通道。
- 单文件监听区分目标路径和当前有效订阅。自身目录被删除时保留目标，清除绑定并去抖通知目标变化。终止性错误先使绑定失效，再转发给调用者。wx 的 `IsError()` 也包含非终止警告，警告只转发，保留订阅。下次显式设置同一路径必须重新订阅；不轮询、不监听祖先目录。
- 主字幕在禁用外部变更检测时只调用 `ClearTargetPath()`。模态对话框可嵌套进入选项回调，不能在仍使用去抖定时器的调用栈中销毁 `WatchedFile`。
- `Invalidated` 表示目录通知有丢失，原订阅仍在工作。单文件调用者收到自身目录的溢出通知时重读目标。无关目录溢出和普通目录修改不触发重读。
- 默认后端的字体清单每个目录使用独立 listener。警告只更新诊断；终止错误只标记对应订阅，下次核对只重建该目录。字体清单先监听来源的父目录，再由 `Scan` 补齐最近存在祖先及枚举到的目录。相关通知按末次变化后 150 ms 和首次变化后 1000 ms 中较早的时间请求扫描。健康溢出只触发内容重扫，保留订阅。`UpdateDirectories` 返回覆盖变化时窗口才为观察盲区安排补扫。目录删除、同名替换、终止错误和计划增删仍需核对覆盖。
- 同一原生通知块内相邻 rename 配对保留旧、新路径；跨块或未配对通知允许表示为删除和创建，但已有调用者仍须感知两端受影响路径。

源码入口：[公共接口](../../src/watched_file.h)、[公共目标处理](../../src/watched_file_core.cpp)、[平台分派](../../src/watched_file_wx.cpp)、[Windows GUI 后端](../../src/watched_file_win.cpp)、[清单订阅](../../src/font_usage_inventory_watcher.cpp)、[窗口补扫](../../src/dialog_font_usage_inventory.cpp#L766)。

## FileSystemWatcher 选型记录（2026-12-14）

按 [CI 的 .NET 10 系列](../workflows/gha-ci.yml#L87) 核对运行时 10.0.16 的非递归监听，并对照本机 SDK 11.0.101 对应的 11.0.1 源码。[公开契约](https://learn.microsoft.com/dotnet/api/system.io.filesystemwatcher?view=net-10.0) 允许一次操作产生多条通知，`Error` 同时涵盖事件丢失和监听终止。重命名必须匹配两端，允许拆为删除和创建。

| 平台 | 标准库行为及仍需处理的差异 |
| --- | --- |
| [Windows](https://github.com/dotnet/runtime/blob/v10.0.16/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.Win32.cs#L241) | 线程池处理异步读，块内配对重命名。零字节完成报告溢出后重新发起读，其他非取消完成错误停用监听。停止时关闭句柄并递增代次，仍可能有在途回调。没有公开旧句柄的 `DeletePending` 信息，需补父目录观察或身份核对。 |
| [Linux](https://github.com/dotnet/runtime/blob/v10.0.16/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.Linux.cs#L580) | 每个监听实例占用 inotify 实例和读线程，按 cookie 关联移动。取消移除 watch 并由读循环释放句柄。根目录的 `IN_IGNORED` 清理内部记录，未订阅 `IN_MOVE_SELF`。队列溢出会退出读循环，只有递归模式请求重启。[11.0.1](https://github.com/dotnet/runtime/blob/v11.0.1/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.Linux.cs#L536) 共享 inotify，报告根目录移走或删除，溢出时停掉共享实例，错误回调返回后尝试重启仍活跃的监听。需区分受影响的覆盖范围和重启盲区。 |
| [macOS](https://github.com/dotnet/runtime/blob/v10.0.16/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.OSX.cs#L434) | 多个 FSEvents 流共用运行循环，取消时撤下流。尝试配对重命名，未配对时按存在性推断。根路径过滤先于丢失标记处理，不能假定根变化可见。合并或丢失事件需要重扫，相关 `IOException` 不一定终止流。[11.0.1](https://github.com/dotnet/runtime/blob/v11.0.1/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.OSX.cs#L441) 单独处理根变化，报错后清理流。 |

Windows x64 上分别用 .NET 10.0.16 和 11.0.1 的标准库监听空目录。移走目录并在原路径重建后，分别在新旧目录写入不同文件。两秒内两个版本都只报告旧目录文件的创建和修改，监听仍显示启用。删除后立即同名重建时，两者都停用监听并报告 Win32 错误 5，不能据此区分删除和权限故障。11.0.1 的原目录普通写入对照能收到新文件通知。未触发内核溢出。上述实验仅针对 Windows 标准库。后续 Linux x64 候选库已在 Ubuntu 容器实测根替换、真实 inotify 溢出后的补查与再次写入、取消和 100 个目录的资源开销。Linux 在启动中同步报告的注册错误必须按打开失败处理，避免无限重绑。Linux 和 macOS 在运行中通过 `DirectoryNotFoundException` 报告根移动或删除，与父级目录项变化合并为一次补查。macOS 尚未实测。

Windows 候选服务在盘符根首次绑定时记录当前设备映射。整卷卸载可能不产生任何可见事件。新的订阅或显式重试检测到映射变化时，按根目录替换处理该卷的所有订阅。没有可观察祖先时不保证重挂自动恢复。此检查不覆盖 UNC 会话或设备映射未变的重挂。直接使用 CoreCLR 11.0.1 的 FileSystemWatcher 做过两轮独立卷重挂，均仍显示启用、未报错、收不到新写入。显式停用再启用后恢复，需由调用方决定何时重开和补查。

**保留现有 C++ 发布默认值。** [Windows C++ 对照](../../tests/support/directory_watch_win.cpp) 已通过与 NativeAOT 共用的目录恢复、独立取消、字幕与清单共享工程范围、局部注册失败重试等测试。它仅链接进开启候选的 Windows 测试程序，不作为 GUI 后端。NativeAOT 方案可将 `watched_file_win.cpp` 的异步读、取消和解析，以及 `watched_file_wx.cpp` 的平台适配交给标准库，GUI 仍依赖 wx。两个候选都用父目录观察补足旧版无法识别移走的情形。首个服务还需维护版本化 UTF-8 ABI、批次复制、跨线程投递与取消排空、每个平台和架构的工具链、符号、打包、更新及真机测试。现有[加载器](../../libaegisub/common/native_library.cpp#L383) 默认卸载，复用 [SceneChange 的接口校验](../../src/scenechange_native_runtime.cpp#L23) 仍须单独管理[不可卸载的 NativeAOT 库](https://learn.microsoft.com/dotnet/core/deploying/native-aot/libraries)。当前无法证明总维护成本下降。仅在 `WITH_DIRECTORY_WATCH=ON` 候选构建中由 GUI 宿主按需加载 .NET 11 NativeAOT 服务。主副字幕按文件组、清单按来源集合共享订阅。候选内部重绑不重设编辑器基线，加载失败不静默切换。服务关闭先于主线程投递环境，库加载后始终驻留。详见[验收记录](../../docs/directory-watch-recovery.md)。
