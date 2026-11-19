# GacUI 编辑器配色边界

## 单文档语法强调与色块增量（2026-11-15）

下文保留 2026-10-22 的配色实施与验证历史；其中“未接入”描述当时的范围，不代表此后所有 consumer 的当前状态。

- 语法投影接入既有 bold 配置和 caret 括号配对，匹配指示使用公开 underline。独立候选 appearance 9→10→11 验证去掉配对装饰会被状态断言检出，11→12→13 再验证保留 underline 状态但隐藏实际墨色会被原生像素断言检出；两次原字节恢复均完整通过。浅/深内容配色下，两类括号各有独立新增墨色像素，移走 caret 后精确清除。Bold 的 token/配置、正文/草稿/history 断言及原生截图保留并人工查看；不将它记成独立的 bold 像素反事实配对。
- RGB 色块使用 stock viewer 之外的公开 composition，不加入文档字符或 document run。零 minimum 覆盖层不改变文本排版请求；可见片段取自当前 caret 几何并裁剪到 viewport。alpha 和 transform 中的嵌套颜色不作为普通 RGB 色块。
- 沿用 `Subtitle/Highlight/Color Swatches`（默认开启）与 `Subtitle/Highlight/Color Swatches Click to Edit`（默认关闭）。点击在现有颜色对话框中编辑显式 UTF-16 目标，不预先移动原选区；确认经过来源、行、revision、正文、selected set 和原 bookmark 校验，沿用多行颜色事务与一次全局 Undo。取消不写正文、alpha、草稿或历史。
- 模型直接场景累计 3/3，三个 oracle 已通过且未重跑。独立色块候选 5→6→7 检出去掉投影，7→8→9 检出保留 RGB target/geometry 状态但将真实 fill 设透明的变体；两次原字节恢复均通过全部四场景。范围包括初始 RGB 像素、非文本不变量、取消、alpha、多行提交与精确 Undo/Redo，以及 resize/软换行后的真实滚动、fresh 几何/像素/命中和再次打开并取消。Fixture 先完成 owning layout，再用 `EnsureTextPositionVisible` materialize/滚动；滚动后打开的 token seed/alpha、原 bookmark、草稿和历史均保留。所有历史失败仍累计，不改名或清零。
- 模型内容可先于 native draft 重绑；此时色块先清旧投影并保持 `layout_ready=false`，不将合法未就绪状态当作用户操作错误，也不发布错源几何。异步发布遵守窗口 lifetime，布局、滚动、字体及 render-target 变化退休旧命中世代。

九文件可执行候选排除 provider、既有 toolbar 和用户文件；普通 app/editor 独立 offline 构建、源码/头文件 PDB 与运行时绑定通过。四个改动 C++ TU 静态复核零新增范围内 modernize/performance 告警；完整公共 C++ unit 3229 pass、22 skip、0 fail。精确源码/二进制、反事实 patch、原始 CTest 失败及恢复收据见 `build-gacui/artifacts/gac-single-document-20261115-remaining/editor-candidate/test-value-evidence.md`。期望失败的 wrapper 成功只表示检出变体，原始场景仍为失败。

累计 appearance 13/13、色块 9/13；每次真实 GUI 启动和历史失败均保留。第 4–7 次 appearance 像素 oracle 失败的抗锯齿、设备覆盖和公开 caret 截断精度诊断见同 evidence 根下 `ass-appearance/oracle-diagnosis.md`，没有改 SDK 或加入任意坐标容差。本批动态范围为 Windows x64 RelWithDebInfo／原生 1.25 倍缩放和浅/深内容配色；这不是系统主题切换或动态 DPI 验收。Windows 之外、物理键鼠、IME、系统剪贴板、物理音频和最终广义组合仍未覆盖；本批不验收同控件文本拖放；后续应用拥有层的实现和独立证据见[同控件正文拖放](gacui-editor-text-drag.md)。单文档计划和编辑器整族不计完成。

### Color-click preference (2026-11-17)

Preferences → Interface → Edit Box now exposes **Click color swatches to open color picker** through the existing localized caption and `Subtitle/Highlight/Color Swatches Click to Edit` key. Its default remains false. Checkbox edits are pending until Apply or OK; Cancel discards only unapplied changes, and the existing global Restore resets the option to its disabled default. No profile migration or automatic opt-in is performed. The input target remains the thin color swatch below the RGB value, not the entire ASS tag.

