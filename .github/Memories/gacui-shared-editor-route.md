# GacUI 共享编辑器

- 使用 stock GuiDocumentViewer＋应用控制器；不另造布局、输入或 Undo 引擎，不为测试加入产品 Lua 页。只抽取有实际消费者的共享薄层；Lua Workspace/LSP/Debug 不是既有编辑器接入的隐含范围。
- ASS 保持单逻辑段落和软换行；tag/body 是同一源文本上的 span。源、草稿、修订和字幕全局历史归 SubtitleDocument，语法投影、resize、诊断不产生 dirty/history。普通 Revision 包含选择变化，不是纯内容计数。
- edit/text/* 按实际焦点 viewer 路由；字幕 edit/undo、edit/redo、subtitle/select/all 保持字幕全局语义。metadata 单行框不属于 viewer scope；其他 multiline viewer 用自己的 stock history，不回落到字幕 Undo。
- helper UTF-8 byte offsets、SubtitleTextSelection 的固定 UTF-16 bookmark、native WString caret 分别转换，复用 text_offsets 与宿主转换；不把 Windows wchar 宽度推广为跨平台格式。
- 实际正文修改复用 UpdateText，保留 selected＋active 和全局事务；纯导航、close-skip、双击只有选区效果。grid-only 刷新不能无故清 timing draft。输入事件不等于程序化 ApplyEdit，须追到实际处理链。
- viewer rebind／controller retirement 解除订阅并清过期交互状态；模型和宿主拥有关系覆盖异常路径。共享策略不依赖 HWND/COM/UIA，Windows fixture 的通过不代表其他平台。
- Tab eligibility 走 control 祖先，EventuallyVisible 走 composition 祖先；只隐藏 composition 不一定移出 Tab 导航。控件重挂使用公开 RemoveChild/AddChild 并在中间由 RAII 拥有，不靠强制聚焦掩盖宿主错误。
- 移植旧 worktree 按当前符号、XML 和单一草稿真值整合；包含旧 HEAD 不等于包含其 dirty 功能。保留现有 intake、recovery、drop、pending/Unicode 与 replacement/adoption owner，不整份覆盖旧快照。

GUI 验证统一见[自动化边界](gacui-automation-boundaries.md)；[ASS 专属语义](gacui-ass-input-validation.md)与[配色](gacui-editor-theme-gui-validation.md)不在本文件重复。

历史实施／验收分别见[共享整合](../../docs/gacui-shared-editor-integration.md)、[ASS 实施](../../docs/gacui-ass-editor-semantics.md)、[ASS 收口](../../docs/gacui-ass-input-acceptance.md)。旧 CompileOnly/NotRun 是当时状态，不能覆盖后续独立验收，也不能反过来用后来 PASS 改写旧结果。

历史 worktree 与 ignored 证据恢复见[保全映射](../../docs/gacui-shared-editor-evidence-archive.md)。ASS 恢复引用为 refs/archive/shared-editor-closeout/ass-editor-semantics，证据归 build-dir/artifacts/shared-editor/worktree-closeout/ass-editor-semantics/；删除 checkout 不表示 ignored artifacts 已进 Git，旧 CMake cache 也不保证迁移后可直接构建。