# D · LUA-04 Plugin Bridge 的 wx 依赖最小拆分边界

## 0. 范围、版本与结论

- 固定本仓 baseline：`9a7c4b4179607b57f6ab3e0120765bf868c83339`。以下源码、行号和历史均对应此版本；未读取 NumericSpinner 的未提交实现作为证据。
- 本报告只新增于独立调查目录；没有修改产品源码、vendor、公共迁移台账或 Memory，没有构建、测试、GUI、native 诊断、插件加载、.NET 启动、网络请求、下载或依赖安装。所有验证建议均是**未来建议，非本轮结果**。
- **主结论：需要用户作出具体产品/兼容性决定。** 第一片应选择「仅 CoreCLR 普通 Automation 宏」「仅 Native C ABI 服务/Lua 消费者」或「包含 declarative UI 的完整 Bridge」之一；这不是同一个规模的工作。实际插件运行验收还受外部 Adapter/SDK/发行物的固定版本材料约束。
- **已存在，不应重做：** 底层 host-neutral native ABI、动态库/hostfxr 装载层和独立 console smoke 的结构已经存在；“抽一个不依赖 wx 的 native boundary”不能自动算新增 Gac 用户能力。
- **有限可实施入口：** 在明确上述切片后，共享层可把宏发布、字幕 snapshot/mutation 从 wx adapter 中拆到现有 `AutomationMacro`/`AutomationMacroContext` 契约；Gac 宿主沿现有 `AutomationSession` 接入。不能只删除 wx guard、补空 UI 服务或返回默认成功。

## 1. 既有知识与本批新增确认

| 层次 | 既有记录 | 本批新增确认 |
|---|---|---|
| 迁移状态 | `docs/gacui-migration-ledger.md:178,303`：LUA-04 Missing / Decision，build 需要 wx；Bridge 与已交付 Lua 宏/Export 分开 | 需要 wx 有三种不同原因：CMake 绑定 wx executable、宏/文档真实依赖 wx 宿主 API、declarative renderer 实际使用 wx 控件；三者不能用一个 guard 修改解决 |
| 宏共享基础 | `docs/gacui-automation-port.md:42-78,221-224`：Lua engine 已共享，Plugin Bridge 未迁移 | Bridge 的 `DotNetMacro` 仍是 `cmd::Command`，`DotNetAutomationScriptInstance` 仍只发布 wx command；Gac 的 feature registry 不是它当前的消费者 |
| 生命周期 | `.github/Memories/gacui-close-exit-lifecycle.md` 的 shutdown 章节、`.github/Memories/gacui-automation-boundaries.md:11-16`：worker 完成、UI 应答和 shutdown 各有边界 | Bridge 还有 invocation-token→借用 Context/progress、plugin handle→view、进程级 runtime、service-provider 和 package store 的独立寿命，必须与 Gac 文档/窗口寿命对接 |
| 底层 native | 旧专题未将其作为 Gac 支持证明 | 本仓 console smoke 直接使用五个无 wx coreclr 单元，证明已有第二个消费者；不存在“必须把整个 Bridge 都先搬到 Gac 才能验证 native ABI”的结构性要求 |

本报告没有把历史文档中任何通过记录记成本轮通过，也不推断这些旧通过覆盖 Gac Bridge。

## 2. 构建 guard、源码绑定、链接与运行时初始化

### 2.1 四层不能混淆

