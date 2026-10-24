# ASS 编辑器：历史 STC 差距计划

## 当前排期入口（2026-10-24）

smart Home/End、配对／skip／空对 Backspace、ASS 标签／参数／转义双击选择已实现、完成 [Phase 1 实际 GUI 验收](gacui-ass-input-acceptance.md)并合入。下面带“下一批”的矩阵与完成标准是 7052 基线的历史计划，不用于再次排开发或验收 Phase 1。

当前缺失能力及验收任务只查[迁移台账](gacui-migration-ledger.md#next-work-and-dependencies)；独立 Theme Restore 和 Close/Exit 也已有各自通过记录，新的共同边界见 ACCEPT-05。以下历史结果不改写为当时已通过。
## 实施更新（2026-10-22）

三项 policy 已在从7052bef9c创建的干净 agent/ass-editor-semantics worktree 中实现，复用共享 helper 与既有字幕 owner；新增四个同窗集成场景已先于实现落盘，新增 GUI 场景本轮仅编译、不启动 native 验收。必要构建／console测试／静态结果及未知项见[实施记录](gacui-ass-editor-semantics.md)。以下差距矩阵保留为实施前的7052审计快照；其中 smart Home/End、pairs、tag/escape double-click 已不再是源码缺失，当时尚无该轮 GUI 运行验收，后续结果由文首的 Phase 1 收口记录补充。不要据此自动启动下一批或扩大 parity。

## 计划形成时的决策与证据边界（2026-10-22）

下一批优先完成 **定位 tag → 输入或替换 → 撤销 → 切换字幕继续编辑**，只做三项 ASS policy：智能 Home/End、成对符号、标签及转义双击选择。不要重建编辑器引擎，也不把全部 STC parity 打包进一批。

本次仅做源码审计、计划和已完成 worktree 的证据保全／清理；不修改产品或测试，不构建、不运行 native，不新增验收预算。依据为已合入的 `7052bef9c` 与当前工作区实际调用链；工作区另有未提交输入／恢复等增量，审计不等于该组合已经运行验收。原 `12/0/0`、`5/1/6`、各自耗尽的 `1/1` 及更早失败保持各自版本和判定，见[整合记录](gacui-shared-editor-integration.md)。历史可行性记录不重新成为本批前置门槛。

## 按字幕工作流对照（7052 历史快照）

这里区分“已有功能”“应用 ASS policy 未接”“公共能力入口未接”和“尚未验收”；未接 ASS policy 不等于 GacUI 底层缺陷。源码链接指向实现，符号是定位依据，不以旧 parity 描述代替源码。

| 工作流 | 当前 ASS viewer | STC 实际行为与差距 | 处理顺序 |
| --- | --- | --- | --- |
| 输入正文、粘贴、换行、软折行 | **已有**：单逻辑段落、plain paste、物理换行规范化；Shift+Enter 插入源 `\N`，普通 Enter 保持字幕命令，Tab 离开 ASS | 不需要再造排版／输入引擎。真实 IME、系统剪贴板传输及非 Windows 行为仍是独立未验收项 | 保留现状及精确回归契约 |
| 撤销、选择与切换字幕 | **已有**：正文源／书签／全局历史由 SubtitleDocument 拥有；活动文本命令与字幕全局命令隔离 | 不能把 stock viewer 的 local history 当字幕第二套历史。当前 HasDraft 主要表示 timing draft，不是另存一份正文源 | 下一批必须组合覆盖，不再重构 owner |
| 识别标签与正文 | **已有部分**：自动 tokenizer/drawing/syntax foreground、背景与 caret 颜色，选项更新后重投影 | STC 还消费 syntax bold、错误背景、drawing endpoint underline；GacUI 公共 DocumentStyleProperties 已有相应属性，属于消费缺口。标点着色不是括号匹配标记 | 独立后续样式小批 |
| 从正文跳到标签／换行边界 | **ASS policy 未接**：stock Home/End 按视觉行／段落，而非 ASS 块 | STC `OnKeyDown` 使用 GetPreviousBlockStart/GetNextBlockEnd；Shift 保留原 anchor。Ctrl/Cmd 等修饰的默认语义不能被吞掉 | **下一批** |
| 键入和修正 `{…}`、`(…)` | **ASS policy 未接** | BuildAutoCloseEdit 已定义：`{` 插入配对／包住选区；`(` 仅覆盖块内自动闭合；闭合字符可跳过已有右符号；空对 Backspace 成对删除。普通正文括号与非匹配场景必须正常回退 | **下一批** |
| 选中标签、参数或 ASS 转义再替换 | **ASS policy 未接**，不能用普通 caret 移动替代词／tag 选择 | STC `OnDoubleClick` 优先把 `\N/\n/\h` 选为单元；tag／参数按 shared helper；仅 `\pos`、`\move` 名称首次选名称、重复双击扩到全 tag；正文回退 WORD 选择，不是所有标签都两阶段 | **下一批** |
| 小幅挪动覆盖块或 `\N` | **ASS policy 未接** | STC Alt+Left/Right 使用 MoveBlockAtPosition；实时文本重新 tokenize，块内选区随块移动。不是普通左右移动 | 后续独立块移动批，不夹进下一批 |
| 发现多余空格、特殊空白／控制字符 | **呈现／提示未接** | STC 复用 CharacterMarker 扫描与 render plan，按 show/error 配置设置 representation、indicator、悬停提示。不能向源中插入标记字符代替显示 | 高价值下一候选，但需源保持显示与命中契约；本次不实现 |
| 观察／修改颜色值 | 字体、四颜色对话框与 video pick **已有**；inline swatch **未接** | STC FindColorSpans/GetColorValueBounds 只绘制非 alpha、非嵌套颜色值的 hex digits；点击另有 opt-in 且要求无选区。不能宣称支持 alpha 或 transform 嵌套色块编辑 | 后置色块批，复用现有 tag 写入 owner |
| 查参数含义、拼写与同义词 | 独立 Spell Checker 已有；inline calltip/spelling/thesaurus **未接** | STC 用 agi::GetCalltip，受 App/Call Tips 控制；字符标记提示会临时占用同一 UI。SyntaxHighlight(spellchecker) 产生 spelling indicator，右键另有建议／词库／同义词 | 不需要 LSP 才能做，但不是下一批 |
| 拖动选中文本 | **未建立等价契约／未验收** | STC 有 copy/move 预览、drop 映射及撤销隔离；仅有按下拖动选择或 native window drag 不证明文本 DnD 等价 | 后置，先审计公共能力，不能先记为 GacUI bug |
| Preferences 和文本菜单 | syntax runtime option 消费 **已有**，Preferences 开关／palette 仍是禁用预览；stock Cut/Copy/Paste 公共能力存在，通用文本菜单入口尚不完整 | 这是入口缺口，不能说“高亮未实现”或“控件没有剪贴板”。ASS 菜单粘贴仍须经过应用归一化入口；不能顺带启用无 consumer 的 calltip／swatch／marker 项 | 另定小批，不与 ASS policy 批捆绑 |
| tag autocomplete／数值校验 | 普通 ASS STC 路径未找到 autocomplete API 调用；calltip 不是 autocomplete | 当前证据不支持把未来能力当成已有 STC parity。LSP、Lua Workspace、Debug 均明确不展开 | 非目标 |

### 源码依据

- [STC](../src/subs_edit_ctrl_stc.cpp)：GetAutoCloseCharacterKey / OnChar / OnKeyDown（约 278、650、673），MoveBlockUnderCaret（786），UpdateStyle（1247）、UpdateCallTip（1306）、OnDoubleClick（1551）、UpdateCharacterMarkers（1846）、UpdateColorSwatches / OnIndicatorRelease（2003、2031）。仅 pos/move 两阶段规则以 PlanTagDoubleClick 为准。
- [共享语义](../src/subtitle_edit_ops.cpp)：BuildAutoCloseEdit（456）、GetPreviousBlockStart / GetNextBlockEnd（586、648）、PlanTagDoubleClick（907）、FindColorSpans；[接口](../src/subtitle_edit_ops.h)还提供 escape、block move 和 text-drag planner。[字符标记](../src/subtitle_character_markers.h)提供与 STC 无关的扫描／计划，不应复制 wx 画法。
- [当前控制器](../src/ui/gacui/editor_window.cpp)：BodyBehavior、UpdateBody、CaptureTextSelection / RestoreTextSelection、ReplaceBodySelection、OnKey、RefreshBodySyntax；[语法适配](../src/ui/gacui/ass_syntax_style.cpp)调用 SyntaxHighlight(..., nullptr)，当前只投影 foreground。
- [GacUI 公共契约](../vendor/gacui/Import/GacUI.h)：GuiDocumentCommonInterface 的 SetCaret、CalculateCaretFromPoint、GetCaretBounds、SetSelectionText，composition 的 mouseDoubleClick，以及 DocumentStyleProperties。公共 API 可承接应用策略，但具体事件时序／命中转换仍要在实现时核对；不承诺开启一个“ASS 模式”即可完成。
- [Preferences consumer 清单](../src/ui/gacui/preferences_placeholders.cpp)与[XML](../src/ui/gacui/resources/preferences.xml)；[现有共享 helper 测试](../tests/tests/subtitle_edit_ops.cpp)已覆盖配对、导航、tag/escape、块移动等纯语义，不需要复制算法来制造另一套测试对象。

## 最小实现边界（本批已按此实现，运行验收另列）

1. **公共机械能力不动**：继续使用 stock GuiDocumentViewer 的布局、caret、selection、输入与公开事件；不改 GacUI，不加通用 framework／新的 history engine。ASS policy 放在现有控制器拥有层；只有确有重复的 offset／替换协调才抽必要薄函数。
2. **先统一位置契约**：helper 使用 UTF-8 bytes；native TextPos 是平台字符串单位，Windows 为 UTF-16；SubtitleTextSelection 固定为既有 UTF-16 bookmark，计数保留自己的现有语义。复用现有编码与书签转换，建立显式往返，不能把 byte offset 直接传给 SetCaret，也不能把 UTF-16 写死为跨平台公共格式。保留反选 anchor、CJK、组合字符、non-BMP 与 pending surrogate 门禁。
3. **只接三项策略**：Home/End（含 Shift）；配对插入／选区包裹／右符号跳过／空对 Backspace；escape/tag/parameter/pos-move 双击及正文词选择 fallback。键与字符阶段一个物理输入只能消费一次；不破坏 Tab、Enter、Shift+Enter、菜单字符抑制、metadata 与其他 viewer 的默认语义。不要搬运 wx CallAfter workaround。
4. **所有写入收口**：只把 helper 返回的最小 replacement 与目标 selection 交给现有字幕 owner 编辑事务，保留受控草稿、选择、重绑定与恢复 gate。每次实际改变正文的 pair 操作恰为一个可撤销内容事务，不得先写 `{` 再补 `}` 产生双提交；close-skip 只移动 caret，与纯导航／双击一样不产生内容 dirty 或历史。selection bookmark 的更新仍按现有契约，不把所有 revision 简化成 content-only。
5. **只加必要短状态**：重复 pos/move 双击的 armed span 绑定当前 source／行身份与当前文本；文本改变、其他导航／其他位置点击、失焦、重绑定、controller 退休时失效；同名范围内构成下一次双击的 MouseDown 保留候选。不要让旧 byte span 在新行或旧 source 上生效，也不新增后台 worker 或全局缓存。

## 完成标准与未来验收（本次不执行、不授权启动）

实施时先按现有测试规范补必要的输入接线场景，再改对应实现；不重复 shared helper 单测。发生共享 helper 的既有缺陷须遵循 exp-first，Gac 集成／事件／fixture 问题在自己的层解决，不倒灌整批功能。

- **准确语义**：在一段含 CJK/non-BMP、普通括号、多个 override block、`\pos/\move` 参数、`\N/\n/\h`、转义大括号及 drawing 的字幕上，连续定位、配对、跳过、删除、双击、替换、Undo/Redo。比较完整正文、caret/anchor、选区方向、源行身份与 metadata，而非只断言“有内容”。正文括号、未匹配符号、带修饰键、不在 tag 的点击均需明确负例。
- **事务与 owner**：纯导航／选择不新增内容历史；每次实际改变正文的配对 replacement 精确一次内容操作并可完整撤销重做，close-skip 明确为零内容操作；保存检查点、dirty、revision、timing draft gate 精确符合现有契约。切行再返回、取消 Open、重绑定及 controller 退休后不能有旧 span／callback 生效。字幕全局命令与其他 viewer/metadata 默认行为继续隔离；不为验收加入产品 Lua 页。
- **软换行与保存**：同会话 wide/narrow/restored 下相同源位置与语义保持，使用实际 allocation 和公开渲染完成边界；Save 后文件中仅有原始 ASS 源，不混入视觉标记。若要验证恢复／输入组合，必须明确纳入届时实际 committed 基线，不能借历史 12/0/0 宣称覆盖。
- **性能只测受影响链路**：位置转换／语义规划最多处理活动字幕文本，避免整份字幕 tokenize、每击键重复扫描多次或无根据加后台缓存；修改操作以当前文本 tokenize，不借上次 paint 的旧 tokens。后续场景记录短行／密集标签长行／Unicode 行的实际输入→owner 完成及语法投影耗时，区分受控操作区间与进程启动时间；目前没有纯输入 p95/p99 基线，不编造阈值或重开完整性能可行性矩阵。
- **构建与平台**：按受影响 target 构建并执行直接相关测试，涉及公共／跨模块边界时跑真实完整 C++ suite；提交前收口新增 modernize/performance 静态门禁。设计跨平台，公共逻辑无 HWND/COM/UIA；后续实际行为验证仍先限 Windows，Linux/macOS、真实 IME 等分别标为未覆盖，不以编译替代行为。
- **运行纪律**：今次没有 native 运行。后续实现就绪后如需 GUI 组合验收，另按实际风险申请短且有限的 AutomationService 场景；隔离桌面、禁截图、无独立交互会话不跑真实 IME、不重开 UIA 专项。首错保留、总截止不重置，不用同类反复启动求全绿。

## 已完成 worktree 与证据

完成 worktree 的清理结果、原路径到保全路径的映射，以及源码快照恢复入口统一记录在[证据保全与清理记录](gacui-shared-editor-evidence-archive.md)。清理不会更改历史结果、预算锁或接受候选的字节；旧工作树里的文档／runner 相对路径需要按 owner 映射查找，不对历史 runner 做原地重写或重跑。
