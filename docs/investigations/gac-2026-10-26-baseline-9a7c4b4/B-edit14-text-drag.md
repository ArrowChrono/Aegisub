# B · EDIT-14：普通 ASS 正文文本拖放的能力与停止边界

## 0. 基线、方法与结论

- 应用基线固定为 `9a7c4b4179607b57f6ab3e0120765bf868c83339`；本文应用路径与行号均指该提交，不引用 NumericSpinner 工作区 dirty。
- pinned stock Gac 子模块为 `1351fc7fba67c467a058023a58abff1d1f4f6a83`；下文 `vendor/gacui/Import/*` 行号均指该对象。独立 worktree 未初始化子模块，stock 证据通过现有本地 Git 对象读取，不下载、不 checkout vendor。
- 本轮只读源码、历史、已有 Memory/专题；构建、测试、GUI、native、CDB、网络、依赖安装均为 **0 次**。文中的验收矩阵是未来建议，不是本轮运行结果。
- 证据标签：**[S]** 固定源码事实；**[H]** 本地 Git 历史；**[I]** 由明确源码链推导、未运行；**[U]** 当前材料不能确认的运行行为或产品契约；**[D]** 未来产品/平台决定。

**决策细分：**

1. 鼠标拖动扩大/缩小选区：stock 已有，**不应重做**；本文不新增其 GUI 通过记录。
2. 将已选正文拖到同一正文的新位置、copy/move、即时内容预览：wx 有真实消费者；当前 Gac 普通正文没有该事务接入，**不是只有验收缺口**。
3. stock 的公开 caret、composition、输入事件和文本替换机械能力相当充分，**不能以缺少某个 DnD 命名或 protected offset 为由断言无法接入**。但是完整合同所需的 **capture-loss/cancel 的公开通知及捕获状态退役契约未建立**。因此，要求 stock-only 且覆盖全部取消边界的 EDIT-14 **停在 SDK/宿主能力边界，不进入产品实施**。
4. Windows-only native 宿主适配是另一项必须显式批准的平台范围决定；仓库中 audio 已有私有适配不等于正文获得可复用服务或授权。本文不为此展开 native 绕过设计，不要求修改生成的 Import 文件。
5. 跨 viewer、跨行、外部应用与 autocomplete 不随“普通正文内部拖放”自动成为已承诺的迁移范围。

## 1. 已有文档知道什么；本批新增什么

已有 `docs/gacui-migration-ledger.md:140` 将 EDIT-14 留在 Unconfirmed/Decision，未声称 Gac 已等价，也未声称 stock 有确定缺陷。`docs/gacui-ass-editor-gap-plan.md:24-36,40-44` 已区分 selection drag、文本 DnD、block move、calltip 与 autocomplete；该表是历史 7052 快照，不能以其中旧的“下一批”重新立项已交付功能。`.github/Memories/gacui-shared-editor-route.md` 的“文本与历史”已定义 selected＋active、UTF-8/UTF-16/native 单位和全局历史所有权；`.github/Memories/gacui-ass-input-validation.md` 已记录双击及真实 native 序列的验收限制。

本批新增确认：

- [S] wx 的三个 STC drag 事件、DropTarget、共享 planner、预览事件/Undo 隔离及最终委回原生 drop 是连通的真实链路，不只是闲置 helper。
- [S] pinned stock `dragging` 变量实际仅驱动 `Move(..., true, ...)` 选区变化；读取了 down/move/up 全分支，而非只检索命名。
- [S] 公开的 composition 子节点事件可以早于 stock 父 mouseArea 处理，不应虚构“完全无 preselection 接入点”；当前应用还已有精确内容坐标转换。
- [S/I] 完整生命周期的卡点是没有 public capture-loss/cancel 通知/语义退役合同；audio 的 Windows 私有 subclass 是不同拥有边界，不构成 stock 保证。
- [S] 当前 Gac `TextChanged → UpdateBody → SubtitleDocument::UpdateText` 会立即写 selected＋active 和全局历史；若直接把预览交给该链，就会把 preview 变成真实编辑。未来正文 DnD 必须有独立的瞬时交互门控，而不是重用 UpdateBody 逐帧提交。