1. **配置门：** 根 `CMakeLists.txt:30-34`，`WITH_PLUGIN_BRIDGE` 默认 OFF；若 ON 且 `AEGISUB_BUILD_WX_HOST` OFF，直接 FATAL。`2396-2398` 才 include Bridge 模块。这是当前受支持组合限制，不是所有 coreclr 文件都含 wx 的证明。
2. **target 归属：** `cmake/AegisubPluginBridge.cmake:81-99` 把 14 个实现单元直接 `target_sources(Aegisub PRIVATE ...)`，并仅向 `Aegisub` 定义 `WITH_PLUGIN_BRIDGE=1`、添加 hosting-pack include。这没有把实现提供给 `AegisubGac`。`src/ui/gacui/CMakeLists.txt:260-264,401` 的 `AegisubGac` 沿自己的 host/video target 链接，不能因同一 configure 也生成 wx `Aegisub` 就继承它的 PRIVATE 源码或宏。
3. **库/发行输入：** Bridge 模块 `8-79` 按 RID 选择 hosting pack，从 `dotnet` 可执行文件位置查本地 headers/库；是 `find_program` 和文件检查，不是下载、restore 或托管项目构建。`97-100` 直接新增的链接只有 `${CMAKE_DL_LIBS}`；wx 来自 `Aegisub` 既有宿主 target，不是这条链接语句隐式要求 hostfxr 使用 wx。运行时还要 nethost/hostfxr/Adapter 发行物，不能把“没显式链接 nethost import lib”误读为不需要 nethost。
4. **启动和 teardown：** `src/gui_wx_runtime_host.cpp:107-134` 在 optional-facility hooks 中注册 `DotNetAutomationEngine`，指定 managed-plugin root，创建全局 script manager，并安排 `ShutdownManagedPluginRuntime`。`src/wx_automation_runtime.cpp:61-66` 把 `RegisterPluginLuaApi` 安装到 wx Lua runtime。两者不等于 CoreCLR 必然已启动。

实际 CoreCLR 延迟链：

```text
wx optional facilities → DotNetAutomationEngine 注册 / script discovery
  → DotNetAutomationScriptInstance::Reload → DotNetExtensionReference
  → DotNetAutomationRuntime::EnsureInitialized
  → app plugins/coreclr 的 nethost + runtimeconfig + Adapter assembly
  → Host(hostfxr) → AdapterBridge.Initialize → metadata / contribution
```

`src/coreclr/dotnet_automation_engine.cpp:998-1051` 是延迟初始化、显式 root / app-local / system runtime 选择；`src/coreclr/host.cpp:158-204` 的 Probe 按 runtimeconfig 解析框架但不请求 runtime delegate，`213-270` 才建立 runtime 并取 delegate。**本轮没有调用这些函数。**

Gac 当前 `src/ui/gacui/main.cpp:353-366` 明确关闭 legacy command / script-factory / export-filter optional 初始化；`workspace_window.cpp:433-435` 自行注册 Lua engine。没有在此链里注册 Bridge。Gac `RuntimeServices::InstallLuaModules` 虽有 callback 插槽（`automation_session.cpp:102-106`），当前 workspace settings `357-435` 没安装 Bridge 模块；这是既有可用接入点，不是 Bridge 已接入。

### 2.2 已有 native-only 消费者

`cmake/AegisubPluginBridge.cmake:140-159` 的 `aegisub-plugin-bridge-smoke` 只编 `adapter_bridge`、`bridge_error`、`host`、`native_library`、`managed_plugin_activation` 加 console main，链接 libaegisub 和系统 loader，不链接 wx renderer。其创建仍位于 Bridge 总 guard 内，且需显式提供完整预构建 runtime root（`102-124`）。因此：

- **源码事实：** native core 已可被非 GUI 程序直接消费；但构建入口仍被 wx 配置门包住。
- **推断/设计建议：** 可提成由 wx executable 和 console smoke 实际共享的有限 native library target，解决真实重复编译与 target 依赖归属；无需新建全能 Host framework。
- **不能声称：** 该 target 当前能在 wx-OFF configure 成功；本轮未 configure，且根 guard 明确禁止此组合。也不能称 console smoke 验证了 Gac 菜单、文档、Undo 或窗口寿命。

## 3. coreclr 的实际依赖图

