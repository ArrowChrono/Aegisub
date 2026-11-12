# 共享编辑器：证据保全与 worktree 清理

## 当前状态（2026-10-22）

已从 Git worktree 登记及磁盘移除本聊天的三个已完成工作树：`native-editor-phase0`、`shared-editor-integration` 与 `ass-editor-semantics`。最后一个已确认完成应用 managed archive；前两个仍按下文的本地恢复引用与证据恢复。保留原分支，不清理其他工作树或 prunable 登记；主工作区的未提交内容不参与清理。此次清理没有构建、测试执行、native 启动或新增预算，也没有产品提交。

证据的持久保全根现在位于**当前主工作区**的：

`build-dir/artifacts/shared-editor/worktree-closeout/`

这仍是显式 ignored artifacts，不随源码提交分发，不是异机备份；后续清理主工作区 build-dir 前必须先搬走该目录。旧文档和 runner 的原始相对路径／内容不原地重写，也不重新运行历史审计脚本；按下表的 owner 映射找原证据。

## 原 owner → 新根

| 原 owner／来源 | 保全布局（保全根之下） | 保留内容 |
| --- | --- | --- |
| `scratch/native-editor-phase0`，原 HEAD `b56552069c` | `native-editor-phase0/<原仓库相对路径>` | 完整迁移 build-dir、build-product、build-tidy、build-tidy-product；原 artifacts 及其失败、预算锁、离线反例、CDB/UIA/IME 历史日志均保留；另保留两个 ignored causal-client manifest 与 build/git_version.h |
| `agent/shared-editor-integration`，HEAD `7052bef9c` | `shared-editor-integration/<原仓库相对路径>` | 完整迁移 build-dir、build-tidy 与 ignored build/git_version.h；首轮 integration、fixture followup、final-integration-review、原接受源码／EXE／PDB、精确历史 runner 和主工作区保护记录均保留 |
| `agent/ass-editor-semantics`，HEAD `37136c4b7`，已合入 `ffc47bcf2` | `ass-editor-semantics/<原仓库相对路径>` | 完整迁移 build-dir 的既有 junction 入口、build-tidy 与 ignored build/git_version.h；输入／配色各轮构建、静态分析、完整 suite、配置进程、旧失败、预算及此前缓存清理收据均保留；独立 backing 未删除 |

例如原整合文档的 `build-dir/artifacts/shared-editor/integration-fixture-followup/integration-summary.json`，现在查找：

`build-dir/artifacts/shared-editor/worktree-closeout/shared-editor-integration/build-dir/artifacts/shared-editor/integration-fixture-followup/integration-summary.json`

旧实验的 `phase1-active-editor-*`、更早 phase0 等也按同一规则在 native-editor-phase0 根查找，不能把两个 owner 下相同的 build-dir 相对路径混为一份结果。

## 源码恢复与清理方法

- 原实验的 **60 个 changed/untracked 普通文件**（包括未提交设计、阶段计划、probe、runner）已用独立临时 index 保存到仅用于恢复的 Git 快照；原 branch／真实 index 均未改变。引用：`refs/archive/shared-editor-closeout/native-editor-phase0`，commit `9d2d53ce8ce91fc60a6b50fa049b8b32d5e58a9c`，父提交为原 b565。三个原 submodule gitlink 已逐项对照 HEAD 保留，不把清理时已移走的 checkout 记为源码删除。
- 同一 owner 的 `source-changes.zip` 另存上述 60 个文件的**原始字节**，避免 Git EOL 正规化损失原 probe／脚本序列化；ZIP entry 使用仓库相对路径。两个 ignored manifest 在各自原相对目录单独保留。若需要精确回放旧源码，恢复 Git 快照后叠加 raw ZIP 与这些额外文件；只看旧 branch HEAD 不包含实验的 dirty 功能。
- 整合源码本来已 clean 且已合入；`agent/shared-editor-integration` 与 `refs/archive/shared-editor-closeout/shared-editor-integration` 都保留 `7052bef9cba1fe0f8915ad6496c9bc445939794a`。最终主工作区 HEAD 未移动。先前的保护 stash 不删除，OID 仍在原 final-integration-review 中。
- 应用 managed archive 请求两次均只返回 queued，未观察到完成的应用恢复快照；不宣称已能用应用 restore_worktree 恢复。完成源码／raw 文件保全后，以 Git 的 worktree remove 移除了两个明确目标；恢复以以上 Git ref 和 artifacts 为准。若应用仍显示旧附件，那不是工作树仍存在的证明。
- 清理前，三个已初始化子模块 checkout 已确认 clean（含 ignored）且 pin 与主工作区一致；先临时移出，避免归档的 initialized/embedded-repository 限制。主工作区的 GacUI／LuaSocket object store 独立；只发现将一并退休的整合 checkout 引用原实验 object store。清理后再次确认主工作区 pin／对象可读，不改共享 Git 配置或 GacUI 源。临时 clean clone 副本最后删除；恢复时按 gitlink 正常初始化子模块。
- 已先用同卷 rename 整体保全 ignored build 根，再删除其中**原 artifacts 之外**的可再生 `.obj/.pch/.lib/.ilk/.iobj/.ipdb/.idb` 和编译器 `vc[0-9]+.pdb` 缓存，合计 1331 文件、约 12.55 GiB。原 artifacts 子树、tests-runtime 临时权限场景及 reparse-point 目录不进入缓存删除；EXE／普通 PDB、generated sources、CMake 配置／compile DB、日志和预算锁不按缓存删除。旧 build cache 只用于记录配置，不保证搬移后可以原位增量构建；复现须另建有效构建目录，禁止误跑旧预算 runner。

