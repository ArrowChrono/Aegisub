# GacUI 共享编辑器

## 文本与历史

- 使用 stock GuiDocumentViewer＋应用控制器，不另造布局、输入或 Undo 引擎，不为测试加入产品 Lua 页；只抽有实际消费者的薄层。Lua Workspace/LSP/Debug 不属于隐含范围。
- ASS 为单逻辑段落和软换行，tag/body 是同一源文本上的 span。源、草稿、修订和字幕全局历史归 SubtitleDocument；语法投影、resize、诊断不产生 dirty/history。普通 Revision 包含选择变化，不是纯内容计数。
- edit/text/* 按实际焦点 viewer 路由；字幕 edit/undo、edit/redo、subtitle/select/all 保持全局语义。metadata 单行框不属于 viewer scope，其他 multiline viewer 用本地 stock history。
- helper UTF-8 byte offsets、固定 UTF-16 SubtitleTextSelection bookmark、native WString caret 分别转换，复用 text_offsets／宿主转换，不把 Windows wchar 宽度推广为跨平台格式。
- 观测半开文字范围时，`GetCaretBounds` 的起点用 following-side（false）、排他终点用 preceding-side（true）；否则会借用后续 emoji/异体字体的 metrics。当前投影若承诺绑定 general Revision，还须监听只发 `file_saved` 的保存边界并实际刷新，不能在 getter 中重贴 revision。依据见 [inline spelling](../../docs/gacui-inline-spelling.md)。
- 正文修改复用 UpdateText，保留 selected＋active 和全局事务；纯导航、close-skip、双击只有选区效果。grid-only 刷新不清 timing draft。真实输入事件与程序化 ApplyEdit 必须沿各自处理链建立 oracle，不能互换。

## 宿主

- 借用模型的 UI controls 先销毁、模型后销毁，异常 unwind 同样遵守。viewer rebind／controller retirement 解除订阅并清过期交互状态；共享策略不依赖 HWND/COM/UIA。
- Tab eligibility 走 control 祖先，EventuallyVisible 走 composition 祖先；只隐藏 composition 不一定移出 Tab 导航。控件重挂用公开 RemoveChild/AddChild，中间 RAII 拥有，不强制聚焦掩盖宿主错误。

GUI 验证见[自动化边界](gacui-automation-boundaries.md)，具体输入策略见[ASS](gacui-ass-input-validation.md)，配色见[主题](gacui-editor-theme-gui-validation.md)。
实施／验收：[共享整合](../../docs/gacui-shared-editor-integration.md)、[ASS 实施](../../docs/gacui-ass-editor-semantics.md)、[ASS 收口](../../docs/gacui-ass-input-acceptance.md)。