The private-desktop native scenario exercises the actual checkbox and buttons, disabled/enabled swatch clicks, reopening, exact configuration preservation on Cancel, and unchanged subtitle drafts/history. The headless Preferences process scenario verifies the one-key persisted change and reset across three fresh processes. Applied options invalidate old swatch hit targets; input checks wait for the owning editor render and require matching source, revision and line identity. Retained failures and final results are in [the follow-up verification report](../artifacts/editbox-videobox-20261117/followup/verification.md).

### Reader 完成刷新与局部重启组合（2026-11-16）

外部文本副字幕复用主编辑器 reader。Reader busy 时色块刷新会清掉旧投影；若完成后只发布副字幕，主文档没有内容变化，原实现不会重新投影。`EditorWindow::BeginOpenPath` 现在在完成处理后统一调用既有 `QueueBodyColorSwatches`，沿用窗口 lifetime、render 后布局和当前 source/revision/line 校验；取消及已处理失败同样经过此边界，不改正文或历史。

原组合场景增加真实颜色 Cancel/Commit、alpha 与精确 bookmark/event Undo/Redo，再保存并复用同一 profile、实际保存文件正常重启。普通文字输入只替换尾段，避免把 ASS 自动补括号的多个事务误当成一次输入；断言仍要求一次 Undo/Redo 恢复全文、alpha 和书签。

最后相同 fixture 的第 21 次使用真实旧 reader 实现，在 `single-saved-primary-color-restored` 失败（raw CTest 8，完成三项断言、一个正常生命周期）；原字节恢复修复并重建后，第 22 次五项断言、四个正常生命周期全部通过。外部及嵌入恢复的两张原生图均在明确 ready 后捕获，当前绿色目标各有 216 个精确 RGB 像素；旧实现同一正文及 viewport 的对应区域为零。不是用状态或第 20 次 pre-ready 图片替代呈现证据。

三文件功能 patch 与隔离 consumer 精确一致，每个变体均绑定 22 份源码/头文件 PDB 和三项 runtime；当前 C++ 与 trial 观察头静态范围无新增 modernize/performance 告警。公共 C++ 原始结果为 3229 pass、22 skip、0 fail/error，误报零 skip 的旧摘要及全部失败保留。具体身份、命令、原始 red/green 与证据边界见同 evidence 根下 `combined-candidate/test-value-evidence.md`。组合累计 22/22 已用尽；本次只验收上述局部组合，不覆盖 quick-roster/模拟播放的更广串联、provider policy、SDK 拖放取消或系统 DPI/主题门槛，整体计划仍未完成。

## 范围与根因（2026-10-22）

当前 GacUI 入口固定注册 DarkSkin。7052bef9c 的 ASS style projection 开始把共享 Colour/Subtitle 配置中的背景、前景和 caret 显式应用到 stock viewer；共享默认是白底黑字，而 GacUI 前端当时只覆盖 grid 默认，导致暗色外壳与浅色 ASS 内容区混用。这是应用配色整合缺口，不是 GacUI 不支持暗色。

本批在最终固定5dccf3e03基线的输入整合之上独立修正 GacUI 默认配色，不改 shared wx 默认、vendor、字体/排版/Undo 引擎，不实现全应用 dark/light/system 切换。本批离线构建与配置process验收已完成，范围见下文；不能用原7052测试或历史12/0/0当本批GUI验收。

## 用户确认的配置契约

- 新 GacUI profile：在 ConfigUser 之前通过既有 frontend config_defaults 加载 dark editor 默认，和原 grid 默认使用同一层；基础背景为 #1E1E1E、正文为 #DCDCDC，其余语法色集中在同一 palette。
- 已有 profile：所有保存的编辑器颜色原样保留，包括全套等于旧浅色默认、部分自定义和用户刻意选择的浅色；不使用 RGB 相等猜测用户意图，不新增一次性自动迁移 heuristic。
- 原 Options::Flush 会保存所有值，IsDefault 只比较值，没有用户来源元数据，因此无法可靠区分旧默认与显式设置。
- Preferences 的 Colors → Syntax Highlighting 新增明确 Restore Editor Theme Colors 入口。点击只更新本次对话框 pending 颜色与可见预览；Apply/OK 才写配置，Cancel/关闭舍弃；不得重置其他 palette、hotkey、路径、正文、历史或草稿。
- 当前 theme 就是固定 DarkSkin。这个入口不是动态 follow-theme 开关；未来 light/system 支持需要明确主题选择与覆盖来源契约，不能把本批默认覆盖误称为完整主题支持。

