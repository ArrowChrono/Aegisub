# Windows 拖放入口

- 字幕候选先显式选一条，再进入 dirty 决策；不按列表依次替换。保留候选顺序和重复，单项目混合媒体语义见[项目输入](gacui-project-input-boundaries.md)。
- 交互／异步交付前拥有规范化 Unicode 路径；空列表是 no-op，空元素不能变成当前目录。标签用文件名和最短可区分父目录后缀，full path／index 映射独立拥有。
- Windows adapter 只拥有注册、subclass 和 HDROP 消费，不加载文档。先复制全部路径并释放 HDROP，再调用交付或错误报告；报告也可能重入消息循环，callback 快照须覆盖 target teardown。
- owner teardown 前 detach，WM_NCDESTROY 后不借用旧 HWND。以真实初始化及 replacement 门禁决定交付，阻塞 drop 仍释放 native payload，且不排队重放。
- PostMessage 成功只证明运输。以实际 PID/HWND/registration 及新鲜 owner/data 验证选择与采用；消息级验证不是物理 Shell 拖动。
- 标签数据和正尺寸不保证文字可区分；重复文件名、长路径需检查实际可见文字／像素，不把 full path 的前缀裁剪当可用。

普通接入见[intake](gacui-intake-acceptance-boundaries.md)，自动化见[统一边界](gacui-automation-boundaries.md)。
源码：[native_file_drop](../../src/ui/gacui/native_file_drop.cpp)、[workspace_window](../../src/ui/gacui/workspace_window.cpp)。完整功能、场景和失败见[拖放记录](../../docs/gacui-file-drop.md)。