| 子系统与源码证据 | 当前所有权/实际依赖 | host-neutral 程度与最小边界 |
|---|---|---|
| `bridge_abi.h:14-134` | plain C ABI，显式 size/version、UTF-8 buffer/length、handle/status/function table | 已 neutral；ABI version 1 是 native/managed 同发的 exact-match guard，不是公开包兼容版本。不要为迁移随意改 ABI |
| `native_library.cpp:29-69`；`host.cpp:158-305` | 平台动态装载、nethost、hostfxr/runtimeconfig，OS API 封装在 loader | 无 wx UI；可共享。neutral 不等于跨平台运行已验证 |
| `adapter_bridge.cpp:71-138,141-159,169-362` | C ABI 表校验、CoreCLR/Native C ABI 两种 adapter、buffer negotiation、错误、Unload/Shutdown | 无 wx 宿主；已有 wx 和 console 消费者。Native C ABI 初始化失败仍将库 detach 以维持进程级 resident（`133-137`），不能照普通 DLL 对称 unload 改写 |
| `bridge_error.cpp:10-105` / `.h:7-32` | versioned 错误 envelope 解析与 exception | neutral；日志/用户错误呈现是上层责任，不把 UI 文案下沉到 loader |
| `dotnet_query_state.cpp:5-29` / `.h:7-29` | 纯 snapshot predicate：subtitle、selection count、active、media/keyframe | 已 neutral；**采集 state** 的 `DotNetMacro::Validate` 仍从 wx Context/Core 取（engine `1593-1607`） |
| `declarative_ui_model.cpp:14-632` / `.h:8-179` | JSON form/tool view/control/table/patch/event/point request 模型 | 语义模型无 wx renderer，可保留，不等于 Gac Lua 参数表单能消费此协议 |
| `package_transaction.cpp:396-621` / `.h:26-64` | store、文件事务、恢复/rollback、plugin handle 归属及 rescan callback | store host-neutral，含明确平台文件操作；Gac 不能直接复用上层全局 script-manager callback |
| `managed_plugin_activation.cpp:21-653` | 插件版本选择/activation state/staging/rollback，文件系统所有权 | host-neutral native policy；其真实发行/管理 UX 不在 Gac Lua Manager 契约内 |
| `plugin_service_registry.cpp:1-81` / `.h` | contribution/operation provider 注册与 ownership | neutral 注册表；发现、注册时机、Lua 安装与 shutdown 仍由 runtime/host 负责 |
| `plugin_lua_api.cpp:325-386` | Lua table/JSON 转换及 `aegisub.plugin.invoke`，调用 runtime 服务入口 | facade 本身没有 wx control；但链接到仍混合 wx 的 engine，且 Gac 没安装此模块。不能从 facade include 不含 wx 推断可独立启用 |
| `package_transaction_host.cpp:239-251,339-371` | config paths/options、进程 store、package 服务、`config::global_scripts->ReloadAsync` 经 Main queue 投递 | 真实宿主耦合是全局 wx ScriptManager owner，不只是 include；需窄 rescan adapter/明确当前 Gac session 与 reload gate，不可返回空 callback 宣称包生效 |
| `dotnet_subtitle_bridge.cpp:206-366,436-532` | `agi::Context::GetCore`、SubsController revision/fileName、SelectionController、AssFile Commit/journal | JSON 数据结构/解析大部可复用，但 snapshot/mutation 入口仍宿主绑定。应按现有宏 context 拆“输入快照与输出 mutation”，保留严格校验和 global history owner |
| `dotnet_automation_engine.cpp:1552-1684,1686-1825` | `DotNetMacro : cmd::Command`，wxString，wx Context、`CreateAutomationLiveHost`；script 继承旧 `Script`；提交是 `cmd::reg/unreg` | 是**真实产品接入缺口**。`SetAutomationHost` 只有 host 指针注入；没有实现 Gac 的 `SetFeatureRegistry` 发布。不能只注册 engine 后指望 Gac 自动出现菜单 |
| `declarative_ui_host.cpp:135-606,651-868,879-986` | wx widget/grid/sizer/table/dialog/notebook、parent Context、floating windows、video point selector | 真正 wx renderer；须单独 Gac renderer + view/owner/event 寿命，不是普通 Lua 参数 Dialog 的一行复用 |

“已 neutral”依据是接口、实现依赖和真实 console/单元测试消费者，不是仅做字符串搜索。某文件无 wx include 也可能调用混合 runtime，故上表显式区分 facade/store 和 host adapter。

## 4. 文档、选择、Undo、调度、UI 与 shutdown 链

### 4.1 文档与历史

现有 wx Bridge：`DotNetMacro::operator()` → fresh live host/runner → `BuildDotNetMacroContextJson(context, token, scope)` → 托管 contribution → `ParseDotNetMacroResultJson` → 校验 `readWrite` 授权 → `ApplyDotNetMacroMutation(context, host, batch)`（engine `1610-1653`）。

