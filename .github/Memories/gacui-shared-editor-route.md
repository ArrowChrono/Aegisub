# GacUI 共享编辑器边界

- 走原生 stock GuiDocumentViewer + 应用控制器路线，不嵌入 Scintilla，不另造排版、输入或 Undo 引擎，不修改 GacUI。只抽实际共享的焦点/命令薄层，不先建完整编辑器框架。
- ASS 是单逻辑段落和软换行；tag/body 是同一源文本上的 span。源、草稿、修订和全局历史属于 SubtitleDocument；语法投影、resize、诊断不产生 dirty/history。普通 Revision 包含选择变化，改变行选择须精确增加一次，不能当作 content-only counter。
- 通用 edit/text/* 按焦点 viewer 路由；字幕 edit/undo、edit/redo、subtitle/select/all 的全局语义不变。metadata 单行框不在 viewer scope；其他 multiline viewer 用 stock local history，不能回落到字幕 Undo。
- 产品不为测试加入 Lua 页。第二 viewer 由组合 fixture 独占；Lua Workspace、LSP、Debug 另需源文档、保存/冲突、关闭及进程寿命设计，本批不扩展。
- 共享层不依赖 HWND/COM/UIA/Windows 像素。跨平台是设计硬要求，目前行为验证只针对 Windows；Linux/macOS 尚需真正宿主/backend 与行为验收。
- 按当前符号/XML 语义迁移旧 worktree，不能整份文件覆盖。实验 HEAD 已被主线包含不代表 dirty 功能已整合。保留 draft/pending Unicode、选择导航与 replacement/adoption owner；取消或旧 source 结果不能产生采用。
- 历史验收基线按用户选择仅含已提交 4727bded7b；最终整合时主线已到 c98647073，恢复/拖放已成为 committed 基线，必须保留。主工作区其余未提交输入/恢复相关工作不纳入功能提交，新组合运行仍未覆盖。
- 实验 stock-profile 的 11/0/0 与旧 6/1/4、5/1/5 和全部旧预算/artifacts 保持原处、原判定。最小整合使用主线既有 runtime adapters，不带 stock 开关、不改默认或删除旧适配。
- 几何使用实际 allocation 和公开渲染完成边界；菜单关闭使用 WindowClosed 后 queued same-popup actual-closed，不加 sleep/reclose。单个场景总截止不随阶段重置，首错失败，不以反复启动求通过。
- GUI 验收优先 AutomationService 与基础 native handling。UIA/HRESULT/CDB 和任意范围碎片几何不是本路线通用前置门槛；无独立交互会话不跑真实 IME，隔离桌面也不隔离系统剪贴板。状态快照不等于 callback 次数或像素呈现证据。

当前整合来源、实际构建/测试、一次启动预算及未覆盖项见[整合记录](../../docs/gacui-shared-editor-integration.md)。不得用历史实验 PASS 代替当前配置验收；后续仅按实际工作流缺口另定范围，不自动扩 Lua Workspace/LSP/Debug。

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
- 证据留在附加的 agent/shared-editor-integration worktree；文档中的 build-dir/artifacts/shared-editor 路径以该 worktree 为根，不跟随 Git 提交。已另存原 5FB9/151D 接受候选源码/EXE/PDB。旧实验、旧失败与所有耗尽预算不删除、不解锁；不要自动归档证据 worktree。
