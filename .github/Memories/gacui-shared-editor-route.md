# GacUI 共享编辑器

## 文本与历史

- 使用 stock GuiDocumentViewer＋应用控制器，不另造布局、输入或 Undo 引擎，不为测试加入产品 Lua 页；只抽有实际消费者的薄层。Lua Workspace/LSP/Debug 不属于隐含范围。
- ASS 为单逻辑段落和软换行，tag/body 是同一源文本上的 span。源、草稿、修订和字幕全局历史归 SubtitleDocument；语法投影、resize、诊断不产生 dirty/history。普通 Revision 包含选择变化，不是纯内容计数。
- edit/text/* 按实际焦点 viewer 路由；字幕 edit/undo、edit/redo、subtitle/select/all 保持全局语义。metadata 单行框不属于 viewer scope，其他 multiline viewer 用本地 stock history。
- helper UTF-8 byte offsets、固定 UTF-16 SubtitleTextSelection bookmark、native WString caret 分别转换，复用 text_offsets／宿主转换，不把 Windows wchar 宽度推广为跨平台格式。
- 观测半开文字范围时，`GetCaretBounds` 的起点用 following-side（false）、排他终点用 preceding-side（true）；否则会借用后续 emoji/异体字体的 metrics。当前投影若承诺绑定 general Revision，还须监听只发 `file_saved` 的保存边界并实际刷新，不能在 getter 中重贴 revision。依据见 [inline spelling](../../docs/gacui-inline-spelling.md)。
- 普通正文输入复用 UpdateText 的 selected＋active 语义；只替换当前行的命令使用 ApplyText（不带 timing 的 ApplyEdit），不能将正文广播到其他选中行。精确 before/after bookmark 与全局历史仍由 SubtitleDocument 拥有。纯导航、close-skip、双击只有选区效果。grid-only 刷新不清 timing draft。真实输入事件与程序化 ApplyEdit 必须沿各自处理链建立 oracle，不能互换。

## 普通 ASS 块步进移动

- Edit 菜单的 Move ASS Block Left/Right 使用 `gacui/edit/block/left`、`gacui/edit/block/right`，进入既有 Preferences Hotkeys；不新增默认绑定，不承诺默认 Alt+Left/Right。菜单使用当前正文保留的 caret，热键只认实际正文焦点；其他 viewer/metadata/timing/grid/modal/popup 不借用正文目标。
- 每次完整 source 重新 tokenize，复用 MoveBlockAtPosition。两端均在块内时随 UTF-8 delta 移动并保留方向，否则按 wx 收起；新 UTF-16 bookmark 必须从替换后的完整 source 换算。确有内容改变时普通 UpdateText 一次广播 selected＋active，前后 EndTextEdit 隔离事务；byte-identical/unhandled 不调用 UpdateText，避免覆盖不同正文的选中行。只刷新正文及 grid，不能用会清草稿的全量 RefreshRows。
- 2026-10-25 本批 A4 五阶段＋I1 六阶段实际通过，各两次正常生命周期；A4 20 项 literal 矩阵，I1 同 profile/document/window 串联菜单、热键、calltip、真实 spelling/thesaurus、toolbar、draft/history、Save/Close 和不 reseed 重启。共享编辑直接测试 58/58（含 nudge 9 项），全 C++ 2993＝2971 pass＋22 skip、0 fail/error；两份生产 cpp tidy 无新增 modernize/performance。实际 focused4/5、composition1/2，A5/I2 未用，A1/A2/A3 新场景错误及全部失败保留。Windows x64 RelWithDebInfo/120 DPI 之外、强制 loading/no-active/read-only GUI 门控不作覆盖承诺；EDIT-12 仅关闭该子能力，EDIT-13/14 和 GAC-EDITOR-MARKER-001 状态不变。详见[契约、验收与恢复](../../docs/gacui-ass-block-movement.md)。

## Thesaurus 共享契约、接入与验收边界

- 2026-10-25 初始静态核证：共享 OnLanguageChanged 在取消旧 load 前对空语言／缺文件提前返回，旧结果仍可发布；原始引入为 dbf5af1d4914。后续仅获 cancellation 修复授权，按 exp-first 提交 bd705c79dc4e876f8b12d910dd611101299fd049，将取消前移到所有 early return 之前；已合入 Gac，合入后定向 13/13、全 C++ 2984 = 2962 pass + 22 skip、0 fail/error，受影响 target 构建及独立 tidy 通过。不能以 Gac stale guard 遮盖共享发布错误；契约见[共享加载生命周期](thesaurus-load-lifecycle.md)。
- 真实 wrapper 测试在修复前复现 Disable／missing-language 两项失败（13 项中 11 pass、2 fail）；exp 最终定向 13/13，全 C++ 2841 = 2839 pass + 2 skip、0 fail/error。新测试四处单 mutex lock_guard 等价改为 scoped_lock 后断言和等待边界不变，最终新 modernize/performance 告警为 0。wx 仅构建通过，不是 runtime 验收；原始红失败与初始 source-only 调查均保留。
- 后续已单独获准并实现 UI-thread `Unavailable/Loading/Ready` 查询＋状态变化通知；Lookup 为空、语言列表存在或 UI lifetime 有效仍不证明 ready。通知表示当前 enum 变化，不承诺不可变请求边沿历史。Ready 只表示当前词库安装成功。发布用 MainAsyncIfAlive move-owned 结果，核对 lifetime/cancel/current token，避免新 consumer 的 shutdown join 等待 UI publication；先写的回归在同步草稿上实际失败，异步实现后直接测试 22/22、全 C++ 2993 = 2971 pass + 22 skip、0 fail/error。Path/Dictionary 仍仅清语言缓存，不增加热重载。
- 当前 Gac consumer 已实现并在 A4/I1 的有限 Windows 工作流内验收：共享 spelling word menu、独立 thesaurus language、分组原始候选、active-only ApplyText 与精确全局 history；空分组仅作禁用 label，括号注释不剥除。关闭先断开 listener 再销毁 provider，语言/state/文档/焦点等边界撤销旧意图。不把组装的场景当成已执行覆盖。
- 原定向 A1/A2 均失败，原 2/2 已用尽；这两次不能作为完整验收。A1 是新 scenario 错假定实际 SDK 能往返 Apps token；用户明确批准后，A2 在同一私有 session 对核对 PID/HWND/thread 的窗口定向 VK_APPS down/up，取得两次真实菜单，但不属物理键盘验收。A2 又错假定打开 owned popup 时 !Type 会穿透正文；107 份 fresh state 显示正文/ASS/menu 未变。既有 previewCharInput 保护源自 bd8fb264ce，不应移除；错误预期归本批未提交 scenario，不是产品取消失效。首阶段通过不等于第二阶段或重启/组合通过。保留全部失败、6 项原始用户 dirty 与未覆盖的直接文本突变因果边界；EDIT-13 仍 Partial。见 [当前实现与失败证据](../../docs/gacui-inline-thesaurus.md)。

- 用户后来仅追加 A3 一次（含相同受限定向 Apps 输入），并明确验收后提交当前 exp-probe-gac，不合入 exp。A3 已失败：前两阶段和纠正后的字符隔离/正文重入/Undo 通过；第一次 SaveAs 成功，但词菜单打开时 Ctrl+S 被既有 OnKey popup 边界消费，102 份 fresh state 保持 revision19/committed13/menu interaction76 不变，第二次 Save 未发生。错误归本批未提交 scenario，不是 file_saved 撤销失效。在 A3 checkpoint，原 2＋追加 1 已全部使用（3/3），组合 0/2 未运行；当时按约定停止，没有自行 A4。直接文本突变及保存事件本身撤销仍打开菜单的因果边界均未动态覆盖。该 checkpoint 尚未验收；之后的新增授权及通过记录见下条。本批未新建 managed worktree，当前含六项用户 dirty 的工作区不能删除。

- 用户随后明确要求同 session 持续完成，并额外批准最多 A4/A5 两次。A4 四个定向阶段和 I1 五个同 profile 组合阶段均通过，各有三个正常退出生命周期；实际 focused4/5、composition1/2，A5/I2未使用。新场景保留 popup 内 Ctrl+S/字符不穿透检查，经真实 File 菜单保存、等待新 revision 与当前投影；组合 spelling 后先等 native menu 退役再 Undo；三次关闭使用 fresh Controls→native 主 HWND 映射。保存/重绑/重启/缺GB词库恢复和独立语言持久化均有本轮证据，无reseed。全部失败仍保留；直接text/save取消仍打开popup、Loading UI、其它平台/DPI及物理键盘不作动态覆盖承诺。

## 宿主

- 借用模型的 UI controls 先销毁、模型后销毁，异常 unwind 同样遵守。viewer rebind／controller retirement 解除订阅并清过期交互状态；共享策略不依赖 HWND/COM/UIA。
- Tab eligibility 走 control 祖先，EventuallyVisible 走 composition 祖先；只隐藏 composition 不一定移出 Tab 导航。控件重挂用公开 RemoveChild/AddChild，中间 RAII 拥有，不强制聚焦掩盖宿主错误。

GUI 验证见[自动化边界](gacui-automation-boundaries.md)，具体输入策略见[ASS](gacui-ass-input-validation.md)，配色见[主题](gacui-editor-theme-gui-validation.md)。
实施／验收：[共享整合](../../docs/gacui-shared-editor-integration.md)、[ASS 实施](../../docs/gacui-ass-editor-semantics.md)、[ASS 收口](../../docs/gacui-ass-input-acceptance.md)。