## 最小实现边界

theme_palette 集中 dark editor 的15个颜色；preferences_options 的 key 表和既有 JSON default overlay 连接它们；现有 EditorWindow 颜色订阅和 AssSyntaxPalette 消费有效配置。除 background 与13个 syntax foreground 外，仅包含已有字符计数 consumer 使用的 error background，不顺带启用 marker/swatch/calltip。

Preferences binds Interface and Colors to a typed pending draft. Interface exposes syntax highlighting and swatch visibility. Colors exposes the supported syntax RGB roles and bold flags, with separate controls for the error foreground, the character counter’s error background, and drawing-endpoint underlining. Apply and OK accept the draft. The stock skin still draws the selection, and the caret follows the Normal color.

平台无关的颜色表、配置与输入策略不包含 HWND/COM/UIA。Windows renderer/入口仍是既有平台边界；Linux/macOS 未因本批配置测试而获得实际宿主验收。

## 当时的编辑器与扩展顺序（2026-10-22）

- 主线已有：stock ASS viewer、单逻辑段落/软折行、换行归一化、pending Unicode 门禁、SubtitleDocument 全局历史与书签、timing draft/选择/重绑定/恢复 owner、活动文本命令、自动 ASS foreground 和配置刷新。
- 本批输入增量：Home/End/Shift、配对/skip/空对Backspace、tag/parameter/escape/WORD双击；与 cb5 intake/secondary gate 按符号整合，GUI 行为仍必须另列 NotRun。
- 容易继续复用 helper 的是 ASS source-aware 操作；样式扩展可用 public DocumentStyleProperties，不必改控件排版。
- marker、swatch、诊断 overlay 的额外工作主要是渲染顺序、真实布局命中与源保持；不能把视觉占位写进源文本。
- 当前同步 tokenize/重建样式仅处理活动正文，不等于已具备大代码文件的增量高亮性能。没有本批输入 p95/p99 或跨平台行为基线。
- 接下来按真实字幕缺口独立推进特殊空白提示、色块、calltip 等；不自动扩 Lua Workspace、LSP 或 Debug。

## 验证与证据

新产物根为 build-dir/artifacts/ass-editor-semantics/mainline-theme-integration，旧构建失败、timeout、GUI失败和耗尽预算保持原判定。无窗口配置 process E2E 可以执行；GUI fixture 只编译，不运行 native 验收、截图、真实 IME 或 UIA，不新建 GUI 预算。

最终5dcc组合候选的七个必要target均已在Windows x64 RelWithDebInfo、AUTOMATION_TRIAL=OFF下构建成功；完整test-aegisub为2929 passed／36 skipped／0失败（2965项／295 suites，非空XML和58项subtitle_edit_ops已独立核对）。详细输入行为与原离线结果见[输入实施记录](gacui-ass-editor-semantics.md)，旧证据 owner 见[保全映射](gacui-shared-editor-evidence-archive.md)。

### 实际配置场景结果：editor 8/0/0，grid 10/0/0

| Requirement | Evidence |
| --- | --- |
| 新profile的15项dark值与默认身份 | EditorColorFreshDefaults |
| 完整旧浅色值不自动迁移 | EditorColorLegacySeed / EditorColorLegacyPreserved |
| 三键自定义保留，其余缺省dark，重启保持 | EditorColorCustomSeed / EditorColorCustomPreserved |
| 实际Write/重启及仅editor keys变化，global Restore包含editor默认 | EditorColorRestoreApplyAndReopen / EditorColorRestoredReopen / EditorColorUnrelatedOptionsUnchanged |
| 真实按钮pending preview、Cancel、Apply与重开，外部ASS owner不变 | PreferencesEditorThemeRestoreStagesCancelApplyAndReopen；仅编译，GUI NotRun |

