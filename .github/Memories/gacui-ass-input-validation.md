# GacUI ASS 输入验收边界

- Phase 1 的 `gacui_ass_semantics_smoke` 已在 Windows 完整通过：smart navigation、pair/global-history/draft、editing-unit double-click、policy rebind/retirement。实际版本、四个 case、原始证据与失败保全见[收口记录](../../docs/gacui-ass-input-acceptance.md)；不是完整 editor 或应用退出验收。
- workspace 的 Alt host 先于 focused text，不能把 Alt+Home/End 当普通 Home/End；从 interior caret 核对负例，用真实 token `Esc` 离开菜单，Shift+Alt 顺序有意义。metadata 有效时间的默认 digit-overwrite 会消费非数字，测试应建立实际 invalid draft，而非关闭默认配置。
- 每次独立 grid click 构造新 event args；`Execute(T&)` 不重置 `handled`，不能复用已 handled 对象或清它的标记来伪造新事件。中间选择与返回 source 行都须有精确前置断言和实际诊断。
- automation 命令名不证明 native 消息等价。official `!LeftDbClick` 在最终 Up 前插入 held Move，本链实际将 `pos[5,8]` 改为 `po[5,7]`；静止 oracle 改走实际 owned HWND 的 `MOVE→DOWN→UP→DBLCLK→UP`，单击仍为 IO。保留对照，不修坐标／selection，也不压制合法拖动。
- 普通正文 fallback 是 `EditorWindow::OnBodyDoubleClick→agi::ass::SplitWords`，不是 stock viewer 分词。轻量 fixture 绕过 `AppRuntime` 时仍须建立 shared helper 的 global Boost.Locale 前置；translation service 的 message-only locale 不能代替它。ASS scope 在原 deadline 后、输入前生成 locale，RAII 还原；记录实际 before/after facet，仅要求 after 存在，不臆断 before 或 locale name。
- 直接使用 Boost facet/generator 的测试 target 应直接链接 `Boost::locale`，继承 DLL ABI 的 `BOOST_LOCALE_DYN_LINK`／`BOOST_LOCALE_NO_LIB`；静态库 PRIVATE 依赖的 LINK_ONLY 不传 consumer 编译要求，不硬编码宏绕过依赖 owner。
- 诊断须记录 callback、后续事件与命令结束三个边界，按 click/step 追加并 flush，observer 逐次 RAII detach。核对同 window/model/line/source、实际 hit 与 native roundtrip，不用 offset／容差弥补观测错误。
- 本问题链 native10（8失败／2通过）全部保留，授权剩余0、无自动重试；变更诊断模式或 driver 不重置计数。旧 A/B 的 `acceptance_status=not_run` 不等于完整 ASS；普通 editor 与独立诊断均未在最终 patch 重跑，静态 subset 不等于全规则清零。
- 同步 HWND 消息不证明物理鼠标／真实系统队列／IME／跨平台。主题 Restore 与 close/exit 尚未开始，不能用 policy retirement 或窗口 Close 代替；新工作须独立定范围和预算。未确认共享既有 bug，不为测试改 vendor 或触发 exp-first。
