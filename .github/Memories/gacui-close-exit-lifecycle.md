# Close／Exit GUI 生命周期边界

- `exp-probe-gac` 的 `gacui_close_exit_gui_smoke` 已完整通过六场景／六次正常退出，30 快照／33 BMP；实际绑定、原失败及未知项见[收口记录](../../docs/gacui-close-exit-lifecycle.md)。不以旧 headless／独立模块结果代替组合或重启验收。
- File Close／Exit 共用现有窗口关闭与 live enabled guard；不是多文档管理。正文、精确 timing draft、Preferences pending/Cancel、保存失败、loader join／旧 completion、正常退出持久化必须分开观察。
- GacUI 操作用 AutomationService＋HTTP；系统对话框保留精确 PID/TID/editor owner、活动 sequence、完整消息、native 与同 HWND UIA、输入前 live guard。私有非交互 desktop 不占当前鼠标键盘；权限失败不靠改 ACL／切桌面掩盖。
- `Queued` 不是提交，完整 Controls 不是异步作业完成。测试的 nested wait 要允许服务 UI 队列推进；纯观察层必须 mouse-transparent。菜单续键发给建立导航状态的 owner listener，不是 popup listener。
- 状态用 sequence／transition 不可变完整快照；HTTP 原字节严格 UTF-8，入口已取消必须拒绝。Preferences Controls 实测深度131，限256解析并保留 response 原字节，不能 depth100 重序列化截断；其他 JSON 上限不泛化放宽。
- API 答案与物理控件 ID 不等价。本平台 only-OK 逻辑1／物理及 UIA2，proof 分开记 `button_id`／`native_button_id`；JSON map keys 必须 string。不要由 API enum 或 caption 猜实际子窗口。
- UIA 只对完整 native 树中已证明的行动 HWND 定点读取，scope 明记 `native-action-HWNDs`，不把选中项冒充全树。Open 实测为 direct-root ComboBoxEx32(1148)→ComboBox(1148)→Edit(1148)，不能把 Toolbar1001 或隐藏 Edit 当 fallback；输入前重验三级链和 writable Value。
- 连续播放的初始 current-target acceptance 与截图后的下一帧 pending 是不同边界。独立 acceptance 文件仍须严格 current；媒体快照在 owner capture 后读，所有非负、claimed-current、完整稳定 owner 和 publication 单调断言保留，并从 acceptance 连到首 post snapshot。不能容许 `-1`、暂停时钟或去掉断言求绿。
- 离线正例必须经过修改的 caller：只跑未改的 Assert-Media 不能证明接线修复。本批实际 AST 执行初始化／snapshot 两个分支，负例核 owner、drawn/upload revision 和 present 回退；AST 从函数 Body 搜索，输出允许 wrapper 解析后的 artifacts 绝对路径，但内容不得硬编码本地路径。
- 保留每次 FAIL、准备停止和 primary/cleanup/staging，追加额度累计不归零。本轮 GUI6/6、offline8/8、live诊断2/2均已耗，**不自动重跑**。旧 error170 根因仍未知；本次未复现不叫修复。Shell FindAll 调用位置有证据，底层 provider 原因未确诊；定向 UIA 完整通过不证明通用 provider 或所有平台无问题。
