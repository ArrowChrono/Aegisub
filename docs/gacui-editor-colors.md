# GacUI 编辑器配色边界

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

Preferences 复用 baseline/pending/Apply/Cancel 与现有只读 PreviewValues，新增 localized XML button，不构造新的 theme service 或配置框架。syntax 字体强调、endpoint underline、色块及独立装饰仍未接入；选区继续由 stock skin 处理，caret 跟随当前 Normal 色。

平台无关的颜色表、配置与输入策略不包含 HWND/COM/UIA。Windows renderer/入口仍是既有平台边界；Linux/macOS 未因本批配置测试而获得实际宿主验收。

## 当前编辑器与扩展顺序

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

## 提交与待合回状态

ASS输入和配色已整理为两个独立原子提交，位于agent/ass-editor-semantics；输入提交为071bed3d1。合回前主工作区出现尚未提交的并行Matroska启动改动，涉及main.cpp、CMake和ledger。用户确认先保留待合回分支，待并行工作提交后再整合；本轮没有暂存、覆盖或合并原主工作区的这些修改。

新离线结果属于本分支最终5dcc组合候选，不是主工作区dirty组合验收。当前worktree及其build-dir artifacts继续保留；build-dir使用独立backing junction，清理前必须核对实际目标并保全证据，不以Git提交替代ignored artifacts保全。