## 2. wx：真实输入、预览与提交链

### 2.1 输入和数据流

[S] `src/subs_edit_ctrl_stc.cpp`：

- `DropTarget`，329-365：普通文本落点委托 `DoDropText`；`OnEnter/OnDragOver` 委托 wx STC；`OnLeave` 先 `CancelTextDragPreview` 再 `DoDragLeave`。code mode 多行文本有额外 `InsertCodeText` 分支，**不属于本调查的普通 ASS 产品合同**。
- 构造器，377-379、469-471：受 `wxUSE_DRAG_AND_DROP` guard 安装 DropTarget，绑定 `wxEVT_STC_START_DRAG/DRAG_OVER/DO_DROP`。
- `OnStartDrag`，820-837：先取消旧 preview，取得 `GetSelectionStart/End`，空选区不建交互；用 `GetTextRaw` 保有完整 UTF-8 source、source selection、preview drop/copy/changed 状态，随后 `event.Skip()` 继续 wx/Scintilla 默认输入。
- `OnDragOver`，885-920：仅在本控件已经开始 drag 时显示内容 preview；`event.GetDragResult` 判 copy/move；将当前 preview 中的落点映射回原 source 后，用共享 `BuildTextDragPreview` 产生新文字/选区。不可接受的 drag result 恢复原 source。最终把 source 坐标写回 event 并 `Skip()`。
- `OnDoDrop`，922-934：先把 preview 落点映回 source，**先恢复原 source 和原选区，结束 preview，再把 source 坐标交给 wx 默认 drop**。共享 planner 自己不是最终提交器。

```text
wx/Scintilla StartDrag
  → 保存 source + source range (UTF-8 bytes)
  → DragOver(current preview hit)
      → MapTextDragPreviewPosition → source drop
      → BuildTextDragPreview(source, source range, source drop, copy)
      → SetTextDragPreview (仅控件瞬时展示)
  → DoDrop
      → source drop 映射 → 恢复 source/range → event.Skip()
      → wx/Scintilla 默认 drop 编辑
      → wxEVT_STC_MODIFIED
      → SubsEditBox::OnChangeStc → CommitText → selected-set command session
```

[S] 最后一段应用提交链在 `src/subs_edit_box.cpp:386,1225-1231,1242-1278`：`OnChangeStc` 仅在实际正文不同于行内容时 `CommitText`，STARTACTION 重置 command commit id；`CommitText` 使用完整 raw UTF-8 正文，对 `selectionController->GetSelectedSet()` 写入 `AssDialogue::Text` 并 `AssFile::COMMIT_DIAG_TEXT`。这是 wx 的 selected-set 行为，不能把 Gac 当前 active-only `ApplyText` 当成等价替换。

### 2.2 Preview 隔离、取消与未证实边界

[S] `SetTextDragPreview`（`src/subs_edit_ctrl_stc.cpp:850-874`）保存并临时关闭 modification mask、event handler、Undo collection，完整替换控件文字、更新选区与样式，再恢复这些开关。`CancelTextDragPreview`（876-883）恢复原 source/selection，清 preview active/changed。源码意图明确是瞬时 UI，不改字幕、不记 Undo；本轮没有运行验证该意图。

[S] 可直接确认的取消入口是重新 StartDrag（821）、DropTarget::OnLeave（362）和 `SetCodeMode`（538-542）。普通正文重载 `SetTextTo`（1335-1433）会在禁事件/Undo 期间同步新正文并收起选区，但不调用 `CancelTextDragPreview`；析构（535-536）为空。**这不能直接认定 wx 存在 stale-preview bug**：拖放同步循环及事件时序也由外部 wx/Scintilla 决定。

[U] 当前仓库 `CMakeLists.txt:1801,1843` 通过 `find_package(wxWidgets ... stc)`/库链接消费 wx，不包含相应 wx/Scintilla DnD 实现。没有在本轮读取外部库源码、启动 wx 或建立 drop 的取消/切行时序。因此 Escape、capture stolen、拖放中重绑/切行/关闭以及系统 copy modifier 的最终协商行为，不能仅凭 `event.Skip()` 或 helper 通过记录宣称完整确认。未来若决定完整 wx parity，应补固定版本的外部源材料与有限运行证据；不必为证明 Gac 缺消费者先假装 wx 各取消边界全已验收。

