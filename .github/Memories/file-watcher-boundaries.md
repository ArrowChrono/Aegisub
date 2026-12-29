# 文件监听的平台与 GUI 边界

## 依赖边界

- GUI 宿主只装配 [.NET 11 NativeAOT 服务](../../managed/Aegisub.Runtime/WatchService.cs)。[驱动](../../src/file_watch/native_driver.cpp)在首次订阅时校验私有 ABI。Linux x64 `linux-vcpkg`、`linux-xclang` Release 和 Windows x64 `/MT` 的 `static-aot-x64` 直接调用链接进宿主的入口，其他配置默认按需加载随包库。动态库一旦加载就保持驻留，包括协商失败时。加载、注册或装配失败须向调用者报告，禁止静默回退。
- [C++ 订阅](../../src/file_watch/directory_watch.h)和 [WatchedFile](../../src/watched_file_core.cpp) 不依赖 wx。主字幕、副字幕文件组和[清单来源集合](../../src/font_usage_inventory_watcher.cpp)各自持有可移动、不可复制的订阅。跨窗口共享物理监听。核心和公开 SDK 不加载该库。CLI 仅在显式 `collect --zip` 时按需调用同一运行时的 ZIP 服务，不启动监听。
- [平台适配](../../managed/Aegisub.Runtime/FileSource.cs)使用 FileSystemWatcher。托管服务负责路径匹配、物理绑定、分组去抖、有限重试和补查。C++ 保留编辑器基线、提示、Provider 刷新及清单扫描策略。详见[选型与验收记录](../../docs/directory-watch-recovery.md)。

## 所有权与事件契约

- 托管服务在锁外发布。原生回调在返回前复制批次，异步投递到 GUI 线程。投递时按 ID 和修订号复核每条通知。取消先撤销发布资格，关闭时排空在途回调，再释放接收端和主线程调度环境。旧物理绑定和过期投递均不得恢复订阅。
- 订阅跟随原路径。逐层观察可达祖先，目录消失或被替换时先恢复覆盖再补查。重命名匹配两端，允许拆成删除和创建。移动后的副本和无关写入不得触发业务回调或推迟到期。健康叶目录溢出时保留监听并重读，父级丢失通知时重建身份不确定的下层覆盖。警告保留订阅，局部失败保留健康目录。
- 普通字幕路径只要求能移走及重建所在目录。Windows 打开的子目录句柄可能阻止移动更高层目录。只在用户显式选择的递归清单范围内共享树监听，不从字幕路径或公共前缀推断工程根，不递归监听盘根、共享根或用户主目录。
- 主副字幕各组自最后一次相关变化起去抖 150 ms。恢复通知沿用原编辑器快照与保存冲突基线。主字幕禁用自动检测只调用 `ClearTargetPath()`，模态重入时保持回调所有者存活。副字幕的索引、伴随文件及适用的样式目录文件归入同一订阅。
- 字体清单先订阅再枚举，取末次相关变化后 150 ms 和首次变化后 1000 ms 的较早者请求扫描。只有覆盖变化才为观察盲区安排补扫。详见[清单契约](font-usage-inventory.md)。

## FileSystemWatcher 选型记录（2026-12-14）

选型时核对运行时 10.0.16 的非递归监听，并对照本机 SDK 11.0.101 对应的 11.0.1 源码。[公开契约](https://learn.microsoft.com/dotnet/api/system.io.filesystemwatcher?view=net-10.0) 允许一次操作产生多条通知，`Error` 同时涵盖事件丢失和监听终止。重命名必须匹配两端，允许拆为删除和创建。

| 平台 | 标准库行为及仍需处理的差异 |
| --- | --- |
| [Windows](https://github.com/dotnet/runtime/blob/v10.0.16/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.Win32.cs#L241) | 线程池处理异步读，块内配对重命名。零字节完成报告溢出后重新发起读，其他非取消完成错误停用监听。停止时关闭句柄并递增代次，仍可能有在途回调。没有公开旧句柄的 `DeletePending` 信息，需补父目录观察或身份核对。 |
| [Linux](https://github.com/dotnet/runtime/blob/v10.0.16/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.Linux.cs#L580) | 每个监听实例占用 inotify 实例和读线程，按 cookie 关联移动。取消移除 watch 并由读循环释放句柄。根目录的 `IN_IGNORED` 清理内部记录，未订阅 `IN_MOVE_SELF`。队列溢出会退出读循环，只有递归模式请求重启。[11.0.1](https://github.com/dotnet/runtime/blob/v11.0.1/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.Linux.cs#L536) 共享 inotify，报告根目录移走或删除，溢出时停掉共享实例，错误回调返回后尝试重启仍活跃的监听。需区分受影响的覆盖范围和重启盲区。 |
| [macOS](https://github.com/dotnet/runtime/blob/v10.0.16/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.OSX.cs#L434) | 多个 FSEvents 流共用运行循环，取消时撤下流。尝试配对重命名，未配对时按存在性推断。根路径过滤先于丢失标记处理，不能假定根变化可见。合并或丢失事件需要重扫，相关 `IOException` 不一定终止流。[11.0.1](https://github.com/dotnet/runtime/blob/v11.0.1/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.OSX.cs#L441) 单独处理根变化，报错后清理流。 |

Windows x64 上分别用 .NET 10.0.16 和 11.0.1 的标准库监听空目录。移走目录并在原路径重建后，分别在新旧目录写入不同文件。两秒内两个版本都只报告旧目录文件的创建和修改，监听仍显示启用。删除后立即同名重建时，两者都停用监听并报告 Win32 错误 5，不能据此区分删除和权限故障。11.0.1 的原目录普通写入对照能收到新文件通知。未触发内核溢出。上述实验仅针对 Windows 标准库。后续 Linux x64 候选库已在 Ubuntu 容器实测根替换、真实 inotify 溢出后的补查与再次写入、取消和 100 个目录的资源开销。Linux 在启动中同步报告的注册错误必须按打开失败处理，避免无限重绑。Linux 和 macOS 在运行中通过 `DirectoryNotFoundException` 报告根移动或删除，与父级目录项变化合并为一次补查。macOS 尚未实测。

Windows 服务在盘符根首次绑定时记录当前设备映射。整卷卸载可能不产生任何可见事件。新的订阅或显式重试检测到映射变化时，按根目录替换处理该卷的所有订阅。没有可观察祖先时不保证重挂自动恢复。此检查不覆盖 UNC 会话或设备映射未变的重挂。直接使用 CoreCLR 11.0.1 的 FileSystemWatcher 做过两轮独立卷重挂，均仍显示启用、未报错、收不到新写入。显式停用再启用后恢复，需由调用方决定何时重开和补查。
