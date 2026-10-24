# Windows 拖放入口

- 字幕候选和主／副目的地由[项目输入](gacui-project-input-boundaries.md)处理，不按列表顺序连续替换主文档；普通 replacement 规则引用[intake](gacui-intake-acceptance-boundaries.md)。
- 空列表是 no-op，空元素不能变当前目录。标签用文件名和最短可区分父目录后缀，full path／index 映射独立拥有；可读性检查引用[呈现与几何](gacui-automation-boundaries.md#呈现与几何)。
- Windows adapter 只拥有注册、subclass 和 HDROP 消费。先复制全部 Unicode 路径并释放 HDROP，再交付／报错；报告可重入消息循环，callback 快照覆盖 target teardown。
- owner teardown 前 detach，WM_NCDESTROY 后不借旧 HWND；真实初始化／replacement 门禁决定交付，阻塞 drop 仍释放 payload，不排队重放。
- PostMessage 成功只证明运输；以 PID/HWND/registration 及实际选择／adoption 建证。系统消息级操作与物理输入的区分引用[自动化边界](gacui-automation-boundaries.md#传输与桌面)。

源码：[native_file_drop](../../src/ui/gacui/native_file_drop.cpp)、[workspace_window](../../src/ui/gacui/workspace_window.cpp)。完整场景见[拖放记录](../../docs/gacui-file-drop.md)。