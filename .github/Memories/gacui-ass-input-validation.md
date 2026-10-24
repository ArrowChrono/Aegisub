# ASS 输入特有边界

- smart Home/End、配对／close-skip／空对 Backspace 和双击复用 shared subtitle_edit_ops；只在必要的 EditorWindow 薄策略接入，不另建 history。只有 pos/move 名称的重复双击是两阶段，不推广到所有 tag。
- 重复双击状态绑定 source、行和当前文本，编辑、其他位置导航／点击、失焦、加载／重绑／退休即失效；同一双击序列中的 MouseDown 不能盲目重置状态。
- Alt host 可能先消费 Alt+Home/End；负例从 interior caret 验证，用真实 token Esc 退出菜单。默认 timing digit-overwrite 会消费非数字，需验证非法草稿时先建立实际 invalid draft，不改默认配置求绿。
- 独立 grid click 各自构造 event args；Execute(T&) 不会清 handled，不能复用已处理对象。
- 官方 IO 双击含 Up 前 held Move，不等于静止 native 双击。相同 owner/文本/点的对照及 physical-input 限制见[自动化边界](gacui-automation-boundaries.md)；不要修改坐标或选区掩盖事件差异。
- 普通正文 word fallback 经 OnBodyDoubleClick→agi::ass::SplitWords；绕过 AppRuntime 的轻量 fixture 须提供 Boost.Locale 分词 facet，message-only locale 不够。全局 locale 修改须限 scope 并还原，不假定初始 locale 名称。
- 直接消费 Boost locale API 的 target 直接链接 Boost::locale，继承其 DLL ABI 编译要求；不能靠静态库 LINK_ONLY 或硬编码宏绕过依赖所有者。
- Ctrl+A 后输入 { 会合法包裹选区，不是替换全文。需要替换先清空；需要一次 Undo 的独立草稿场景，选择真实单一事务，不循环 Undo 到碰巧相等。

文本单位、焦点／历史见[共享编辑器](gacui-shared-editor-route.md)。精确场景、对照、失败和历史运行范围见[ASS 验收](../../docs/gacui-ass-input-acceptance.md)；各项结论只绑定其实际受测版本。