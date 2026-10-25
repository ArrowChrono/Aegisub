# C — PREF-04 剩余呈现消费者（只读调查）

## 0. 基线、范围与结论

- 固定 Aegisub baseline：`9a7c4b4179607b57f6ab3e0120765bf868c83339`。本文的应用源码、配置和既有文档均来自该提交的独立 worktree；不引用 NumericSpinner 未提交内容。
- pinned stock Gac：`1351fc7fba67c467a058023a58abff1d1f4f6a83`（baseline 的 `vendor/gacui` gitlink）。只读本地 Git 对象，不初始化子模块，不修改 vendor。
- 本轮只读源码、历史和文档；构建、测试、GUI、native、诊断、网络、依赖安装均未执行。本文的“可实施”是源码就绪判断，不是功能已实现或 GUI 已验收。
- **只推荐一个有限候选：`Colour/Subtitle/Syntax/Underline/Drawing Endpoint` 的普通 ASS 正文曲线端点下划线。分类：真正缺少 Gac option-driven 呈现消费者，可以进入有限实施。** 共享端点分类和 stock underline 均已存在，缺口在应用投影、刷新订阅和 Preferences pending 接线。不重新实施已经交付的 syntax foreground/theme。
- marker/error-hint 的 `GAC-EDITOR-MARKER-001` 继续搁置；不研究或提出绕过。swatch、karaoke、advanced visual 保持原 deferred 状态，不因本报告变成实施任务。

## 1. 既有知识与本批新增确认

既有文档已经知道：

1. `docs/gacui-preferences-remaining.md` 的 Current source reconciliation 与 Shelved marker consumer 章节说明：disabled control 数不是缺失能力数；syntax/theme、calltip、spelling、thesaurus、Margin Spin Step 等已有各自交付范围；marker 被用户搁置。
2. `docs/gacui-editor-colors.md:17-21` 已明确列出 foreground 与字符计数背景 consumer，并明确 endpoint underline、独立装饰和色块未接入。
3. `docs/gacui-ass-style-projection.md:3-18,28-40` 记录最初 foreground-only 投影边界。其“spelling indicators 未实现”属于该历史增量，不能覆盖 baseline 中后来实现的 spelling；本批以当前 `ass_syntax_style.cpp:48-63` 为准。
4. `.github/Memories/gacui-editor-theme-gui-validation.md` 说明 saved RGB、pending Restore、Apply/Cancel、caret 和 stock selection 的已知契约；不将只读颜色预览当作全套逐色编辑。

本批新增的是：

- 从真实 option key、descriptor 数组位置、XML binding，到 wx 设置及 Gac run 构造，确认 endpoint underline 的**完整最小缺口**，而非只见灰控件。
- 核对 stock 的公开 `DocumentStyleProperties::underline` 和实际渲染链，确认不需要 SDK 扩接口。
- 核对 wx syntax-off 分支，确定 endpoint underline 必须随 syntax-off 消失，不需重新选择产品语义。
- 给出独立 literal range oracle（包括 UTF-8 / UTF-16 差别和端点数字间空格）及对全局 history / timing draft 的不变式。
- 将 `Colour/Subtitle/Syntax/Background/Error` 区分为已经存在的**字符计数背景**与尚未接入的 token 背景，避免把整项或整个 syntax 家族误判为没有 consumer。

## 2. descriptor 不是功能完成度

`src/ui/gacui/preferences_placeholders.cpp:112-195` 是 Interface / Colors 的来源描述；其中 `source_guard`、`source_line` 保存 wx 来源信息，不是 Gac 运行时可用性证明，且来源行号不等于当前 `src/preferences.cpp` 行号。

数据流为：

`fields[]` → `ReadPreferencesPlaceholderSnapshot`（同文件 `288-315`，按数组 index 读取 typed option 并格式化）→ `PreferencesDialog::Load`（`src/ui/gacui/preferences_dialog.cpp:1459-1470`）→ `PreviewValues[index]`。

