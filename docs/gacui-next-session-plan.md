# Gac 整合、端点下划线与有限验收记录

> 本文保留端点批次的历史记录。当前 A/B/C 交付与组合后的实际验收见[后续批次记录](gacui-next-batch-acceptance.md)；不要据旧行动顺序重复已交付能力，也不要把普通保存组合通过当作 Recovery 闭环通过。

## 基线与范围

整合起点 `bf8d580f3ebdd18d36fb945925ba69ab8e6d7068` 包含 NumericSpinner `fd8bace5c0f556e6510d5e71ecac51c441063bbc`、exp P1+W1 `7b2737f2819c5000d5f2494d47eeb9e8f9968078` 的 Gac 移植 `a83fcaa925cb008b7982c2eb2a144e8a88dbed2a`、调查合并 `f02592d5baefbfccd5c7baa33ecbaf6aab09bb3c`。历史调查固定在 `9a7c4b4`，不是源码快照。

唯一新产品能力为普通 ASS cubic drawing endpoint underline。沿用既有 bool；只有 syntax 与 option 同时开启才装饰 endpoint X/Y。投影接收显式策略，EditorWindow 局部刷新，Preferences 复用既有 typed transaction。未扩展共享 lexer、SDK、Import、NumericSpinner API、workspace layout 或原 15 色 Restore 语义。

## 验证结果

| 阶段 | 结果 | 限制 |
| --- | --- | --- |
| 整合 P0 | ASS/Lua settings 25 项实际发现并执行；完整 C++ 3012 项，2990 passed、22 skipped | 旧 exp/NumericSpinner 结果不替代本轮基线 |
| 独立重建/全量 | 新配置漏 Unicode 的首次编译失败保留；对齐 preset 后完整 C++ 3012 项，2972 passed、40 skipped，其中 18 个是可选 runtime 缺失 skip | Windows x64 RelWithDebInfo；缺失 runtime 未验收 |
| Direct/Editor/Preferences | expanded direct 28 gtests + 1 setup=29/29；host 1/1、Editor 129/129、专用 Preferences 6/6、通用 Preferences 14/14 通过并正常退出。7 个 tidy context exit 0，新增 modernize/performance 0，其他新增行诊断 55 条保留 | 早期红项和修正过程均保留 |
| Focused A | 3 阶段通过、2 个正常进程；35.529 秒 + 1 ms cleanup | 真实 Export→ASS Save/SaveAs→关闭→同 profile 重开→重建并重执行；pristine rebind metadata oracle `{}` / `{}`、Export 排除项目 metadata。副本/recovery 未覆盖 |
| 原 focused C / composition | 原 focused C 一次失败、原 composition 一次失败；完整失败材料留存于专题记录 | 后续授权尝试分列记录，不覆盖原预算与结果 |
| Supplemental-1 | C 失败于 `[switch]$Restore`/`$restore` PowerShell case-insensitive collision；composition 前置条件未满足，未运行 | 独立 300s + 20s cleanup deadline；失败保留于 `build-dir/c2` |
| Supplemental-2 C3 | 3 个精确阶段通过，2 个正常进程（PID 81256、21800）；42.001 秒 + 1 ms cleanup；7 个 Preferences 事务、rebind/UndoRedo/Save/restart/syntax false 检查通过 | 同一冻结二进制；原始画面由 root 核对；见 `build-dir/c3` |
| Supplemental-2 M2 | 5 个精确阶段通过，2 个正常进程（PID 101904、85496）；86.625 秒 + 2 ms cleanup | 同会话组合与独立 artifact review 均完成，无阻断；见 `build-dir/m2` |

三次早期 GUI（A、早期 C、早期 composition）执行于 SHA-256 前缀 `149516FF7F9D`；随后最终构建的冻结二进制为 `9331268225C6`，supplement-1 C、supplement-2 C3/M2 均使用该快照。C3/M2 同一源码快照 `27c326255` 且期间无源码改动。Supplemental-2 先做 40/40 离线 preflight，再按授权顺序执行 C3 和通过后 M2；没有重建、重跑 C++、build 或 tidy。

用户明确预算/历史记录见 [budget history](gacui-endpoint-underline.md#budget-history)：原 focused 两个预算槽位中 A 通过、C 失败，原 composition 一次失败保留；supplement-1 focused C 失败、条件 composition 0 次保留；supplement-2 C3/M2 各运行一次并通过。没有重置计数、自动重试或覆盖失败。更早的完整结果、freeze identity、每次场景 artifact 及独立 oracle 见[端点专题](gacui-endpoint-underline.md)。

实际 GUI 环境为 Windows x64 RelWithDebInfo / DPI 120（125%）。其他 DPI、平台及 18 项可选 runtime skip 均未覆盖。M2 的独立 artifact review 与主代理原图/字面值核验均完成：完整 ASS、配置、hotkeys、真实 Lua job/gate、重建表单与正常退出证据一致，未发现阻断。

## 当前结论与边界

A 的选定真实 Export/Save/restart路线通过，副本/recovery 未覆盖。C3 的本地 GUI 路线及其条件 M2 composition 已在冻结二进制、固定配置下执行通过；早期 C/composition 失败及 supplement-1 C 失败仍保留。独立 M2 artifact review 与主代理验收均完成；本有限批次在声明的 Windows/DPI/流程范围内完成，不扩展为无条件发布或其他平台通过。

整体 LUA-05、EDIT-13、PREF-04、其他 DPI/平台和 release gates 保持开放。Plugin Bridge 延后；marker、文本 DnD、swatch、karaoke、advanced visual、Lua Workspace/LuaLS 不扩项。完整证据与失败归因见[迁移台账](gacui-migration-ledger.md)及[端点专题](gacui-endpoint-underline.md)。
