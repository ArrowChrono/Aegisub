# ASS 输入特有边界

- smart Home/End、配对／close-skip／空对 Backspace 和双击复用 shared subtitle_edit_ops，只在 EditorWindow 薄策略接入；仅 pos/move 名称的重复双击为两阶段。
- 重复双击状态绑定 source、行和当前文本；编辑、其他位置导航／点击、失焦、加载／重绑／退休即失效，同序列 MouseDown 不能盲目重置。
- Alt host 可能先消费 Alt+Home/End；负例从 interior caret 验证，用 token Esc 退出菜单。默认 timing digit-overwrite 消费非数字，非法草稿场景须先建立实际 invalid draft。
- 独立 grid click 各建 event args，Execute(T&) 不清 handled。IO 双击与 native 序列的差异按[输入与完成](gacui-automation-boundaries.md#输入与完成)处理。
- 普通正文 word fallback 经 OnBodyDoubleClick→agi::ass::SplitWords；绕过 AppRuntime 的 fixture 仍须提供 Boost.Locale 分词 facet，message-only locale 不够。全局 locale 限 scope 并还原，不假定初始名称。
- 直接消费 locale API 的 target 链接 Boost::locale，继承 DLL ABI 编译要求，不依赖静态库 LINK_ONLY 或硬编码宏。
- Ctrl+A 后输入 { 会包裹选区；需替换先清空，需一次 Undo 则建立真实单一事务，不循环 Undo 求相等。

- ASS call tips 的有效内容与参数原位更新；失焦／重绑取消待发布意图，关闭中的新意图等实际关闭完成后再发布。Windows 对已隐藏 popup 仍可能再次通知 WindowClosing，不能为它建立等待不到 WindowClosed 的新事务；外部关闭仅在仍 opening 时接收。屏幕锚点依赖真实挂接祖先链的 bounds，正文局部矩形不变不代表全局位置不变；沿该链订阅布局变化，不用工具栏专用偏移补偿。依据见[calltip 专题](../../docs/gacui-ass-calltips.md)。

- 块移动验收的 A1/A2 表明可见文字不是唯一 owner：主 Edit 与样式 Edit 同名，Hotkeys 的 Command 列标题与表单标签同名。必须用实际 MenuBar/MenuBarButton 或排除 ListView 的表单 Label/SinglelineTextBox，并核对祖先裁剪和当前 native client；不能凭匹配第一项选择。
- A3 把 Ctrl+Space 的 seek 焦点误作 Video context；既有 KeyboardContext 只认实际 display composition（bd8fb264ce），ToggleSeekFocus 刻意进入 seek（15ac506b71）。保留 seek 负例，再实际点击显示面并观测精确 focus/context 后验证 Video Alt 箭头；不改 SDK/键路由或延长等待。A4/I1 通过，三个失败仍保留。Gac staged Save 不生成 wx 的 generator 头，Save UI State=false 也不写 UI 属性；独立保存 oracle 应遵守实际 owning serializer。依据见[块移动证据](../../docs/gacui-ass-block-movement.md#retained-directed-failures)。

文本单位、正文事务和历史只在[共享编辑器](gacui-shared-editor-route.md#文本与历史)定义；具体场景、对照与历史结果见[ASS 验收](../../docs/gacui-ass-input-acceptance.md)。