实际 editable 路线是另一条：XML observable pending → `CaptureInterfaceDraft` / `CaptureColorsDraft`（同文件 `1117-1150`）→ `Apply`（`1754-1767`）→ `WritePreferencesOptions`（`src/ui/gacui/preferences_options.cpp:357-599`）→ option notifications / config Flush → 实际 consumer。

具体反例：endpoint descriptor 在 `preferences_placeholders.cpp:162`，当前 snapshot index **128**；XML stable name 却为 `previewValue130`，`src/ui/gacui/resources/preferences.xml:2341-2348` 实际绑定 `PreviewValues[128]`。不能按 `130` 推断 key 或完成状态。

## 3. 按实际消费者排除重复立项

以下 key 集合逐项按表中给定 suffix 展开；共同 owner / 生命周期相同才合并。本清单针对当前 PREF-04 descriptor 及其相邻已知配置；不扩展为全部未暴露 syntax Bold 配置或整套 visual tools 的普查。所有结论是固定 baseline 的源码事实；旧文档的动态通过不计作本轮验证。

| option key / descriptor 来源 | wx 真实 consumer | Gac 当前 consumer / 生命周期 | 分类及 stock / owner 结论 |
| --- | --- | --- | --- |
| `Subtitle/Use STC`（descriptor `112` 行） | `src/subs_edit_box.cpp:210`、`src/dialog_translation.cpp:77` 选择 wx styled/plain 控件 | 普通正文是 stock document viewer，并非 wx STC 构造分支 | **wx 专属，无须移植开关**；不是必须为 Gac 新造第二文本引擎 |
| `Subtitle/Edit Box/Use DirectWrite`（descriptor `117` 行） | `src/subs_edit_ctrl_stc.cpp:488-490,603` 选择 STC technology | Gac 不通过 STC technology 设置 renderer | **wx 专属，无须迁移**；不把“不消费此 key”解释为 Gac 没有文本 renderer |
| `App/Call Tips`、`Path/Dictionary` | wx `src/subs_edit_ctrl_stc.cpp` 的 calltip / spelling 链 | `editor_window.cpp:1006-1009,1115`，真实 calltip / spelling provider；Preferences `preferences_options.cpp:150-151,535-536` | **已实现，不重做**；provider 和 popup / cancellation 已有专题，本文不重开 |
| `Subtitle/Highlight/Syntax`（descriptor `115` 行） | `subs_edit_ctrl_stc.cpp:1212-1227,1243-1253` 决定 syntax styling | `EditorWindow::RefreshBodySyntax:1079-1084` 决定 palette；`1010` 订阅。Preferences 该项仍是只读 preview，不等于运行时 foreground 未交付 | **已有 syntax consumer，不重做**；本批不顺便扩展既有 UI 开关覆盖 |
| `Subtitle/Edit Box/Font Face`、`Font Size`、`Display Height`、`Margin Spin Step`（font field + descriptor `119-120` 行） | wx edit box / layout / margin controls | `preferences_options.cpp:152-155,537-542,553-554`；`EditorWindow::ApplyEditorFont:1057-1071` 与已交付 height/margin owners | **已实现，不重做**；Apply 生效，字体 body + original，height / spinner 按各自现存契约；NumericSpinner 正在另线实施，不纳入本批 |
| `Subtitle/Time Edit/Insert Mode`（descriptor `114` 行） | `src/timeedit_ctrl.cpp:63-64` 与 `OnInsertChanged` | `timing_text_input.cpp:64,128`、`video_jump_dialog.cpp:155,216` 读 live option；pending 读写 `preferences_options.cpp:175,581-582` | **已实现，不重做**；宿主 timing input，不是普通正文 overwrite |
| `Subtitle/Character Limit`；`Subtitle/Character Counter/{CPS Warning Threshold,CPS Error Threshold,Show Decimal CPS,Ignore Whitespace,Ignore Punctuation}` | `subs_edit_box.cpp:1484-1492` 和 wx grid/count consumers | pending `preferences_options.cpp:170-173,571-578`；`editor_window.cpp:1028-1033,2254-2267` 与 Grid CPS consumer | **已实现，不重做**；Apply/option 更新刷新当前计数 / grid，不提交字幕历史 |
| `Subtitle/Grid/{Font Face,Font Size,Hide Overrides Char,Focus Allow,Highlight Subtitles in Frame}`；`Tool/Translation Assistant/Skip Whitespace` | `src/base_grid.cpp` 与 `src/dialog_translation.cpp` / wx assistant | `preferences_options.cpp:161-165,174,555-562,569-580`；`subtitle_grid.cpp:748` 焦点规则、既有 hide-override/高亮/assistant owners | **已实现，不重做**；Gac native grid/assistant 自有 owner，不靠 wx palette 控件外观推断 |
| `Subtitle/Grid/Skia/{Enabled,ClearType}`（descriptor `144-145` 行） | `src/subtitle_grid_renderer_slot.cpp:30-35` 构造 renderer / ClearType；`src/base_grid.cpp:169` 刷新 | Gac 使用 `SubtitleGrid` 自有渲染，不使用 wx renderer slot | **wx 专属，无须迁移**。`Enabled` 的 restart 契约是 wx renderer 选择，不是要求 Gac 暴露同名开关 |
| `Colour/Subtitle/Background`；`Colour/Subtitle/Syntax/{Normal,Comment,Drawing Command,Drawing X,Drawing Y,Brackets,Slashes,Tags,Parameters,Error,Line Break,Karaoke Template,Karaoke Variable}`（descriptor `156-171` 行中的相应项） | wx `SetStyles` (`subs_edit_ctrl_stc.cpp:1091-1113`) | `BodySyntaxColorNames` (`editor_window.cpp:125-127`)、订阅 `1011-1015`、`RefreshBodySyntax:1073-1110`、`ApplyAssSyntaxStyle:35-84`。typed saved/pending palette `preferences_options.cpp:33-47,168-169,566-568` | **已实现 foreground/theme，不重做**。颜色编辑 UI 的只读边界不是“颜色完全不消费”；stock caret 随 Normal，selection 仍归 skin |
| `Colour/Subtitle/Syntax/Background/Error`（descriptor `168` 行） | wx `SubsStyledTextEditCtrl::SetSyntaxStyle`（`subs_edit_ctrl_stc.cpp:936-968`，ERROR 调用在 `1103`）的 syntax error 背景与 `subs_edit_box.cpp:1492` 字符计数背景 | **已有**字符计数背景：`editor_window.cpp:1032-1033,2261-2267`；run 构造 `ass_syntax_style.cpp:59-64` 没有设置 token `backgroundColor` | **已实现一个真实 consumer，另一个 token-background consumer 未接入**。不把整个 key 判 missing。本批不选择第二候选；保持当前 count-only 是无需改动的方案；若以后要求 token error 背景，须单独授权其真实样式/可读性范围，不借 marker/error-hint 名义恢复已撤草稿 |
| `Colour/Subtitle Grid/{Standard,Background/Background,Selection,Background/Selection,Collision,Background/Inframe,Background/Comment,Background/Selected Comment,Header,Left Column,Active Border,Lines,CPS Error}` | wx `base_grid.cpp:173-184,356-362,632-635,773` | palette keys `preferences_options.cpp:19-31`，`SubtitleGrid::RefreshPalette` (`subtitle_grid.cpp:575`)，`editor_window.cpp:1025-1027` option subscription | **已实现，不重做**；Apply 刷新 styles，不新建 document/history |
| `Colour/Audio Display/{Play Cursor,Line boundary Start,Line boundary End,Line Boundary Inactive Line,Seconds Line,Spectrum,Waveform}` | wx audio display / renderer palette | `preferences_options.cpp:13-17,115-126,451-468` 接既有 audio owner；是否 enabled 取决于现有 audio backend capability | **已有支持配置的 consumer，不重做**；backend gate disabled 不等于遗漏 |