- snapshot 的 `documentToken` 来自 `SubsController::GetDocumentRevision()`；selection scope 收集稳定 event IDs 和 referenced extradata（subtitle bridge `222-265`），不是 Gac viewer 的 native caret index。
- result parser 要求非空 undoDescription、typed patch fields；apply 在修改前检查 revision、重复/未知 ID、time/margin/style、selection/active 成员关系（`369-496`）。校验后才写 AssFile，记录 optional mutation journal、`AssFile::Commit`，最后发布 selection（`499-532`）。
- Gac 已有 `AutomationMacroContext` 提供 AssFile、AutomationSelection、AutomationHost、generation、`is_current`（`src/automation/automation_features.h:21-60`）；不需要把 wx Context 伪装出来。
- Gac `AutomationSession::Attach` 将 host 与 `AutomationFeatureRegistry` 同时注入（`automation_session.cpp:434-437`）；`RunMacro` 经 `SubtitleDocument::RunAutomation` 包住真实宏，并只在 Completed 时发布 selection（`668-693`）。`subtitle_document_automation.cpp:13-73` 将 AssFile Commit 接到全局 SubtitleHistory、revision、content/selection notifications。

**最小 owning 层：** 共享 snapshot/result/mutation policy 接受现有 macro context 与 owned input，wx adapter 负责 Context 转换；Gac adapter 沿 session 的 staging/current 检查/全局历史发布。`expectedDocumentToken` 的数值来源必须是每次 invocation 的同一文档版本域，不能把 wx revision、Gac general revision、AssFile ID、selection revision 混为一个整数。删除 stale 检查或只比较裸指针都不是合法移植。

### 4.2 线程和借用寿命

- invocation registry 是 mutex 保护的 token→借用 `AutomationProgress*`/`agi::Context*`；`ScopedCSharpInvocationServices` 在 runner 调用期间注册并在析构撤销（engine `714-747`）。host-service callback 用 token 找 Context，未知 token 返回 InvalidHandle（`797-836`）。这不是可跨窗口关闭无限保存的 owner。
- runtime 有 process-static shared instance、extension execution mutex、plugin handle 和引用计数（`902-998,1169-1401`）；renderer 事件又经 `Background().Async` 调回插件（declarative host `56-73`）。
- UI service 进入 `agi::ui::MainInvoke`，在 UI 线程创建/patch/关闭真实 wx view（`899-977`）；线程中立 queue API 不代表内部 lambda 中的 Context/window 已中立。
- Gac 的 `Bindings::OnUi`、weak lifetime、owned runner/services 已存在（`automation_session.cpp:46-77,177-206`；workspace `357-395,634-674`）。可替代进度、文件、通知、主队列 adapter，但不能替代 plugin-wide view registry 或 SDK protocol renderer。

### 4.3 菜单、对话框与错误

- 旧 Bridge macro 注册到 wx global command registry（engine `1706-1720,1766-1780`）；Gac 使用 `AutomationFeatureRegistry::ActivateMacro`（session `354-375`）并由真实 snapshot 刷新菜单（`632-665`）。这是两条发布链，不是 display string 改类型即可。
- `openForm/openToolView/patchToolView/closeToolView/beginPointSelection` 五个 service 分派见 declarative host `48-54,879-986`。form 缺 owner 抛错；ToolView 缺 active wx UI 返回 `unavailable`；docked 请求当前 wx renderer 也明确降为 floating 并记日志（`889-922`），不该擅自把 docking 当现成跨平台承诺。
- Gac 的 Lua `AutomationDialog` 支持参数表单不等于 Bridge 的 table、tabs、modeless revisions、event stream、video point 语义。已有基础 widgets 和文件/通知/runner 足以支持有限宏宿主；完整 UI 没有被本批证明存在通用 consumer。
- native `BridgeException` 保留 status/raw/error envelope；macro cancellation 与 failure 分开传播，错误日志后 rethrow（engine `1655-1681`）。Gac 可沿既有 notification sink/report 路径呈现（session `438-454`），不能将 unsupported host service、无 owner 或失效文档转成功。

### 4.4 关闭与卸载