最终质量审查删除了仅构造/销毁local PreferencesOptions的两个headless阶段：它们不经过产品Cancel路径，不能作为取消行为证据。保留8个有独立读写/重启oracle的headless阶段，实际GUI取消接线由最后一项断言但本轮不执行。GUI项只直接触发public Clicked，不声称物理鼠标命中或编辑区像素主题验收。
### 失败保留与最终验收边界

- 最终收据位于build-dir/artifacts/ass-editor-semantics/mainline-theme-integration/final-5dcc；editor和grid完整有序case inventory、每个非空result/exit marker及实际进程退出均已核验，无timeout/termination。短process根为build-dir/ec5d、build-dir/gc5d；两个parent均明确不提供GUI consumer acceptance。
- 原9904完整suite为2927 passed／36 skipped；原20分钟窗口因离线修正/暂停结束前未启动续建，保持原过期记录，后续独立窗口没有覆盖它。初次监督器UTC转换错误及其独立纠正记录保留，最终运行使用固定始末UTC准入。
- HTTP fixture首次编译C2280来自不可复制json::UnknownElement被按值接收／由Object lvalue隐式拥有转换；修正为const引用和独立canonical parse树，完整配置/PreferencesOptions断言不变。修正后的HTTP fixture已在9904、TRIAL=ON编译链接成功；它没有执行，也不称最终5dcc的GUI验收。
- 首次headless入口使用过深的artifact路径，启动前create_directory报path-too-long，未创建子进程。失败保留；之后仅将产物根改为短仓库相对入口，没有改源或跳断言。
- 既有grid回归曾为4 passed／1 failed／5 NotRun：GridColorExplicitLegacyReopen调用全局Reset后，旧expected tree只恢复grid。实际差异精确为15个editor keys、非editor额外差异0，之前普通读取/grid migration保持完整legacy editor树。按全局all-editable契约，仅给Reset分支和两个reset-reopen相位补显式dark15期望，保留完整canonical equality；最终10/0/0不追认或覆盖旧失败。失败child缺gui_created字段，不能补成false。
- 八cpp静态结果为4个full-config完成、4个30秒timeout后唯一非clang-analyzer subset完成，新增/未归因owned modernize/performance为0。最终grid oracle测试单TU另一次full-config 12.954秒通过。独立DB仍9904/TRIAL=ON，不称shipping OFF full-config warning-clean，旧timeout不改写。
- ASS输入接线、Preferences真实Restore→Cancel／Apply／重开、OK/native X、跨页/invalid draft及正文草稿组合、实际编辑区像素/全部preview呈现、物理鼠标、真实IME、Linux/macOS仍未运行验收；本轮不追加GUI/native预算，不扩Lua Workspace/LSP/Debug。

## 原分支提交与暂缓合回记录

ASS输入和配色已整理为两个独立原子提交，位于agent/ass-editor-semantics；输入提交为071bed3d1。合回前主工作区出现尚未提交的并行Matroska启动改动，涉及main.cpp、CMake和ledger。用户确认先保留待合回分支，待并行工作提交后再整合；本轮没有暂存、覆盖或合并原主工作区的这些修改。

上述离线结果属于原agent/ass-editor-semantics分支最终5dcc组合候选，不是主工作区dirty组合验收。原功能worktree及其build-dir artifacts继续保留；该worktree的build-dir使用独立backing junction，清理前必须核对实际目标并保全证据，不以Git提交替代ignored artifacts保全。以上暂缓决定是历史记录；后续主线整合须单独绑定实际结果。

## 正式主树整合（2026-10-22）

用户随后授权合回。整合父基线为ec4fdcb13，保留其Matroska显式--media启动与cac7229bf视频布局修复；输入071bed3d1和配色37136c4b7通过三方merge保留原子历史，不覆盖新主线文件。原主工作区的相关文档草稿先单独保护，使用更新后的合并文档表达当前状态，不将旧pending全文覆盖回来；无关untracked文件保持原样。原功能worktree、backing和全部旧失败／预算／artifacts继续保留。