### 3.1 保持 deferred 的项，不重新设计

| key / descriptor | 已知边界、owner 与生效时机 | 本批判定 |
| --- | --- | --- |
| `Subtitle/Edit Box/Character Markers/Show/{Space,Ideographic Space,Unicode Whitespace,Line Endings,Control Characters,Invisible Characters}`；`.../Error/{Enabled,Space,Ideographic Space,No-Break Space,Other Unicode Whitespace,Line Endings,Tab,Other Control Characters,Bidi Controls,Join Controls,Other Invisible Characters,Join Control Context Policy,Variation Selector Context Policy}`；`Colour/Subtitle/{Character Marker,Character Marker Error}` | descriptor `preferences_placeholders.cpp:121-139,172-173`；已知 wx styled consumer；Gac draft 已撤、stock presentation 边界与用户决定见 `docs/gacui-sdk-known-issues.md` 的 GAC-EDITOR-MARKER-001。没有授权配置生效时机 | **受 SDK / 用户决定阻塞，继续搁置**。本批未重新研究 SDK 绕过，也不解锁配置 |
| `Subtitle/Highlight/Color Swatches`（descriptor `116` 行）；`Subtitle/Highlight/Color Swatches Click to Edit`（当前 descriptor 数组没有此 key） | wx `SubsStyledTextEditCtrl::UpdateColorSwatches:2003-2020` 与点击策略 `2041`；wx 有真实显示与 click-to-edit 两个契约。Gac 既有文档明确仍 deferred；本文只用实际 wx 输入/显示 consumer 排除与 autocomplete、普通语法 foreground 的概念混淆 | **需要既有产品/设计决定，维持 deferred**；没有在本轮证明或承诺完整 stock swatch consumer，不提出替代渲染方案，不自动补 descriptor |
| `Colour/Audio Display/Syllable Boundaries`；`Audio/Display/Draw/Keyframes in Karaoke Mode`（descriptor `154,72` 行） | wx `audio_timing_karaoke.cpp:85,153` 的 syllable timing controller / marker provider；Gac 当前 descriptor 只有 snapshot，这不是已经接入 Gac karaoke editing 的证明。`preferences_options.cpp:13-17,115-126` 的支持色组不含 syllable boundary | **真正缺 Gac 对应 karaoke consumer，但属于明确 deferred 能力**；不只启用一个颜色框，不自动升级为实施任务；生效/teardown 契约须随未来获准 karaoke owner 定义 |
| `Colour/Visual Tools/{Lines Primary,Lines Secondary,Highlight Primary,Highlight Secondary,Perspective Invalid Line,Perspective Invalid Handle,Shaded Area Alpha}` 和 Visual Tools 页选项 | descriptor 来源在 `preferences_placeholders.cpp:97-111,189-195`；已有文档把 advanced visual 排除。本批只记录状态，不审计整套高级 visual tools 或推定每个颜色未消费 | **维持 deferred / 本轮未充分核对，不选候选**；stock能力和配置生命周期不在本轮调查范围 |