- wx optional facilities 安排显式 runtime shutdown（`gui_wx_runtime_host.cpp:132-134`）。`DotNetAutomationRuntime::Shutdown` 先终止 package host/清服务，锁定 native entries，关闭 plugin views、abort package transaction、Unload，再 shutdown native/managed adapter（engine `1107-1165`）；析构也调用该函数。
- 单个 CoreCLR extension retirement 同样先关闭 declarative views/事务后 Unload；Native C ABI retirement 则关闭 views但保留 runtime/handle，不能把两种卸载策略混同（`1202-1231`）。`ToolViewDialog` destructor/CloseFromHost 撤销 video point selection并退 registry（declarative host `784-836`）。
- Gac session 的析构仅撤 lifetime/销毁脚本 collection（session `379-404,505-507`），不是已存在的 Bridge 进程 shutdown adapter。未来顺序须明确：阻止新 invocation → 取消/完成并 join 现有 worker → 退役 views/断开 callbacks → 卸载 plugin/service registrations → shutdown adapter/runtime → UI queue close。需区分跨 workspace 的进程插件与每文档 invocation，不能随一个窗口销毁整个静态 runtime。
- 以上为当前代码与未来约束；本轮没有证明某 teardown race 存在或已修复，不应将它另报成已复现 bug。

## 5. 外部责任边界与材料不足

本轮没有读取外部 `AegisubBridge` 工作树、没有启动任何 runtime，也未从网络获取材料。仅据本仓契约能确定：

- `cmake/AegisubPluginBridge.cmake:1-6,102-124` 明确外仓拥有 managed SDK、Adapter、DependencyControl 和包装；本仓仅 native host 与显式预构建 runtime smoke。历史提交描述不替代现在的发行材料。
- `AdapterBridge` 约定 assembly/type/Initialize entry（`adapter_bridge.cpp:77-96`）及 `bridge_abi.h:14-16,61-134` 的精确版本/size/function-table；本仓有 native contract，**没有因此获得对应托管实现/打包版本已匹配的证明**。
- 本仓拥有 manifest discovery、native host callback、文档/selection/history adapter、菜单/UI renderer、错误呈现与 shutdown；外仓拥有托管 contribution 实现、managed loader policy、SDK/ABI 镜像和发行物；hostfxr/nethost 是外部 .NET hosting runtime，native loader 只是消费者。
- 未知且不能靠当前本仓源码消除：外仓固定 commit、ABI 镜像是否匹配、受支持 .NET runtime/framework/RID、CoreCLR 插件依赖隔离/卸载实际保证、NativeAOT library 的 process-lifetime要求与兼容矩阵、真实目标插件到底要求哪些 UI/services、外部包管理/版本回滚的用户契约。
- 未来必须提供固定外仓 commit 和匹配的预构建 artifacts/最小代表插件，才能承诺真实插件运行验收；只读本地外仓也应先固定 commit/dirty，不能读正在变化的文件拼接证据。不能以“本机有同名仓库/ DLL”默认为版本相符。

## 6. 具体产品选择与最小交付切片

以下是互斥的**首批目标**，可在后续扩展，但不能同时叫作一个最小任务。

| 首批方案 | 用户得到什么 | 明确排除/风险 | 前置决定 |
|---|---|---|---|
| A · 仅 CoreCLR 普通 Automation 宏（建议若确需 Bridge 宏） | 现有 Gac Automation 菜单发现指定 C# macro；query-state、snapshot、read/write、progress/cancel、status 和全局 Undo/selection | 不包含 Native C ABI/DependencyControl、package mutation、declarative UI/tool view/point selection、Lua service facade；真实插件可能依赖排除服务，必须明确报 unsupported/NotFound，不能默认成功。需要完整最小代表插件证明此切片有实际消费者 | 指定插件及其 manifest/services；是否接受限定子集且 UI/service 调用失败；提供固定 Adapter/SDK 发行材料 |
| B · 仅 Native C ABI service provider + 既有 Lua 宏消费 | Gac Lua 脚本可调用 `aegisub.plugin.invoke` 的一个真实服务 | 不是“.NET 宏支持”；插件加载/服务注册、Lua模块、reload gate/退出都要接；若选择 DependencyControl，还涉及文件/网络/安装策略，不得暗含授权 | 指定一个无 UI、无包安装副作用的 service consumer；是否允许 Native C ABI 进程驻留；是否排除 package manager |
| C · 兼容完整 Bridge（含 UI） | 托管/Native C ABI contributions 与 form/modeless views、事件、point selection 等 | 需要单独 Gac Bridge renderer、view registry/owner/lifetime、revisioned patch/table/tab/event、视频交互契约；不是 Lua 参数对话框微调。Docked 是否降级为 floating 要单独决定 | 确认必须支持的协议/控件/placements、视频交互与关闭契约；外部版本/插件清单 |

