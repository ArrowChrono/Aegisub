# GacUI 共享编辑器边界

- 走原生 stock GuiDocumentViewer + 应用控制器路线，不嵌入 Scintilla，不另造排版、输入或 Undo 引擎，不修改 GacUI。只抽实际共享的焦点/命令薄层，不先建完整编辑器框架。
- ASS 是单逻辑段落和软换行；tag/body 是同一源文本上的 span。源、草稿、修订和全局历史属于 SubtitleDocument；语法投影、resize、诊断不产生 dirty/history。普通 Revision 包含选择变化，改变行选择须精确增加一次，不能当作 content-only counter。
- 通用 edit/text/* 按焦点 viewer 路由；字幕 edit/undo、edit/redo、subtitle/select/all 的全局语义不变。metadata 单行框不在 viewer scope；其他 multiline viewer 用 stock local history，不能回落到字幕 Undo。
- 产品不为测试加入 Lua 页。第二 viewer 由组合 fixture 独占；Lua Workspace、LSP、Debug 另需源文档、保存/冲突、关闭及进程寿命设计，本批不扩展。
- 共享层不依赖 HWND/COM/UIA/Windows 像素。跨平台是设计硬要求，目前行为验证只针对 Windows；Linux/macOS 尚需真正宿主/backend 与行为验收。
- 按当前符号/XML 语义迁移旧 worktree，不能整份文件覆盖。实验 HEAD 已被主线包含不代表 dirty 功能已整合。保留 draft/pending Unicode、选择导航与 replacement/adoption owner；取消或旧 source 结果不能产生采用。
- 历史验收基线按用户选择仅含已提交 4727bded7b；最终整合时主线已到 c98647073，恢复/拖放已成为 committed 基线，必须保留。主工作区其余未提交输入/恢复相关工作不纳入功能提交，新组合运行仍未覆盖。
- 实验 stock-profile 的 11/0/0 与旧 6/1/4、5/1/5 和全部旧预算/artifacts 保持原判定；证据现按下述 owner map 保全，不再要求旧 worktree 永久存在。最小整合使用主线既有 runtime adapters，不带 stock 开关、不改默认或删除旧适配。
- 几何使用实际 allocation 和公开渲染完成边界；菜单关闭使用 WindowClosed 后 queued same-popup actual-closed，不加 sleep/reclose。单个场景总截止不随阶段重置，首错失败，不以反复启动求通过。
- GUI 验收优先 AutomationService 与基础 native handling。UIA/HRESULT/CDB 和任意范围碎片几何不是本路线通用前置门槛；无独立交互会话不跑真实 IME，隔离桌面也不隔离系统剪贴板。状态快照不等于 callback 次数或像素呈现证据。

当前整合来源、实际构建/测试、一次启动预算及未覆盖项见[整合记录](../../docs/gacui-shared-editor-integration.md)。不得用历史实验 PASS 代替当前配置验收；后续仅按实际工作流缺口另定范围，不自动扩 Lua Workspace/LSP/Debug。

## ASS 三项语义输入实施（2026-10-22）

- 在新建干净 agent/ass-editor-semantics 上从7052bef9c实施 smart Home/End、pairs／skip／空对Backspace、escape/tag/parameter/pos-move/WORD双击；只改EditorWindow薄策略与既有GUI smoke，不改GacUI/shared helper算法/产品XML，不扩Lua/LSP/Debug。创建时原主工作区未提交project-input/secondary/recovery增量未迁入，committed recovery/drop保留。原7052离线证据仍只绑定其原差异；本次整合已按符号保留9d5/cb5的新intake/gate，再固定对齐9904a2534，不能把旧运行结果转移为新基线验收。
- 实际改文复用SubtitleDocument::UpdateText，保留selected+active及一个global Undo事务；grid-only刷新不清timing draft；导航／skip／双击仅selection。重复状态值快照在编辑、其他位置点击／导航、失焦、加载／切行／重绑／退休时失效，同name中构成重复双击的MouseDown必须保留，不能盲目每次清空。
- helper UTF-8 bytes、固定UTF-16 SubtitleTextSelection bookmark、native WString caret三种单位分离；既有text_offsets helper与原生编码转换负责边界，Capture/Restore及Automation selection使用同一薄转换，不把Windows wchar宽度推广到其他平台。
- 四个新集成marker已先写后实现，本轮已完整编译链接、GUI NotRun；本批不创建native预算或执行旧runner。必要构建／真实console C++ suite／静态结果集中见[实施记录](../../docs/gacui-ass-editor-semantics.md)，不以编译或历史12/0/0证明新接线/恢复/跨平台/IME通过。下一批仍不自动展开空白标记、swatch、calltip、挪块或drag。
- 原7052轮次六target构建通过，完整test-aegisub真实XML为2919 passed／36 skipped／0 failed（2955项、294 suites），subtitle_edit_ops为58/58。保留首次自动tidy准入失败和原25min timeout；搬迁后唯一20min续建284.110s成功，未重写失败。两cpp全配置tidy各90s timeout，subset完整parse通过、新增/未归因m/p均0，不宣称full warning-clean。新build-dir为独立backing junction，今后清理worktree前须核对其链接目标，不能把删除链接当证据已保全。
- 新worktree的本批产物根为build-dir/artifacts/ass-editor-semantics；旧证据根继续属于原主工作区，按下方保全映射查找，不能在新worktree里误认旧预算不存在或解锁。

- 最终按符号保留cb5 intake/Secondary exactly-once completion，再固定对齐5dccf3e03；ASS/配色组合候选OFF七target全部构建通过。一次完整suite实际2965项/295 suites，2929 passed、36 skipped、0失败，shared subtitle_edit_ops 58/58；源码/HEAD在各stage前后不变。新配置process结果不证明ASS GUI接线，四个输入marker仍CompileOnly/NotRun，不启动native预算。
- 本批8cpp静态parse门禁收口：4full、4个30s timeout后唯一subset；新/未归因owned m/p为0。最终options E2E单TU另以full-config 12.954s通过；DB仍9904/TRIAL=ON，不能称shipping OFF或全部path-analysis warning-clean。原timeout、编译/fixture失败及所有旧预算均保留。
## 计划形成与旧证据宿主（2026-10-22）

- 7052bef9c 已合入：stock ASS viewer、自动 syntax foreground、活动文本命令薄层已交付，不应再把“基础 editor 未建立／高亮未接”作为起点。历史 12/0/0 仍只绑定其接受候选，不覆盖最终 recovery/drop 或当前 dirty 输入组合。
- 优先“定位 tag → 输入／替换 → Undo → 切行”：下一最小批只接 shared subtitle_edit_ops 的 smart Home/End（含 Shift anchor）、配对／close-skip／空对 Backspace、ASS tag/parameter/escape 双击与正文 word fallback。只有 pos/move 的名称重复双击是两阶段，不要推广到所有 tag。
- helper 是 UTF-8 byte offsets；native caret／SubtitleTextSelection 遵守各自既有单位与方向，不能直接混用，也不把 Windows UTF-16 变成跨平台公共格式。一次 pair replacement 一个字幕事务；纯导航／close-skip／双击无内容 dirty/history。重复双击状态绑定 source／行／当前文本，编辑、其他导航／点击、失焦、重绑定、退休即失效，不建新 history、worker 或 editor framework。
- Alt 挪块、text DnD/capture-loss、匹配括号标记、特殊空白提示、swatch、calltip、inline spelling 和样式补全后置。颜色对话框已有不等于 inline swatch；runtime option 已消费不等于 Preferences 可编辑；stock clipboard API 已有不等于菜单入口／系统传输均验收。普通 ASS autocomplete 在审计路径未找到，不把未来 LSP 能力当当前 STC parity。
- 最小范围、源码证据和未来精确验收见[ASS 差距计划](../../docs/gacui-ass-editor-gap-plan.md)。本次仅文档／清理，无源码／测试变更，无构建或 native 运行，无新预算；不扩 Lua Workspace/LSP/Debug，不重开 UIA。不要沿旧实验编号继续同类可行性循环。
- 两个完成 worktree 已从 Git 和磁盘移除，原分支及保护 stash 留存。原 artifacts 同卷迁移到当前主工作区 build-dir/artifacts/shared-editor/worktree-closeout/{native-editor-phase0,shared-editor-integration}/<原相对路径>；原 failures／锁不改。6 个关键结果／二进制迁移前后一致，原 artifacts 外的可再生缓存清理约12.55 GiB；今后清理主 build-dir 前须先保全该根。
- 原实验 dirty 源码恢复 ref 为 refs/archive/shared-editor-closeout/native-editor-phase0（9d2d53ce8）；60 个普通 changed/untracked 文件另有 source-changes.zip 保持原始 EOL，两个 ignored manifest 单独保留。整合恢复 ref 为 refs/archive/shared-editor-closeout/shared-editor-integration（7052bef9c）。managed archive 仅返回queued，实际以本地 Git 恢复 ref + raw artifacts 完成清理；不宣称应用 restore_worktree 已可恢复。见[完整 owner／恢复映射](../../docs/gacui-shared-editor-evidence-archive.md)。

## 当前整合状态（2026-10-22）

- 合回前 5FB9/151D 候选的声明 Windows 组合已独立一次 **12 passed / 0 failed / 0 NotRun**；新 **1/1 已耗尽，无重试**。Tab/活动文本与字幕全局命令/12 个 popup 实际关闭/软换行/重绑定/lifecycle 连续通过，见本次摘要 (`build-dir/artifacts/shared-editor/integration-fixture-followup/integration-summary.json`)。这是当前源码/EXE/runtime profile 的声明组合，不是 full editor/Phase 0 或其他平台通过。

- agent/shared-editor-integration 从4727bded7b干净创建，最小候选已迁入；host/layout/video-surface/AegisubGac/editor-smoke 均已fresh link，完整 C++ suite 2911 passed / 36 skipped / 0 failed（2947项）。构建timeout、测试compile失败与后续限定修正分别保留，不重写为一次全绿。
- 首轮 Windows 组合 **5 passed / 1 failed / 6 NotRun**，独立 **1/1 已耗尽**。语法/draft/取消Open/选择导航、挂载、焦点UndoRedo、unbound输入、ASS换行规范化通过；ASS Tab合并断言失败，通用菜单/capability、soft-wrap/rebind/lifecycle在该轮未执行；不得将旧失败回写为通过。
- 原 5/1/6 对应的 fixture 只隐藏 composition，与旧 TabPage 控件可见性不等价：Tab eligibility按控件父链，SetFocused按composition EventuallyVisible。已确认此harness准入缺口，但失败点无文本/dirty/focus分项快照，实际conjunct/target未知，不能断言本次根因或GacUI新bug。
- 本次已离线收口 fixture 控件 visibility/Tab owner 及首次失败观测，不放宽精确断言、不靠 sleep/retry；不追加本批启动或扩 UIA。源码/binary 已变化，不能沿用原前五项 PASS 当新版本验收。原未提交 recovery 组合、Linux/macOS、真实 IME 等仍未覆盖。
- 当前构建配置为 Windows x64 RelWithDebInfo，GacUI+wx host/WITH_TEST/WITH_SMOKE ON（完整suite依赖wx）；不外推为wx-free或跨平台验收。历史声明组合通过，最终 c986 整合树只完成离线构建/静态审查，不等于新组合或完整 editor/Phase 0 gate。
- 上轮 clang-tidy 的 3/6 parse 与 7 个候选保留原记录。本次离线修正独立 include 参数后，六文件均完成 parse：四个全配置通过，两个大 TU 全配置各 90 秒超时后以仅关闭 clang-analyzer 的 subset 完成；不是全配置 warning-clean。项目新增 modernize/performance 门禁已收口（新增或未归因 0）；已确认候选按等价 designated/nodiscard/精确 reserve 修正，RAII handle.destroy 不得 default 或 suppress。归因是 git/HEAD 源对照，不是实际 HEAD clang baseline。
## 纯离线 fixture 收口（2026-10-22）

- ASS 与 fixture-only multiline 各用非 focusable GuiControl host 承担 Visible；不能只隐藏 composition。stock Tab eligibility 沿 control 祖先，而 EventuallyVisible 沿 composition 祖先。只切 owner，保留 viewer 自身 Visible/原快照；不通过优先级或焦点强制绕过 Tab。
- 原 XML ASS viewer 身份不变；fixture 重挂必须先公开 RemoveChild，再以 unique_ptr 拥有到成功 AddChild 后 release。controller 后构造，最终由 window control tree 销毁；不向产品加入测试 Lua 页。
- Tab key 前/key 后/char 后分别写文本 UTF-16 hex、dirty/revision、真实 focused composition/control/active viewer 和公共 candidate inventory；明确 preorder 不是 manager cache、内部排序或尝试目标。保留原精确 oracle/126 个 Require，不靠 sleep/retry。
- 修正候选仅构建及静态复查，没有应用/GUI smoke/单测执行或新 native 预算。原 5/1/6 + 1/1 与旧 artifacts 不变，原失败 conjunct/动态根因仍未知；新的 instrumentation 不回填旧缺失值。旧失败源码/EXE/PDB 已在新离线目录另存匹配版本。
- 该离线阶段结束时新候选组合仍为 NotRun，后续单独授权的运行已通过下述 12/0/0；全配置两个大 TU 的路径分析超时仍保留未完成，不能因 subset 完成反推耗时发生层或全套无告警。不追加本批启动、不重开 UIA，不扩 Lua Workspace/LSP/Debug；恢复组合/非 Windows/真实 IME 未覆盖。

## 修正 fixture 后的独立一次验收（2026-10-22）

- 新根 integration-fixture-followup 与旧 integration 的预算/锁完全独立；run-78af267ce71b4bbb85a083ae87c8e4fb 为 12/0/0，新 1/1 已耗尽。原 5/1/6、旧 1/1 与历史 artifacts 不变，不能用本次成功追认旧失败具体 conjunct/动态根因。
- Tab 三阶段 expected/actual/model 精确相等、dirty 0、revision/committed 17/14 恒定；焦点真正由 ASS 转到可见 enabled 非 viewer 控件，隐藏 multiline TabEnabled/EventuallyVisible 均 0。不要将 public-preorder 当作 manager cache 或固定 next-target 规则。
- 125% 下 actual logical client 1280×760→1014×760→1280×760；caret y34→52→34，restored 精确恢复。16×16 owner 字段0差异，6 render/3 query。12 menu sequences/48 phases，queued_actual_closed 均关闭；controller 退休后 local Undo/Redo 与 ASS owner 保持精确契约，快照不是 callback 计数。
- 原 HANDLE/native 与 worker exit 0，无 timeout/kill/cleanup error，不切输入桌面；32 次 observer 有31成功、1次 assertion前 BOOL0/error0，不能称全部枚举成功。1223.9319 ms native / 2498.677 ms supervisor 仅单次完整 workflow 含调度/观测/I/O，不是编辑 latency 或 p95。
- 本轮未改源码/二进制/GacUI、未重跑完整 C++ suite、未提交合并；static 新增 m/p 门禁通过但 full-config 两个 TU timeout未完成。恢复组合、非 Windows、真实 IME/UIA/clipboard及完整编辑器仍未验收；不因本次通过自动扩 Lua Workspace/LSP/Debug，不再追加本批启动。

## 最终审查与主线整合边界（2026-10-22）

- 以 c98647073 为最终父基线，原子提交共享 ASS viewer/语法/活动命令薄层及必需测试文档；c12 recovery 与 c986 drop 的 gate、成员/析构、菜单/XML 和测试均语义保留。独立产品与测试审查无阻塞；canonical 1148 行/149 Require 与已验收版本字面相同。
- 合回主线采用 fast-forward；主工作区七个重叠 tracked 路径单独保护后恢复，其余 dirty/untracked 项保持，不把 project-input/secondary-view/恢复相关未提交内容混入功能提交。最终记录在 build-dir/artifacts/shared-editor/final-integration-review。
- 最终树追加 build-only 四 target 与六 cpp subset 静态门禁，不再运行 GUI/native/单元测试；12/0/0 与完整 suite 属于各自历史版本，不能外推为 c986 recovery/drop 或主工作区 dirty 组合验收。
- 当时证据由附加的 agent/shared-editor-integration worktree 承载；现在已按顶部 owner map 迁移后清理。已另存原 5FB9/151D 接受候选源码/EXE/PDB。旧实验、旧失败与所有耗尽预算不删除、不解锁；不要把源分支存在当成 ignored artifacts 已随 Git 保存。

## GacUI 编辑器配色（2026-10-22）

- 当前入口固定DarkSkin；7052开始把legacy shared light颜色应用到viewer，原host只覆盖grid defaults，导致暗壳白底。修复在Gac frontend config_defaults层，不改shared wx defaults、GacUI或renderer，也不引入完整theme service。
- 用户明确选择保留全部已保存editor颜色：包括全旧白底黑字及partial custom；不能按RGB/IsDefault猜测来源。新profile采用15项dark默认（背景#1E1E1E、正文#DCDCDC）。Preferences Colors→Syntax Highlighting的Restore Editor Theme Colors只改pending/preview，Apply/OK保存，Cancel/关闭不持久化；既有全局Restore仍恢复全部editable，包含这15色。
- GacColorDefaultsConfig统一原grid与editor默认；EditorColorKeys/DarkEditorColors集中15色，既有ASS palette/option subscription消费；caret随Normal，selection仍stock skin。尚无light/system切换或逐色编辑新入口，不把readonly syntax previews误称已全部可编辑。
- 最终固定5dcc组合OFF七target构建成功、完整suite2929/36/0，editor配置8/0/0、grid回归10/0/0。旧C2280、过深artifact路径和grid4/1/5均保留；global Reset oracle仅显式补15key期望，完整JSON断言不放宽。HTTP Restore/Cancel/Apply fixture只在9904 ON编译链接，GUI NotRun；不声称像素/物理输入/IME或其他平台验收。
- 当前能力、扩展边界、具体case名与原结果见[配色记录](../../docs/gacui-editor-colors.md)。下步仍按实际字幕工作流缺口，不自动扩Lua Workspace、LSP、Debug或全应用主题切换；后续GUI验收如需执行须另获短预算。
- 历史暂缓决定：用户当时确认先保留agent/ass-editor-semantics待合回，避免打断主工作区尚未提交、重叠main.cpp/CMake/ledger的Matroska增量。两个原子提交与原分支最终5dcc离线证据不等于后续主线验收；保留原worktree及独立backing artifacts，不自动清理。用户随后已授权合回，实际整合状态单独记录。

## 配色／ASS输入正式主树合并（2026-10-22）

- 用户已授权合回；从ec4fdcb13三方整合071bed3d1和37136c4b7，保留原子历史、新主线--media／视频布局与既有字幕history、draft、selection、rebind、recovery owner。原文档草稿有独立保护，无关untracked不混入；原功能worktree/backing及所有旧artifacts继续保留，不自动清理或解锁预算。
- cac7229bf让WorkspaceLayout构造VideoScrollContainer，旧editor smoke直编layout却只link host／资源，实际LNK2019已保存。移除smoke直编layout并复用既有video_surface target提供完整实现／资源owner，不新抽TU或修改GacUI；独立复核无P1/P2阻塞。必要构建仍须真实link，不能从静态审查推导成功。
- 本次root为build-dir/artifacts/shared-editor/merge-ec4-37136。并行worker等待动态原因未知；有界窗口Partial、两个零长度obj／LNK1136及LNK2019均保留，精确artifact修复不等于产品bug已动态确诊。主产品使用既有wx-free build-gacui OFF profile，完整C++ suite使用独立wx-enabled build-dir，不合成一个跨平台／wx-free full-suite结论。
- 主树main.cpp单TU full-config tidy14.441秒exit0，新增／未归因owned m/p为0；其余七cpp仍与原功能提交一致。独立DB TRIAL ON，非shipping OFF全配置清零。GUI输入、实际Restore/Cancel/Apply呈现、恢复组合、真实IME、Linux/macOS仍未验收；无截图/UIA/CDB或新native预算，不扩Lua Workspace/LSP/Debug。实际新构建和console／配置process结果见[正式整合记录](../../docs/gacui-editor-colors.md#正式主树整合2026-10-22)。
- 新主树六target整体exit0。unit-split先构建成功；重复build的Partial和首轮受限上下文fullsuite 2893 passed／51 failed／22 skipped（2966项）保留，首轮headless逾期启动前拒绝仍NotRun。随后普通用户上下文只核对环境：同exe的lagi_acs18/18；真实test-aegisub以BuildProjectReferences=false复用绑定binary，完整XML2944 passed／22 skipped／0 failed（2966项／295 suites）、helper58/58。非Gac source/tests与ec4相同，没重新fresh-build全部wx对象；具体受限token失败API未动态定位，不宣称产品bug修复。
- 普通上下文editor8/0/0、grid10/0/0各一次，有序18组result/exit markers均核验，root artifacts/am-ec4-normal，独立审计offline/normal-token-check。它们只证明无窗口配置／重启契约，不是新ASS输入或Restore真实GUI验收；旧51fail、Partial、所有GUI失败／预算／artifacts保持原判定。