## 4. 唯一候选：普通 ASS 曲线端点下划线

### 4.1 完整源码链

1. **配置与格式**：`src/libresrc/default_config.json:306-307` 将 `Colour/Subtitle/Syntax/Underline/Drawing Endpoint` 定义为 bool，default `true`。沿用现有 key/type/default；没有新 ASS 字段或配置迁移需求。
2. **wx UI / 实际应用**：`src/preferences.cpp:943` 添加该 bool；`src/subs_edit_ctrl_stc.cpp:497` 的 option subscription 进入 `SetStyles`；`1096-1099` 使 `DRAWING_ENDPOINT_X/Y` 使用 Drawing X/Y 颜色并按 bool 设置 underline。
3. **syntax-off 合同已确定**：`subs_edit_ctrl_stc.cpp:1212-1227` 对整个文本使用 style 0 并返回，不进入 token styling。所以即便 endpoint option 为 true，关闭 syntax 时也没有端点下划线。未来 Gac 应保留此语义，而非提出新的产品决定。
4. **共享分类已有**：`libaegisub/ass/drawing.cpp:525-558` 对 cubic `b` 的每组第 5 / 6 坐标标 `EndpointX/Y`；`574-578` 将 X 和 Y 之间的空白并入 EndpointX。`libaegisub/ass/dialogue_parser.cpp:93-102` 映射到 `SyntaxStyle::DRAWING_ENDPOINT_X/Y`。`tests/tests/syntax_highlight.cpp:77-118` 已有 literal token 期望，但没有因此获得本轮测试通过结论。
5. **Gac 端点颜色已存在**：`editor_window.cpp:125-127` 将端点复用 Drawing X/Y 色；`RefreshBodySyntax:1073-1110` 构造 palette 并调用投影。
6. **真正缺口**：`ass_syntax_style.cpp:35-40,44-65` 已取得这些 token 并构造 runs，但只有 SPELLING 才设置 underline；完整函数 `14-85` 没有读取该 option，也没有其他 endpoint 分支。不是共享 lexer 不会识别端点。`PreferencesOptions` 的当前 typed/pending/read/write/reset 边界也没有该 bool（`preferences_options.cpp:145-175,338-347,535-599`；`preferences_dialog.cpp:1117-1150`）。
7. **公开 SDK 足够**：pinned `vendor/gacui/Import/GacUI.h:11354-11370` 的 `vl::presentation::DocumentStyleProperties` 暴露 `Nullable<bool> underline`；`Import/GacUI.cpp:47041` 合成 resolved font，`31435` 将 underline 交给 paragraph renderer。当前 Gac spelling (`ass_syntax_style.cpp:62-63`) 就是同一公开 API 的真实应用消费者。无需修改 SDK、生成 Import 或几何/hit-test。