### 2.3 Helper 的确定语义与历史

[S] `src/subtitle_edit_ops.cpp:497-535`，`BuildTextDragPreview`：

- 参数均为 source UTF-8 byte offset；只 clamp/sort，不保证任意 byte 都是合法字符边界，调用方负责由真实 caret 转换。
- 空选区不变；严格内部 drop 对 copy/move 均不变。
- selection 两端：move 不变；copy 允许在边沿复制。
- move 向后时先移除 source range，再将 insertion 减去所选 byte 长；copy 不移除 source；结果选区覆盖新插入片段。
- `changed=true` 表示 planner 走过插入操作，不等价于结果 bytes 必然不同；例如相邻相同片段互换仍可能 byte-identical。应用不能仅靠这个 flag 广播 selected 行。

[S] `MapTextDragPreviewPosition`（538-584）分 preview 未改变、copy、前移 move、后移 move：新插入片段内的 hit 折回 source drop，其他区段按移除/插入长度回映。它解决的是 preview 改变文字后下一轮 hit 的域变化，不是屏幕命中引擎。

[H] 本地 `git log -S BuildTextDragPreview` 指向 `e48ad9ce2529aabbac15c8226858bb3376e646f1`（`sub_editbox: support preview result when drag selected words`），同一提交增加 wx 消费者、共享函数和 3 组测试。当前 `tests/tests/subtitle_edit_ops.cpp:378-435` 可读到双向 move、UTF-8、copy/内部 drop 和反向映射 literal 测试。**仅核读，未运行**；它们也不验证 Gac 消费者或 wx 系统 DnD。

## 3. pinned stock Gac：实际能力，而非名称推断

所有下列 vendor 引用固定在 `1351fc7fba67c467a058023a58abff1d1f4f6a83`。

### 3.1 确实已有 selection drag

[S] `vendor/gacui/Import/GacUI.cpp`：

- `GuiDocumentCommonInterface::OnMouseDown`，19018-19047：左键在 selectable/editable 下 SetFocused，按内容坐标计算 caret，调用 `Move(caret, arguments.shift, ...)`，置 `dragging=true`。
- `OnMouseMove`，18958-19016：当 `dragging` 且 selectable/editable，计算新 caret 后 `Move(caret, true, ...)`；这只是扩展选择，没有提取 selected text、删源/插目标、copy/move 协商或提交。
- `OnMouseUp`，19049-19079：清 dragging；可触发 view-only hyperlink；editable 没有 drop 编辑。
- `GetMouseOffset`，18941-18955：从实际 documentComposition 和 documentMouseArea 全局 bounds 求差。stock 不是按固定 padding 猜命中。

[I] 因此按下已选文字再移动在 stock 中仍走 caret/selection 路径，不能从 `dragging` 名称推导文本 DnD；窗口 border dragging（例如 `GuiGraphicsHost::Moving`）更与正文无关。结论只限已读的 DocumentViewer common interface，不扩大为整个 SDK 所有控件均不可能有 DnD。

### 3.2 公开机械能力充分到哪里

[S] `vendor/gacui/Import/GacUI.h:19765-19797,19823-19833,19922-19945` 公开 `GetCaretBegin/End`、`SetCaret`、`CalculateCaretFromPoint`、`GetCaretBounds`、`EditText`、LoadText/DocumentAndClearUndoRedo、Get/SetSelectionText/Model。`CalculateCaretFromPoint` 在 `.cpp:19525-19532` 直接透传 documentElement；**调用者必须给内容坐标，不是任意 control/client 坐标**。

[S] 当前应用已通过 `BodyDocumentComposition` 找到拥有 `GuiDocumentElement` 的真实 composition（`src/ui/gacui/editor_window.cpp:1504-1518`），`OnBodyMouseDown`（1661-1667）/`OnBodyDoubleClick`（1692-1696）用实际 sender global bounds 与 document global bounds 求内容坐标，才调用公开 caret hit-test。故 **protected GetMouseOffset 不是已证实的应用层障碍**，更无理由提出猜 offset/hit-test。

