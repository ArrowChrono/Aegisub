# Close／Exit 生命周期

- File subtitle/close 与 app/exit 走同一既有 window.Close() 流程，以实际窗口 enabled 状态作 live guard；这是当前单窗口工作区关闭，不是多文档管理。
- 分开观察未保存提示 Cancel／Discard／Save、未命名 Save As 取消、写入失败、Preferences pending/Cancel 和正常退出；取消不得丢正文、精确 timing draft 或自定义颜色。
- 保存前 timing draft 的应用与磁盘写入成功不是同一事务：写盘失败可能已应用内存时间，同时磁盘原字节必须保留。完整 ASS 内容和序列化舍入分别核对。
- close 需取消／join reader，再处理本轮真实提示；暂扣的 queued completion 在取消关闭后释放，仍不得采用旧 replacement。核对实际 worker／请求身份，不把 loader idle 当 UI 已完整刷新。
- 终态须核对真实 WindowClosed、loader／workspace／queue／runtime 的 teardown 和原 process handle 的正常退出；不是成功发出关闭消息或随后强杀。
- 重启复用前一正常退出的 profile 和已保存文件，核对 config/hotkeys/MRU／颜色，不用独立 seed 假装持久化。

AutomationService＋HTTP、私有桌面、native 身份、不可变快照、呈现边界及历史诊断限制统一见[自动化边界](gacui-automation-boundaries.md)。
六个精确场景、原失败、实际绑定和未覆盖范围见[生命周期验收](../../docs/gacui-close-exit-lifecycle.md)。旧 error170／底层 provider 原因未确诊，不因一次完整通过宣称普遍修复。