### 4.2 所有权、刷新与生命周期

- **拥有层**：共享 lexer 拥有 byte span 分类；Gac `ApplyAssSyntaxStyle` 拥有 stock run 投影；`EditorWindow` 拥有 option read / subscription / body refresh；Preferences 拥有 pending bool 与 Apply/Cancel。
- 参数应由 owning `EditorWindow::RefreshBodySyntax` 传入投影，不让通用投影函数读取全局 config。一个明确 bool 即足够；不新增“通用装饰框架”。实际启用条件应为 `syntax enabled && endpoint underline option`，spelling 继续沿自己的既有条件。
- **生效时机**：未 Apply 的 pending 不影响主正文；Apply/OK 发布 bool、订阅刷新当前 body，下一次 rebind / row refresh 读同一真实 option。现有刷新入口见 `editor_window.cpp:933-935`（native edit 后）、`2342-2351`（reload）、`2916-2918`（当前行刷新）。不能调用会清 timing draft 的全量 RefreshRows 来完成纯样式变更。
- **取消**：Cancel/Escape/关闭 Preferences 不发布 pending；已 Apply 的值不因后续 Cancel 回滚。重复投影须清掉旧端点 underline，不能只加 true 留旧装饰。
- **历史边界**：`ApplyAssSyntaxStyle:75-84` 检查投影文本不变并以 `NotifyParagraphUpdated(...,false,true)` 发布样式；不通过 SetSelectionText、ApplyText、UpdateText 制造字幕修改。selection、active/selected 行文本、modified、timing draft、document/global Undo/Redo 必须不变。
- **销毁**：复用 `EditorWindow::option_connections` (`editor_window.h:318`)；`agi::signal::Connection` 是 scoped connection（`libaegisub/include/libaegisub/signal.h:61-84`）。不新增 worker、捕获状态、独立回调 owner 或异步 job。窗口析构链 `editor_window.cpp:2532` 已有 activation/provider teardown；本候选不改变其顺序。