**不建议作为下一项用户功能：** 只提 native library target。它是有两个消费者的有限构建整理，有验证价值，但没有新增 Gac 用户能力；若不同时服务方案 A/B 的明确依赖，不应为“架构整洁”单独扩成 host framework。

### 6.1 方案 A 的有限 ownership（仅在用户选择后）

1. 共享 coreclr owner：`src/coreclr/dotnet_automation_engine.*` 中中立 engine/macro/manifest/runtime 与 wx command wrapper 的分离；`dotnet_subtitle_bridge.*` 把 codec/policy 与 wx snapshot/apply adapter 分离。使用现有 `AutomationMacro`/`AutomationHost`/feature registry，不重新设计全能 framework。
2. wx owner：保留 `cmd::Command` adapter、`CreateAutomationLiveHost`、Context/selection/revision采集、错误/runner adapter及旧产品行为；`src/gui_wx_runtime_host.cpp`/`src/wx_automation_runtime.cpp` 的支持组合不被删除来伪造 Gac 支持。
3. Gac owner：`src/ui/gacui/automation_session.*`、`workspace_window.cpp`、按必要范围 `main.cpp`，注入中立 Engine/feature、fresh macro context、进程 vs session 生命周期、支持集合；`SubtitleDocument::RunAutomation` 保持唯一全局历史拥有层。需要新窄接口的仅是 Bridge invocation/services 的 owner和明确能力路由，不是另造文档/Undo 引擎。
4. Build owner：根 `CMakeLists.txt`、`cmake/AegisubPluginBridge.cmake`、`CMakeLists.test.txt`、必要 Gac CMake wiring；先形成真正可供两宿主链接的实现边界，再谈调整 guard。CoreCLR-only 不等于必须全局启用所有 Native/package/UI 模块。

**exp-first：** 这不是本批发现的已定位共享 bug。已有共享中立化/codec 行为变更宜先在 exp 完成并保留 wx 契约，再由 Gac 宿主接入；Gac 自有 adapter/菜单/lifetime 在 Gac owning 层，不把整批 Gac 功能倒灌 exp。若未来复现了共同 bug，才按共享 bug 的 exp-first 修复规则先定位引入提交再修复。

## 7. 未来独立 oracle、直接测试和有限 GUI 矩阵

以下全部**未执行**；只有获得后续实施/运行授权才可开展。

| 层 | 独立 oracle 与最小场景 | 失败必须可见 |
|---|---|---|
| 纯模型 | 复用 `tests/tests/plugin_bridge_error.cpp`、`csharp_declarative_ui.cpp`、`csharp_query_state.cpp`、`package_transaction.cpp`、`plugin_service_registry.cpp`、`managed_plugin_activation.cpp`；当前由 `CMakeLists.test.txt:527-541` 有条件纳入。先确认实际 target/config，不以默认测试成功证明 Bridge 项被运行 | malformed/version/duplicate/stale/ownership/recovery failure 的完整结果；本轮只读这些测试源码，未运行 |
| 新宿主无 runtime 测试 | 手写独立 JSON literal：非 ASCII/emoji/ASS 字符、完整/selection snapshot、document token、event ID；手写 mutation 前后完整 AssFile/selection/active/bookmark/history expectations，不让待测 serializer 生成 expected | 重复/未知 IDs、非法 time/margin/style、stale token、只读宏返回 mutation、失效 invocation handle 均不发布；取消/异常 history/selection 不变 |
| native ABI边界 | 本仓已有 `tests/plugin-bridge-smoke/nativeaot_fixture.cpp` 的 missing-export/incompatible-table 负例；ABI size/version/null entry/buffer-too-small/error-envelope 与 unload/shutdown 收据 | 错误不得被转换为默认成功；fake native fixture 不是实际外部 Adapter 验收 |
| 固定真实 runtime | 用固定外仓 commit + 匹配 Adapter/runtimeconfig/nethost/代表插件，分别 Cold init、macro metadata、贡献调用、cancel/error、unload/reload、shutdown；CoreCLR与Native C ABI仅运行获选切片 | 外仓材料不匹配先失败，不自动下载/安装/切换runtime；当前 console smoke不是 Gac host 验收 |
| Gac有限 GUI | 选择 A 时建议先最多 2 次 focused + 1 次组合；每次不可重置总截止时间。真实菜单/query-state→有多选/不同正文的多行 mutation→精确 Undo/Redo/selection→取消/失败无变化→同 profile 正常关闭/重启；核对当前文档/source/generation、worker完成和owner寿命 | 不以 queued/Busy清空或旧状态文件证明完成；如调用未支持 UI service，要看到明确失败且无字幕变更。预算及平台/DPI先获授权，不承诺本轮通过 |
| wx回归/平台 | 共享边界修改后构建 wx受影响 target、直接 tests、完整C++；代表宏菜单、selection/snapshot/write/Undo、UI缺口不改变旧宿主行为；再运行 Gac组合 | 只构建 Windows 不证明Linux/macOS loader/behavior；按实际覆盖报告，不把未覆盖记通过 |