[S] `GuiGraphicsEventReceiver`（`GacUI.h:4220-4270`）有 mouse down/up/move/leave，previewKey/previewChar，但没有 previewMouse 或 capture-loss 事件；`GuiGraphicsEvent`（3817-3958）按附加顺序执行 handlers，没有公开“插到 stock handler 之前”的优先级参数，而且同 receiver 的 Execute 不因 handled 提前停止。

[S/I] 但是 `GuiGraphicsHost::RaiseMouseEvent`（`.cpp:4880-4916`）从命中 composition 向父冒泡，**节点执行后**检查 handled；viewer 构造/模板安装把 stock mouseArea 设为 `containerComposition->GetParent()`（20313-20323、20219-20247），而内容 container 是其子节点。因此在真实内容子节点处理并消费事件有先于 stock selection handler 的公开结构基础。不能笼统说“没有 previewMouse 所以一定必须改 SDK”。未来仍须按实际 template/裁剪/捕获路径验证，不允许把另一棵任意 composition 或空白 viewport 命中当成已证明拦截。

### 3.3 完整取消合同的硬停止点

[S] `GacUI.h:2353-2545` 的完整 `INativeWindowListener` 包含 focus、enable、close/destroy、mouse/key 等通知，但没有 capture-lost/cancel-mode；`GuiGraphicsEventReceiver` 完整声明同样没有该通知。

[S] `GuiGraphicsHost` 在 `.cpp:4778-4787,4919-4941` 自动获取 capture，缓存命中 composition/button state，并在 MouseUp **派发前**释放 native capture；`ResetMouseCapture`（4765-4776）、`MouseUncapture`（4791-4797）清内部状态但没有通知语义交互 owner。`DisconnectCompositionInternal`（4740-4753）可清被移除 subtree 的捕获关联；这不是 OS capture stolen 的回调契约。不能把 `lostFocus`、`mouseLeave` 或下一次 `mouseMove.left=false` 当成所有 capture-loss 的即时、完整替代。

[S] 本仓库已有直接证据说明 owning native 适配是独立问题：`src/ui/gacui/audio_waveform.cpp:128-169` 私有 `CaptureProc` 处理 `WM_CANCELMODE/WM_CAPTURECHANGED/WM_NCDESTROY`，区分 stock 正常 MouseUp 的嵌套 capture release；`CancelInteraction:831-866` 还通过 `DisconnectComposition` 退役 pinned host 的残留状态。它绑定私有 AudioWaveform::Impl、native subclass、lifetime、pending serial、回调，**不是 public stock 服务，不是当前 ASS adapter 的能力**。

**[I/D] 有限结论：**以“只用 pinned stock 公开跨平台合同、不新增 native 宿主适配、全部取消边界可证明”为成功标准，当前材料不足以承诺完整文本 DnD，明确停止。卡点是 capture-loss/退役的通知与顺序，而不是文本拼接、UTF 转换或某个 DnD 命名。Windows 专有 owning adapter 在技术上是另一可能范围，但本调查不设计、不实施、不把既有 audio 私有做法自动移给正文。

## 4. Gac 当前普通正文 owning 层