源码快照准备时曾把已退休的 submodule 目录纳入文件候选；已在移除工作树**之前**重建快照、保留全部 gitlink 并验证。原始 ZIP 第一次因此未完成，其 `source-changes-incomplete.zip` 留作失败记录；只有 `source-changes.zip` 是完整 60-entry 原始源码保全，不得混用。

## 本次核对与不变项

每个 owner 的 `preservation.json` 记录原 HEAD／branch／source status、保全根、恢复 ref、移除结果。共对 **6 个关键结果／二进制**做迁移前后 SHA-256 核对并一致，不做全量指纹扫描；目录搬移本身不改变内部字节。缓存删除策略／数量见根下 `cache-cleanup.json`；最终操作结论见 `cleanup-summary.json`。

下列判定均不因清理改变：

- 整合首轮 **5/1/6 + 独立 1/1 已耗尽**；fixture followup **12/0/0 + 独立 1/1 已耗尽**；旧失败的具体 conjunct／动态根因仍未知。
- 原实验 **11/0/0**、**6/1/4**、**5/1/5** 及各自预算、所有更早失败与离线预算仍为原判定，不解锁、不覆盖。
- 历史接受候选／runtime profile 与最终合入树、当前 dirty 组合分开；最终构建／静态结果不是新增 GUI 组合通过；全配置 clang-tidy 两个大 TU timeout 的未完成状态仍保留。
- Linux/macOS、真实 IME／系统 clipboard、完整 ASS editor，以及最终 recovery/drop/dirty input 组合等未覆盖项不升级为已验收。不扩 Lua Workspace、LSP、Debug，不重开 UIA。

后续功能优先级以[ASS 工作流差距与最小计划](gacui-ass-editor-gap-plan.md)为准，不按旧实验批次继续追加同类验证。

## ASS 输入／配色 worktree 归档（2026-10-22）

用户在正式合并后授权清理。清理前确认 agent/ass-editor-semantics 工作树 clean、两份原子提交已包含在主分支 agent/edit08-frame-splitting 的 ffc47bcf2 中，且无相关运行进程。应用附件已实际变为 archived_worktree，checkout 与 Git worktree 登记均已消失；这次不只是 queued 请求。原分支以及额外恢复引用 refs/archive/shared-editor-closeout/ass-editor-semantics 均保留37136c4b7。

保全根下的 ass-editor-semantics/build-dir 仍是原有独立 backing 的 junction，只将入口同卷迁到保全目录，未复制、删除或改写 backing 数据。build-tidy 与 build/git_version.h 同样完整迁入。迁移前后仅核对3个关键结果／二进制指纹，全部一致；不做全量指纹扫描。该目录用于保存历史证据，不保证移动后的旧 CMake cache 可以原位增量构建；复现须新建构建目录，不重跑耗尽预算的旧 runner。

两个已初始化且含 ignored 在内均 clean 的子模块 checkout 先临时移出以满足 managed archive 限制，归档确认后删除临时副本。其对象库仅单向借用主工作区；主工作区的 GacUI／LuaSocket pin、对象可读性与 clean 状态已核对，不改共享 Git 配置。恢复源码后按 gitlink 正常初始化子模块，ignored 证据另按本 owner map 查找。

清理收据为 ass-editor-semantics/preservation.json。此次没有删除其他线程的活 worktree，也没有全局 prune 缺失目录的登记；原51项受限上下文失败、构建Partial、所有旧GUI失败与预算，以及后续普通上下文通过结果均保持各自原判定。主工作区当前合并证据仍在 build-dir/artifacts/shared-editor/merge-ec4-37136，未参与搬迁。
