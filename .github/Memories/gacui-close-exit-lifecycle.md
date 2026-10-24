# Close／Exit 生命周期

- File subtitle/close 与 app/exit 复用既有 window.Close()，以窗口 enabled 作 live guard；这是单窗口工作区关闭，不是多文档管理。
- 未保存提示的 Cancel／Discard／Save、未命名 Save As 取消、写入失败及 Preferences pending/Cancel 分别观察；取消保留正文、timing draft 和自定义色。
- 保存前应用 timing draft 与磁盘写入不是同一事务；写盘失败可已应用内存时间，但磁盘原字节必须保留。序列化 oracle 引用[配置与结果](gacui-automation-boundaries.md#配置与结果)。
- close 取消／join reader 后再处理真实提示；暂扣 completion 在取消关闭后释放仍不得采用旧 replacement。loader 采用终态引用[接入发布](gacui-intake-acceptance-boundaries.md#请求与发布)。
- shutdown 所有权覆盖 loader join、workspace retirement、queue drain、runtime shutdown 与 queue close；进程终态及重启方法引用[自动化边界](gacui-automation-boundaries.md)。

六个精确场景及历史诊断见[生命周期验收](../../docs/gacui-close-exit-lifecycle.md)。