仅库target整理的验收应停在链接图/现有消费者/负例，不制造GUI通过记录。完整Bridge的modeless ToolView/patch/event/point-selection验收不能混到方案A中冒充已覆盖。

## 8. 历史归因与停止边界

- `4140833bb5acf9535f5083180ac1d47b11f6f2b2`：`bridge: add experimental CoreCLR plugin bridge`，是 `adapter_bridge.cpp` 跟踪历史中的初始实现。
- `26c3a39dd70256779ac9a6c11d85603063c57faa`：`bridge: wire build deployment and smoke tests`，引入 optional Bridge build/旧 host 集成；本轮只读历史，未把该提交描述当当前测试结果。
- `6fe4ea06c404e22682ea45d2a1ca8b2288787ea7`：`gacui: Add an experimental native host`，`git blame` 明确 wx-host guard 来自此提交。它在引入另一宿主时加支持门，**不是证据表明此前有 Gac Bridge 而被回归破坏**。
- `f5b40fafbbe9702c576aba8f6d6ba4a8322c428c`：`automation: Share Lua execution and script lifecycle across hosts`，历史正文限定 Lua 中立化；对 coreclr 两处文件只是接口随迁。当前 Bridge 仍保留上述 command/Context/renderer 真实依赖，不能从该标题推导全部引擎已中立。

本批未定位运行 bug，因而没有“根因已修复/回归已关闭”的结论。有限证据支持的是“Gac Bridge 未接入且入口明确”，不是“stock SDK 不支持 Bridge”或“只差一个编译开关”。纯宏宿主目前没有被本批识别出的必要 Gac SDK 修改；完整 Bridge renderer/point contract 是应用宿主和产品范围问题，当前不足以宣称 SDK 能完整满足。

## 9. 冲突文件、串行顺序与实施 prompt 状态

- 与当前 NumericSpinner 的直接源码 ownership原则上不同；**可能交会的合入热点**是 `src/ui/gacui/workspace_window.cpp`、`editor_window.cpp` 的 readiness/owner、`src/ui/gacui/CMakeLists.txt` 和 smoke场景。Bridge首片不应修改 `numeric_spinner.*` 或 NumericSpinner fixtures。本轮没有触碰这些源码。
- 共享 engine/codec/build 拆分与其他 Automation工作会冲突：`src/coreclr/*`、`src/automation/automation_features.*`、`src/auto4_base.*`、`gui_wx_runtime_host.cpp`、`wx_automation_runtime.cpp`、`automation_session.*`。必须按固定共享提交先串行整合，再接 Gac；不能同时在同一 source runtime 验证不同版本。
- Native core build-library整理可以在独立 worktree 做，但应待产品片目标明确后才立项；与ASS settings serializer无直接文件耦合，未来可分别 worktree，最终 CMake/test/实际组合验收串行。
- 用户须决定：首批 A/B/C；实际目标插件及支持服务子集；unsupported服务是明确拒绝而非降级成功（建议保持严格）；固定外仓版本/预构建发行材料；未来 GUI/native预算。Package安装/网络权限不因选择Bridge自动获得。

**本报告不提供承诺产品支持的可复制实施 prompt。** 当前尚未选定首批贡献类型/代表消费者，也没有对应固定外部材料；此时提供“完成Plugin Bridge迁移并验收”的prompt会掩盖停止边界。用户选择A/B/C并提供相符材料后，以上ownership、oracle和矩阵足以生成有界实施任务；在此之前应停在产品/外部版本决策，不继续移植、删guard或补stub。