| 边界 | 固定基线事实与后续约束 |
| --- | --- |
| 正文控件 | [S] `src/ui/gacui/editor_window.cpp:517` 创建 stock `GuiDocumentViewer`；`BodyBehavior:243-250` 是 plain、soft-wrap、Singleline（ASS 源是一个逻辑段落），不是另一个文本引擎。 |
| 当前输入 | [S] `TextChanged` 绑定（862）→ `UpdateBody:3073-3104` → `SubtitleDocument::UpdateText:686-720`。pending surrogate 延迟、非法 Unicode/NUL 抛错，不能为 preview 规避。 |
| native → bookmark → helper | [S] `BodyBookmarkOffset/BodyCaretPosition:2849-2873` 按真实段落 WString/native column 转 UTF-8，再用 `text_offsets.h:8-34` 得固定 UTF-16 units；`SubtitleTextSelection` 定义在 `subtitle_document.h:98-104`；helper 则吃 UTF-8 bytes。Windows wchar=16 不能推广到跨平台 native caret。 |
| selected＋active | [S] `SubtitleDocument::UpdateText:686-720` 将新正文写所有 selected rows，并额外包含不在 selected set 内的 active 行；`ApplyText:662-664 → ApplyEdit:723-745` 的无 timing 路径仅改 active。未来普通正文 DnD 应先明确采用普通输入语义，不能误接 active-only 词菜单替换。 |
| 全局历史 | [S] UpdateText 确保 before bookmark、RecordChange、after bookmark（710-718）；`EndTextEdit` 在 header:338 结束 coalescing。EditorWindow `SelectionChanged:920-929` 更新书签/结束编辑，`UndoRedoChanged:931-936` 清 stock local history。不能新增第二套 Undo，也不能 preview 每次触发 SelectionChanged/UpdateText 写全局历史。 |
| 瞬时预览 | [S] 整个固定提交的 BuildTextDragPreview/MapTextDragPreviewPosition source callers 只有 wx；Gac editor 字段/事件链中没有普通正文 drag source/range/drop/copy/preview 状态。结合完整 mouse down/move/up 与 UpdateBody 阅读，确认是缺接入，不是单纯检索不到函数名。 |
| 取消/重绑入口 | [S] `LoadEditor:2892-2919` 清 calltip/词菜单/双击状态，重载 active 正文及书签，并清 timing draft；`SelectionChanged:3281-3286` 调它。content/selected-set/active listeners（979-1004）、focus（867-875）、WindowClosing/Closed（940-950）、析构（2532-2576）各有已有状态退休。未来文本 DnD 必须在拥有的这些边界先撤销旧交互，且不要为 cancel reload 顺带清无关 timing draft。当前不能把这些其他 feature 的 cancel 当成 DnD cancel 已存在。 |

**未来边界图（仅依赖图，不是获准实施方案）：**

```text
stock 内容输入/真实 caret/public geometry
  → Gac 正文交互 owner（缺：source/line/revision/selection/interaction 身份）
     → shared UTF-8 planner + preview-position mapper（已有）
     → 仅 viewer 的瞬时展示（缺：与 TextChanged/SelectionChanged/历史隔离）
     → 终端 drop 再核 source/line/revision/owner
     → byte-identical 则不广播；真实变化才一次 UpdateText + 精确书签/全局历史
  ← Escape / line/rebind/content/close（应用入口已有、DnD 未接）
  ← capture-loss / canceled native input（stock public 完整合同缺口）
```

## 5. 范围矩阵：不要把不同产品混成“drag parity”

| 用户动作 | wx 已知 | Gac 当前 | 分类 |
| --- | --- | --- | --- |
| 左键拖动选择范围 | [S] STC 承担普通 selection；本轮未读外部实现 | [S] stock down/move/up 明确 Move selection | 已存在，不应重做；动态验收另计 |
| 已选正文在同一正文中 move/copy | [S] 三 STC 事件及真实预览/默认 drop 消费链 | [S/I] stock 此链只做选择；应用无 DnD 事务 | 真正应用缺口；完整生命周期暂受 SDK/宿主合同阻塞 |
| drop 自身内部/边沿、前后 mapping | [S] helper 规则明确，wx 使用 | [S] 无该应用消费者 | 算法已有，不重写；不能据此说 Gac 已支持 |
| preview vs final | [S] wx 隔离 preview，再恢复 source 后默认 drop | [S] 正文输入会立刻入模型/历史 | 缺 owning 瞬时交互，不可逐帧 UpdateText |
| Escape/capture loss/切行/重绑/关闭 | [U] wx 局部取消入口已知，外部默认链未核 | [S] DnD 状态本身不存在；stock capture 通知不足 | 不可借其他 feature 通过记录宣称 DnD 已验收 |
| 跨 viewer | [S] wx wxTextDropTarget 可接受 text；但内部 preview 仅源控件的 active 标志成立时启动 | [U] 没有已定义普通正文跨 viewer DnD 合同 | 需独立产品决定，不隐含纳入 |
| 跨行 | [S] wx body 是单个活动行控件，selected-set 可广播；不是同时存在多个行正文 drop target | [U] Gac 单活动正文，不存在已承诺的跨行 DnD 目标语义 | 需明确选择“切行取消”或“专门跨行传递”；本轮建议前者作为普通内部范围 |
| 外部应用 text DnD | [S] wx DropTarget::OnDropText→DoDropText 有接受入口；普通 drop 不要求 drag_preview_active | [U] Gac 没有该外部 DnD 接入合同；现有文件 drop intake 不等于 text payload | 不算同正文内部拖放；文本类型、换行归一化、安全/复制语义另定 |
| autocomplete | [S] 当前普通 ASS 路径是 CallTipShow/SetHighlight 和共享 calltip；未建立普通 autocomplete 消费链 | 不在本调查范围 | 不重开 LSP/Lua Workspace/Debug 或新补全任务 |