### 4.3 最小交付范围与文件 ownership

| owner | 可涉及文件 | 限制 |
| --- | --- | --- |
| Gac syntax adapter | `src/ui/gacui/ass_syntax_style.h/.cpp` | 增加传入的显示策略，按端点 token 设置 resolved underline，保持原 spelling、foreground、paragraph 与 history 合同 |
| Gac body host | `src/ui/gacui/editor_window.cpp` | 读取真实 key、补 scoped option subscription，并将 syntax-off 合同传给投影；不重写正文 owner，不碰 NumericSpinner 数值逻辑 |
| Preferences | `src/ui/gacui/preferences_options.h/.cpp`、`preferences_dialog.h/.cpp`、`resources/preferences.xml` 及仓库正常资源生成流程产物 | 仅把该 existing bool 进入 baseline/pending/capture/read/write/reset；不按旧 previewValue 编号定位；不启用其他 readonly 控件；局部化沿 XML 既有机制 |
| 验证 | `tests/smoke/gacui_editor_smoke.cpp`、必要的 Preferences/entry 场景和 repository-relative fixtures | 新必要测试先写，再实现；不把共享 tokenizer 调用结果当唯一 expected oracle |

**前置条件**：NumericSpinner 最终提交后重新核对 editor / smoke 交叠 hunk；取得未来实施及有限 GUI 预算授权。本轮无授权执行这些动作。共享 tokenizer / wx 已有合同不需要修改，因此**不是 exp-first 共享 bug 修复**，应在 Gac owning 层完成。若未来发现共享分类缺陷，再单独走 exp-first，不能混入此项。

### 4.4 独立 literal oracle（建议，不是本轮运行结果）

输入为单一普通 ASS body：

```text
你😀{\p1}m 0 0 b 10 20 30 40 50 60{\p0}尾
```

为避免当前机器 wchar 假设，把 expected 分别写成 UTF-8 byte 和固定 UTF-16 code-unit 半开区间；native `TextPos` 仍经项目现有转换。

| 文字 / 范围意义 | UTF-8 byte | UTF-16 bookmark |
| --- | --- | --- |
| 端点 X token：`50 `（**含中间空格**） | `[32,35)` | `[28,31)` |
| 端点 Y token：`60` | `[35,37)` | `[31,33)` |
| 连续端点装饰区：`50 60` | `[32,37)` | `[28,33)` |
| 紧邻的前置 control-point Y：`40`，不得被端点装饰波及 | `[29,31)` | `[25,27)` |

独立 expected 直接保留这些 literal，不在 expected 中调用 `LexDrawing` / `SyntaxHighlight` / 被测投影来推导是否为 endpoint。保留已有前景 X/Y 色不同的配置，确保没有把控制点颜色或 source text 改坏。

真值矩阵：syntax on + option on → 仅端点范围有 endpoint underline；syntax on + option off → 端点无此 underline；syntax off + option 任意 → 无端点 underline；在分离的真实 misspelling 范围内，spelling underline 按既有配置保持，不被 endpoint off 擦掉。重复 on/off 与重新绑定后无 stale underline。

### 4.5 未来验证矩阵（均未执行）