实际构建暴露一个独立consumer依赖缺口：cac7229bf使WorkspaceLayout构造VideoScrollContainer，而editor smoke仍直接编译workspace_layout.cpp、只链接host和布局资源；实现位于video_window.cpp，导致LNK2019。最小修正是移除smoke的独立layout编译，改为链接实际拥有这两个实现的既有aegisub_gacui_video_surface；不新增TU、不移动产品实现或改GacUI。独立复核未发现该target复用的P1/P2阻塞，真实链接结果单独记录。

本次证据根为build-dir/artifacts/shared-editor/merge-ec4-37136。最初并行MSBuild停在worker启动等待，其动态原因未知；root只停止本轮owned tree。原20分钟窗口和后续固定窗口未完成记录保持Partial；中止后分别发现一个core和一个host零长度obj，均先保留原件及时间链证据，再仅删除精确损坏文件重编，不宣称已动态证明其生成原因。原LNK1136与后续LNK2019失败均保留，新候选结果不追认旧失败。

主树的既有配置保持：build-gacui为Windows x64／RelWithDebInfo、Gac ON／wx OFF／WITH_TEST OFF／AUTOMATION_TRIAL OFF；完整console suite使用独立既有build-dir的wx ON／Gac OFF／WITH_TEST ON。不是同一wx-free配置完成full suite。main.cpp在当前ec4上下文的单TU full-config clang-tidy一次14.441秒exit 0、无新增或未归因owned modernize/performance；其余七cpp与原功能提交相同，未重跑。独立DB仍TRIAL ON，不能宣称shipping OFF全配置warning-clean。

### 本次实际结果与执行上下文

- 修正候选六target整体构建exit 0：host、workspace_layout、video_surface、AegisubGac、gacui-editor-smoke和gacui-preferences-options-e2e；记录在offline/stages-smoke-link-fix.json。gtest-run先由unit-split真实构建成功；后续重复构建触发core重编并到固定截止，仍保留Partial，不称该重复构建完成。
- 首次受限上下文直接full suite真实exit 1：2966项／295 suites，2893 passed、51 failed、22 skipped，helper58/58。完整XML在artifacts/am-ec4/gtest.xml；首次headless准备耗过固定截止，保护在启动前拒绝，仍为NotRun。不能以稍后通过改写这两项。
- 为核对执行环境，另立固定截止的普通用户上下文检查，不改source、测试或cache选项：同一既有setup先执行lagi_acs诊断18/18，再执行真实test-aegisub target。使用BuildProjectReferences=false复用unit-split已构建、SHA相同的gtest-run，非Gac产品／tests/tests／CMakeLists.test相对ec4无变化，Gac ON guard内的smoke修正不作用于该wx-enabled suite；不声称重新fresh-build全部wx对象。
- 普通上下文完整target exit 0：实际非空XML2966项／295 suites，2944 passed、22 skipped、0 failure/error/disabled，subtitle_edit_ops 58/58。XML和完整skip清单位于artifacts/am-ec4-normal/full-suite.xml与offline/normal-token-check/full-suite-summary.json。受限上下文的文件访问失败没有在普通上下文出现；具体Windows API失败点仍未动态定位，不把环境相关失败说成已修复的产品bug。
- 新主树headless editor为8/0/0、grid为10/0/0，两个入口各运行一次，完整有序case及18组非空result/exit markers独立核对。实际短根为artifacts/am-ec4-normal/{e,g}，审计在offline/normal-token-check/final-headless-audit.json；它们不提供GUI consumer acceptance。
- 新普通上下文检查在固定截止前结束，没有GUI、截图、IME、UIA或CDB；没有新增native-GUI预算。ASS输入和Preferences实际按钮／像素、恢复组合、Linux/macOS仍NotRun，不能把本次merge/build/console成功扩展为这些验收。

### 合并后的 worktree 清理

用户随后授权清理，原agent/ass-editor-semantics已完成managed archive，checkout与Git登记均已移除。上述原分支证据现在由build-dir/artifacts/shared-editor/worktree-closeout/ass-editor-semantics/（其下保持原仓库相对路径）承载，其中build-dir保留原有独立backing junction，backing数据没有删除。原分支与恢复ref保留，旧结果、失败与预算不变；当前主树merge-ec4-37136证据仍在原位置。详见[证据保全映射](gacui-shared-editor-evidence-archive.md#ass-输入配色-worktree-归档2026-10-22)。