## 6. 剩余未知与为什么不能靠当前材料消除

1. [U] wx 系统 DnD 的 Escape、capture loss、跨应用协商及拖动期间重绑时序：本仓库仅有应用 consumer 和外部 wx 链接；不允许本轮读取生产网络/下载固定外部实现或运行 GUI，因此不能填为“已通过”。
2. [U] public 子节点拦截在实际 XML template、blank viewport、滚动、fractional DPI 下的组合输入时序：结构上有入口，但没有运行证据；后续不能用猜偏移/容差替代真实几何与裁剪核对。
3. [U/D] 一个可接受的完整 capture-loss 通知/取消顺序是否由下一版 stock SDK 提供：当前 pin 明确没有此公开合同，未来 SDK 内容不在本地材料内。未进行网络查询，也没有创建 SDK 修改任务。
4. [D] 产品是否要求仅“同一个普通正文内部 copy/move”或 wx 外部 text DnD 全等价；跨行是 cancel 还是数据传递；是否接受 Windows-only native owning adapter。这些不能由源码决定。
5. [U] 本轮不证明性能、触发阈值、autoscroll、真实鼠标/IME/系统 clipboard/DnD transport、非 Windows 行为；也不从历史 ASS 双击/block movement 通过推导它们已覆盖。

## 7. 具体互斥决定与停止边界

| 决定 | 影响 |
| --- | --- |
| **建议：维持 stock-only 约束，EDIT-14 保持 deferred；先解决 SDK/宿主 capture-loss 契约后再实施** | 不碰 vendor/Import、不加 Windows 私有输入路径；本轮报告已把缺口具体化，可用于提出最小 SDK 合同请求。应用产品实施不应先行。 |
| 明确批准 Windows-only native owning adapter + 同正文内部 copy/move | 平台范围缩小，必须单独确认 native input、正常 release vs loss、关闭/重绑与 host bookkeeping 的责任和验证预算；不能直接复制 audio 的私有实现。**本轮未授权，本文不提供该实现方案。** |
| 批准跨平台 SDK 正式能力变更 | 属 SDK owner 任务，需上游源码/构建与平台验证流程；应在 SDK source 的 owning 层修改并更新 pin，绝不直接改生成 Import。它不自动批准全部跨 viewer/外部 DnD。 |

“只做能拖一下、以后再补 cancel”不是满足本用户完成标准的第四条路线；不接受丢失取消边界、逐帧 commit、默认成功、模拟输入清状态或第二文本引擎。

当前条件不足以给出能兑现完整产品合同的实施 prompt，因此 **不提供产品实施 prompt**。可以直接将本节的具体 capture-loss/retirement 需求交给 SDK/平台 owner 作范围决定，不能把它伪装成一段无前置条件的实现指令。

## 8. 若前置合同将来满足：最小范围、ownership 与验证入口

此节仅为后续排期，不是解除阻塞或本轮授权。