- **必要直接测试先行**：扩展现有 `AssSyntaxProjectionPreservesNativeHistoryAndUnicodeRanges` 邻近测试（`tests/smoke/gacui_editor_smoke.cpp:5819-5869`）或等价直接 adapter 场景，检查 resolved underline / literal ranges、前景色、Unicode/reverse selection、文本事件与历史事件零增量、既有 Undo/Redo 保留。先确认 baseline 对新增行为断言失败；不新增仅检查 key/string 存在的单元测试。
- **Preferences 合同**：Load、pending、Cancel、Apply、OK、全局 Restore 的真实类型和值；专用 Restore Editor Theme Colors 继续仅恢复其15色，不暗中更改此非颜色 bool；无关 key 全量 typed 保留。
- **代表性 GUI 建议**：未来单独批准最多 2 个 focused 生命周期和 1 个同-profile composition 工作流，原总截止时间不可重置。含多条 selected 且 active body、不同正文、soft wrap、Unicode前缀、cubic/control points、未提交 timing draft、现存 spelling/calltip、设置 on/off、Cancel/Apply、切行/rebind、Save/Close/同profile重启。除实际 runs 外核对真实可见绘制及 fresh body owner；禁用该项与 syntax-off 均须移除旧装饰。
- **artifact**：fresh option / document / history / bookmark 快照、literal expected、实际画面及正常退出收据；配置和 saved ASS 在不同不变量下比较。配置变化不得把字幕 source/history 变脏。Windows 指定配置的结果不扩展为 Linux/macOS、物理键盘/IME 或所有 DPI 已通过。
- 按项目要求构建受影响 target、直接相关测试及所触及运行时边界所需完整 C++ 单元测试，另行执行改动 cpp 的 tidy。上述只是未来工作清单，本调查没有执行，也不借文档提交制造通过记录。

## 5. 未知项与必须保留的停止边界

1. **实际像素 / 各 DPI 下端点下划线可见性**未运行；公开 style contract 与现有 spelling consumer 足以作有限实施判断，不等于最终呈现验收。
2. NumericSpinner 最终代码、提交身份和本批之后的资源生成变化不在固定 baseline；不能用本报告指令覆盖其最终整合内容。
3. 本批没有审计 advanced visual 全套消费者，不把有限 key 扫描提升为“Gac 全无 visual 颜色”。没有调查 marker 新 SDK 绕过；其已知 blocker 保持原状。
4. token error background 是明确分开的未接入呈现，但其现有字符计数 consumer 已实现。本报告不为凑第二候选立项：互斥方案是 **保留当前 count-only、不新增任务**，或 **单独授权 token ERROR 背景并验证可读性**。两者都不改变 marker 搁置决定；默认推荐前者。
5. 没有需要外部网络或依赖材料才能决定 endpoint 范围的缺口；未来若只能通过修改 stock 才能实现本项，则与当前公开能力证据不符，应先停止并复核，不引入生成 Import 补丁。

## 6. 可复制的后续实施 prompt

> 在 NumericSpinner 最终提交完成并 reconcile 后，以新的干净独立 worktree 实施唯一有限项：普通 ASS 正文的 `Colour/Subtitle/Syntax/Underline/Drawing Endpoint`。先重读本报告以及当前相关文件，不使用旧整份 editor_window.cpp 覆盖新主线。保持现有 bool/default 与 wx 合同：只有 syntax on 且该 bool 为 true 才显示 cubic endpoint underline；syntax off 必须消失。共享 lexer 和 stock DocumentStyleProperties::underline 已足够，不改 SDK/vendor/生成 Import，不引入第二文本引擎或通用装饰框架。只补 Gac run projection、scoped option refresh 和既有 Preferences pending/read/write/reset/capture/XML 接线。沿用 body/global history 单一 owner，样式变化不改变 source、selected+active 文本、bookmark、timing draft、modified 或 Undo/Redo。新必要行为测试先写，expected 使用本文 UTF-8/UTF-16 literal ranges（X 包含数字间空格），并保留现有 spelling underline。先明确本轮获准的构建/测试/GUI预算及平台配置，再按项目要求验证；本调查的零预算不能转借。不得启用 marker/errors/swatches、karaoke 或 visual；专用 Restore Editor Theme Colors 仍仅作用15色。文件 ownership 和交叠清单按本文第4节，editor_window.cpp / gacui_editor_smoke.cpp 与 NumericSpinner 串行整合。未覆盖平台/输入/DPI如实报告，不凭配置持久化或历史通过关闭 PREF-04/EDIT-13 总项。
