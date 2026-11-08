# GacUI visual tools 离散命令验收

## 范围与对照

2026-11-08，在 Gac `112e377ec` 和 exp `0ab0f2c59` 的 transform 基线上，
补齐 Rotate Z／Rotate XY／Scale 的八个方向命令、Scale X/Y Normalize 子工具，
以及 Rotate／Scale／Origin 普通和大步长六项设置。主工具仍为 5/9，Cross、
Shear、Vector Clip、Measure 和 Motion Track 没有在本批交付。

共享 controller、纯数学 policy、wx 调用和十二个单元测试已提交到 exp
`dfef672609`；Gac 使用相同共享实现。wx 绘制、Prepare／Draw／Finish、
批量 GL 提交和性能计时边界没有改动。本批没有重新采集 wx 性能配对，
不据此宣布性能通过，也不沿用上一批的性能例外。

| 操作 | 行为 |
|---|---|
| Z 左右 | active 的 frz 加减普通／大角度步长，给 selected 源行赋同一结果 |
| Z 上下 | 各 selected 行的 origin，无 origin 时用各自 position；上键减脚本 Y |
| XY 方向键 | active 的对应角度基准；右增 fry，上增 frx；保留未操作轴 |
| Scale 方向键 | active 双轴基准，右增 X、上增 Y，零下限；保留小数步长 |
| Normalize X/Y | 每行独立保持比例，将固定轴设为 100；非法行导致整批拒绝 |
| 六项设置 | 复用既有 option key；普通／大默认为 1/15、1/10、1/10，范围分别 0.01–180、0.01–100、0.01–1000 |

selected 按源行身份处理，包含折叠和当前时间外选中行；active 可以不在 selection。
Drag 和矩形 Clip 不获得 Nudge。工具 exact hotkey context 先于 Video fallback；
普通方向键用 normal，Alt 方向键用 large，Scale 两个 Normalize 图标位于子工具区域。

## 事务与实际呈现

Gac 将连续 Nudge 放在同一个 preview 中，500 ms idle、失焦、工具切换或其他
编辑命令先收尾，一次提交到现有 SubtitleDocument 历史。立即 Ctrl+Z 会先收尾
再撤销；不另建历史。wx 保持原有 live edit＋500 ms amend 行为。Gac 数值 no-op
和同一批次返回初值保留原始字节；wx 原有 SetOverride 可能规范化等值 tag。
这两项宿主差异明确保留，不能称为逐事件完全相同。

Nudge→Normalize 是两个历史项：Normalize 意图等待 Nudge Final 及新基线实际
drawn 后再执行；pending 状态覆盖整个等待。外部文档、源、帧、选区、viewport、
工具或宿主变化撤销意图。Nudge 后立即鼠标 Press 会结束键盘批次，但 Final 未
绘制前仍拒绝开始新命中；迟到 Up 不增加历史，不通过猜测坐标或重试放宽准入。

detached 默认工具 context 已接线；原有 detached keyboard dispatcher 只转发
media commands，Ctrl+Z/Y 不进入 EditorWindow。该既有缺口未在本批修复，
新命令的 detached 真实键盘组合不算已验收。普通 OpenGL fixture 自有的窗口
验证也不等于完整工作区 detached 组合。

## 可复现验证

构建保持已有配置：Gac 使用 `build-postmerge-four-tasks` 的 RelWithDebInfo，
首选项 HTTP fixture 使用 `build-gacui-preferences-validation` 的 RelWithDebInfo；
exp 使用自身 `build-dir` 的 RelWithDebInfo。前两者与上一批功能开关不同，
测试数不能当作相同配置的增减。产物根为 `artifacts/visual-command-port`。

| Requirement | Evidence |
|---|---|
| active/selected、隐藏源行、轴极性和小数步长 | `visual_edit_controller.nudge_rotate_z_uses_active_angle_for_hidden_selection_and_accepts_repeated_commands`、`nudge_rotate_z_origin_uses_each_selected_source_without_editing_unselected_active`、`nudge_rotate_xy_uses_active_axis_and_keeps_other_selected_axis`、`nudge_scale_uses_active_pair_decimal_steps_and_zero_clamp` |
| Normalize 各行比例和整批拒绝 | `normalize_scale_uses_each_hidden_source_ratio_without_editing_unselected_active`、`normalize_scale_rejects_invalid_selected_axis_atomically_and_allows_dependent_zero` |
| no-op、非法输入、交互所有权 | `discrete_commands_preserve_exact_noop_without_inserting_inherited_tags`、`opposite_nudges_restore_exact_burst_baseline`、`discrete_commands_require_supported_mode_visible_active_and_nonempty_selection`、`discrete_commands_reject_pointer_interaction_without_losing_its_draft`、`nudge_rejects_invalid_input_without_partial_geometry_or_draft_changes`、`nudge_origin_rejects_late_selected_overflow_before_mutating_earlier_rows` |
| 实际 renderer、preview、隐藏行、Save/reopen、单次历史 | `VisualToolsNativeRepeatedNudgeUsesSettingsHiddenSourcesAndOneIdleCommit`、`VisualToolsNativeNormalizeUsesEachHiddenSourceRatioAndExactHistory`、`VisualToolsNativeDiscreteCommandsRejectOwnerGateAndUnsupportedModes` |
| Final 交接 | `VisualToolsNativeNudgeNormalizeAndPressRespectFinalHistoryBoundaries` |
| 默认键、正文焦点、modal、立即 Undo/Redo 和实际 Normalize 工具栏 | `SmallCommandsVisualDefaultKeysRespectFocusModalAndPendingHistory`，HTTP Controls＋IO，`keyboard-2.log` |
| 六项设置 UI 和 24 个非法分区 | `VisualNudgeNativeControlsAndComplexOwner`；六个 `VisualNudgeReject…InvalidPartitions` 和六个 `VisualNudge…InclusiveBoundsAndStep`；全部 20 项清单在 HTTP 场景及结果 JSON |
| Apply／Cancel／OK／Restore／重开 | `VisualNudgeCancelPreservesBytesAndOwner`、`VisualNudgeApplyExactlySixKeys`、`VisualNudgeOKPersistsAndCloses`、`VisualNudgeRestoreNoPreservesDraftAndBytes`、`VisualNudgeRestoreYesPersistsDefaults`、两个 reopen 用例 |
| 新进程持久化 | `VisualNudgeApply`、`VisualNudgeReopenAndReset`、`VisualNudgeRestoredReopen`，三进程均正常退出 |