- 最小产品范围：一个普通 ASS body 内已有 selection 的 move/copy；内部/边沿 drop、双向 preview 映射；一次最终普通正文 selected＋active commit；Escape/capture loss/source/revision/line/rebind/close 终端 cancel。明确不纳入跨 viewer/跨行/外部 payload、autocomplete、visual tools 或 marker。
- ownership：Gac 应用 adapter 在 `src/ui/gacui/editor_window.cpp/.h` 及确有消费者才抽取的薄正文交互组件；复用 `src/subtitle_edit_ops.cpp/.h` 和 `src/ui/gacui/text_offsets.h`，不重写算法；模型所有权留 `SubtitleDocument`；SDK capture 合同由 SDK owner，平台边界由获准 native host owner。可能冲突文件为 editor_window、直接 Gac smoke/输入 fixture；NumericSpinner 正在修改同一 EditorWindow，须在其最终提交后串行 reconcile。
- exp-first：当前未定位一个需要立刻修复的共享算法 bug；Gac DnD 新集成属于 Gac owner，不应倒灌 exp。未来若 literal oracle 揭露共享 planner 的既有缺陷，应先在 exp 修复并提交，再合入 Gac；SDK 变更不属于 exp 业务层。
- 独立 oracle：人工固定 literal source/output/UTF-8 bytes/UTF-16 bookmarks，不能用被测 helper 生成 expected。至少保留下面表和多个逐轮 source-drop 映射；完整模型/selected 异文行/timing/metadata/revision/history/bookmark 一并比对。

| source、selection、source drop | 预期文字与选区（未运行 oracle 建议） |
| --- | --- |
| `one TWO three`，bytes `[4,7)`，move→13 | `one  threeTWO`，bytes/UTF-16 `[10,13)` |
| 同上，move→0 | `TWOone  three`，`[0,3)` |
| `one TWO`，`[4,7)`，copy→0 | `TWOone TWO`，`[0,3)` |
| 同 source，move/copy→5 | 原文不变；保留 `[4,7)`，不广播异文 selected 行 |
| `甲😀X乙`，bytes `[3,8)` / UTF-16 `[1,4)`，move→0 | `😀X甲乙`，bytes `[0,5)` / UTF-16 `[0,3)` |
| 同 source/selection，move→11 | `甲乙😀X`，bytes `[6,11)` / UTF-16 `[2,5)` |
| 同 source/selection，copy→0 | `😀X甲😀X乙`，bytes `[0,5)` / UTF-16 `[0,3)` |
| 同 source/selection，drop→7（合法字符边界、选区内部） | copy/move 均原文不变；不能拆 surrogate/UTF-8 scalar |

- 直接测试：先补确有行为缺口的应用交互状态/提交测试，已有 shared helper 测试不复制；重点是连续 preview 多次不改 AssFile/history、一次 drop 的 exact Undo/Redo、selected＋active（active 在 set 外）、异文 selected 行、byte-identical no-op、正反书签和 source/revision 改变拒绝旧 drop。初始 selection、语法投影、calltip/spelling 不应产生额外正文 commit。
- 有限 GUI 建议：获准后最多 2 次 focused + 1 次 composition，不以重试计数清零。focused 用 CJK/emoji/ASS tag/`\N`/软折行/双向拖放/Ctrl copy/自选区/edge/滚动；每次 preview 核 source/revision/history 不变、实际可见预览与精确落点，drop 一次后 exact Undo/Redo。必须另含 capture stolen/cancel-mode、Escape、切行、重绑、关闭/重开与 stale drop 拒绝，正常 MouseUp release 不应被误判为 loss。
- composition 用同 profile/document/window 串联普通输入、菜单/快捷键、calltip/词菜单、timing draft、拖放、Save、正常关闭和无 reseed 重启；不能仅引用其他模块历史通过。保留可重放场景与完整 literal oracle/状态/必要图像收据；采用不可重置总截止时间，超时失败，保存全部失败。具体平台/DPI、物理输入与 OS transport 未覆盖须逐项报告。

**最终状态：只有调查文档完成；未实现 DnD、未修复共享/SDK bug、未运行或通过任何 GUI/native 验收，EDIT-14 的 release gate 未关闭。**