定向 CTest 65 项通过（含 setup）；最终完整 C++ 为 **2,916 passed、12 skipped、
0 failed**，`full-cpp-runtime-final.log` 保留完整输出。12 项分别为该构建配置
未启用的独立 drawing Skia 测试 11 项和 Unix 专属 native-library 测试 1 项。
补齐现有 application-local libplacebo／LsmasNative runtime 后的运行曾为
2,913 passed、15 skipped、0 failed；AviSynth runtime 补齐后的最终运行独立
保留，初始更多 skip 的结果没有替换或删除。
exp 最终完整 C++ 为 2,928 passed、2 skipped、0 failed。

Gac native 20 项有序场景分别通过普通 OpenGL、强制 fixed-function 和 libplacebo；
实际 backend、forced flag、exit code、deadline 和完整 PASS 清单由每轮 supervisor
与 result 文件给出。最终成功目录：

- 普通 OpenGL：`runtime/gacui-visual-tools-a2352627afdf4f5ea383a6252134a987`。
- fixed-function：`runtime/gacui-visual-tools-467019170fcf4a5583eb4d6fb95c751e`。
- libplacebo：`runtime/gacui-visual-tools-cd2b0d462247468198eb7d3bbf998d6c`。
- 工作区默认键：`runtime/gacui-media-commands-d31d6e5b300c4e28983a788b271141cd`。
- 设置 HTTP：`preferences-gui/gacui-preferences-http-a58661770f524c1f8a987e6de6d8579e`，
  20 cases，120 秒 supervisor／5 秒 request 上限；实际约 33 秒，原生截图已核对。

wx 五个原生场景通过：`geometry-rotate`、`geometry-xy-no-clip`、
`geometry-scale-nudge`、`geometry-normalize`、`geometry-nudge-origin`。
exp 的 `build-dir/visual-command-port/native-evidence-summary.json` 绑定实际 libass、
本轮进程、驱动、保存／Undo ASS、窗口及帧截图；没有切换用户桌面。

所有改动 C++ translation units 已运行独立 compile database 的 clang-tidy，
退出码均为 0；新增代码的 modernize/performance 告警已消除，既有告警保留。
原生驱动修复的 Slopwatch targeted no-baseline hook 通过。没有新增或删除 worktree。

## 失败、修复和未覆盖项

所有失败保留在相同产物根；运行次数未重置，未放宽断言或增加总时限。

1. native 命令首轮 ASS oracle 把改写 tag 留在原位；已有 SetOverride 会将其追加到
   首 block 末尾。只修正独立完整文本期望，第二轮原范围通过。
2. 新增 Nudge→Normalize 场景揭示 pending 状态在 Final reset 与新基线 drawn
   之间提前报告完成。将待执行 Normalize 也计入 pending，原断言随后通过。
3. 工作区键盘首轮输入 `{` 包裹已有选区，得到错误 fixture baseline。
   改为先真实 Backspace 清空，再 Type 并断言完整 ASS；原快捷键断言通过。
4. 设置 Restore 后重开触发旧 readonly palette oracle：`37136c4b761` 加入默认色
   Restore，`678a749aa8` 更新配置 oracle 却遗漏 readonly preview 的阶段期望。
   独立修复提交 `387ebb644`，保留离线 red/green 和完整失败 HTTP 运行。
5. libplacebo 首轮缺少 application-local DLL，在任何工具场景前失败。补齐已有
   runtime，记录少量关键 DLL 指纹，然后完整重跑；不是 renderer 回退或忽略失败。
6. wx 截图驱动把 dialog HWND 存在误当作 filename Edit ready，来源 `3a3a065c101`。
   exp `10bbaf5f3`／Gac `527dcea6eb` 只增加既有总期限内的精确 child 等待，
   保留 PID/owner、唯一匹配、文本回读和 PNG 断言；一次重跑通过，其余四项首次通过。

本批不提供新性能数字；渲染热路径没有改变。未覆盖物理输入、其他 GPU／平台、
完整多 DPI、新命令的 detached 键盘组合，以及文字渲染／未移植工具。
后续从文字测量、绘制和字体资源生命周期开始推进 Cross，不把本批命令对等计为
新增主工具。
