# A — LUA-05：Export 参数的 ASS 磁盘往返边界

## 0. 身份、证据等级与结论

- 固定源码基线：`9a7c4b4179607b57f6ab3e0120765bf868c83339`。所有当前源码行号均属于此 commit；历史提交另行标识。调查在独立 worktree 进行，只新增本报告。
- 本轮执行：静态源码、已有文档与本地 Git 历史读取。构建、测试、GUI、native/CDB、网络、依赖安装均为 **0**。以下“不会输出”“恢复不到”是源码推导，不是本轮运行复现。
- **决策分类：共享缺口明确，可以进入有限实施；实施前须明确选择下面的兼容/持久化政策。** 不是 Gac 独有问题，也不是功能从未存在：已定位 2014 年 metadata 重构引入的共享回归。
- 最小边界不是“往 writer 加一个循环”：还包括 parser 的分隔空格截取错误；若承诺任意文本参数值，还必须覆盖既有 reader 裁剪行尾空白与序列化器不转义普通空格的组合。
- 后续共享修复必须 **exp-first**。本轮未修改 serializer、parser、产品代码或格式字段，也未关闭 LUA-05。

## 1. 既有材料与本批新增知识

已知：`docs/gacui-automation-port.md:207–220` 明确浮点精度的实际验收止于同一 AssFile，writer 不输出 `automation_settings`；`tests/gui-automation/automation-neutral-native.md:71–75` 明确重建真实 Export 对话框不等于保存/重开 ASS。`docs/gacui-migration-ledger.md:179` 将 LUA-05 记录为 unestablished persistence，并没有认定 wx 同样失败。`.github/Memories/gacui-recovery-boundaries.md` 说明恢复 picker、实际副本路径与 crash-format fixture 的证据边界。

本批新增：

1. 对照 wx/Gac 的真正 Save、Save As、定时副本、每次修改保存、Export 和恢复入口，区分共享 writer、不同 options 与不经过 serializer 的原始备份。
2. 确认 literal `Automation Settings Filter: ...` 被 parser 存成键 **` Filter`**，而 LoadSettings 查 **`Filter`**；writer-only 修复不构成往返。
3. 以父子 commit 的数据流定位 `9c7119fdc29cf2bb306e8684d280cfe7ee78bd96`：旧 Script Info 持久化改成 map，但 writer 漏 map，parser 又少去掉一个分隔空格。不是 2026 Gac 接入才引入。
4. 明确 macro `dialog.display` 没有自动的同名持久化契约；这里的 SaveSettings/LoadSettings 属于 Export filter。
5. 给出独立 literal 文件/typed-value oracle，避免 writer 与 parser 共同犯错仍“往返相等”；指出当前已有 round-trip 测试没有断言磁盘读回 map。
6. 确认尾空格风险及保存触发边界：设置更新不自动产生文档 history/dirty，不能假定定时保存必然会为 settings-only 更新启动。

## 2. 从 Lua 控件到 map：两层编码，不是一个通用设置系统

### 2.1 Export 与 macro 的分界

`src/automation/automation_features.h:48–75`：AutomationMacro 没有 SaveSettings/LoadSettings；AutomationExportFilter 提供它们。`src/auto4_lua_progresssink.cpp:356–368` 的 `LuaProgressSink::LuaDisplayDialog` 创建局部 `LuaDialog(L,true)`，交给 host 展示，然后 `LuaReadBack` 返回 Lua，不调用 filter 的设置 API。脚本可以自行存储自己的数据，但本轮不能据此承诺宏参数自动存入 `automation_settings`。

Export 链：`src/auto4_lua.cpp:1991–2023` 的 `LuaExportFilter::GenerateConfigDialog` 调用 Lua config 函数，传入的是空 stored-options table（2011 行的 TODO），然后建立 `LuaDialog(L,false)`；host 随后调用 LoadSettings，将字符串恢复进已构造的 dialog。运行时 `ProcessSubs` 从保留的 `config_dialog->LuaReadBack` 取参数（1953–1971），不是重新从 map 或磁盘取参数。因此“Lua config 回调收到历史 options table”不是当前已存在能力，也不是修磁盘往返必须顺带实现的任务。

### 2.2 Key/value 生成、精度与类型

- `src/automation/automation_features.cpp:8–20`：key = `inline_string_encode(Name())`；value = `dialog.Serialise()`。LoadSettings 使用 `map[SettingsIdentifier()]`，缺键会插入空字符串；非空才 Unserialise。空值等于不覆盖 dialog 的默认控件值，不是删除键的显式协议。
- `src/ass_file.h:77–87`：外层是 `std::map<std::string,std::string>`；没有类型 tag、script path、schema version 或独立 filter ID。Name 是持久化身份的一部分，重命名可能无法找回旧 key；两个过滤器若实际给出相同 Name，会命中同一 settings key。这是本层表达能力，不在本轮另造标识方案。
- `src/string_codec.cpp:43–72`：inline 编码将控制字节、`#`、`,`、`:`、`|` 变成 `#XX`；普通空格不编码。解码认识合法十六进制字节，非法 `#` 序列按原字符保留。代码的 `char <= 0x1F` 对高位 UTF-8 字节的表现还依赖 char signedness：不能把某个平台的 UTF-8 原样/逐字节转义形式当成跨平台唯一 canonical 字节；解码后的值须另用独立 UTF-8 literal 核对。
- `src/auto4_lua_dialog.cpp:276–295`：按 dialog `controls` 顺序输出，不按控件名排序；label 跳过；每项为 `encoded-name:value`，以 `|` 分隔。Unserialise 按 `|` 拆，取第一个 `:`，名字 decode，然后对所有同名控件赋值。未知 name、无冒号 token 不影响已知控件；重复 name token 后者覆盖前者；同名多个控件都会被更新。
- 同文件 `160–204`：edit/dropdown 值 inline 编码；color 先 `GetHexFormatted(alpha)` 再 inline 编码；checkbox 为 `1/0`；integer `to_string`，恢复为 `atoi`；double 用 `to_chars`，恢复先 whitespace/可选 `+` 处理后的 `from_chars`，失败回落旧 `atof`。checkbox 只有字符串 `0` 是 false；integer/float 的宽松旧格式不能在磁盘修复中顺手变成严格校验。color 的 `#RRGGBB[AA]` 来源为 `libaegisub/common/color.cpp:43–46`。

当前已有精度材料见 `tests/gui-automation/automation-neutral-runtime-e2e.cpp:998–1098`；它们不是本轮运行结果，也不能替代磁盘 oracle。

### 2.3 内存复用与跨磁盘重开是不同边界

`src/ass_file.cpp:114–144` 复制/赋值保留 Properties，因此复制、Export 配置 clone、runtime reload 本身可以保留 map。Gac `SubtitleDocument::SetAutomationSettings` 只是给当前 file map 赋值（`src/ui/gacui/subtitle_document_automation.cpp:86–94`），没有新增 history、revision 或 dirty；Load 则新建 AssFile，读磁盘并替换原 file（`subtitle_document.cpp:320–348,368–385`），不会把旧 map 偷带到新文档。

wx：`AssExporter::DrawSettings` → `WxExportFilter::GetConfigDialogWindow` → GenerateConfigDialog → LoadSettings（`src/ass_exporter.cpp:50–66`；`src/wx_automation_runtime.cpp:142–149`）。OnProcess 确认文件后 `AssExporter::Export` 调 `filter->LoadSettings`；wx adapter 此名称方法实际做 `filter.SaveSettings(*live_ass,*dialog)`，然后 ProcessSubs 处理复制的 AssFile（`src/dialog_export.cpp:189–209`；`src/ass_exporter.cpp:83–98`；`src/wx_automation_runtime.cpp:151–156`）。这与 Gac 的成功后接受策略不完全相同：wx 设置写入 live map 在 filter/输出成功前就已发生，不能把 Gac 的取消/失败保护泛化给 wx。

Gac：`EditorWindow::OpenExport` 从 document 取设置、配置 clone，persist callback 回写 document map（`src/ui/gacui/editor_window.cpp:4304`）；`ExportDialog::CreateScriptConfiguration` 用 clone LoadSettings（`export_dialog.cpp:300–327`）；`ReadScriptConfiguration` 将表单 ReadBack、SaveSettings 到 clone，再复制 map 到 settings（349–362）。输出 snapshot 使用选定 map 和 filter 的保留 model（`subtitle_export.cpp:110–145`）。仅 worker 无 error、无 cancelled 时更新 `accepted_automation_settings` 并 persist（`export_dialog.cpp:461–473`）；其他偏好保存路径只带 accepted map（255–258），不是未成功配置。这个“persist”是回写内存 document，不是写 ASS。

## 3. 保存路线与输出契约矩阵

共同底层：`src/ass_io_core.cpp:206–217` 只有 `options.write_project_garbage` 为 true 才调用 `Writer::Write(ProjectProperties)`；其完整函数 `109–132` 没有读取 `automation_settings`。它输出已列出的项目字段，`write_ui_state` 只控制四个 view-state 字段，不控制整个 Properties。没有在此函数之后补写 map 的通道。

| 路线 | 实际调用链与参数 | 应保留/应排除什么；本批源码结论 |
|---|---|---|
| wx Save/Save As → ASS | `command/subtitle.cpp:420,440` → `SubsController::Save` (`subs_controller.cpp:321–365`) → format `WriteFile` → `AssSubtitleFormat::WriteFile` (`subtitle_format_ass.cpp:45–53`) → core writer | project=true, extradata=true, ui=`App/Save UI State`, generator=true，encoding 经 ResolveWriteEncoding，fps 为 project timecodes。已接受项目参数理应跟其他 project metadata 留在项目文件；当前 map 不输出。真实 UI 的普通 Save 有 IsModified 门禁（`command/subtitle.cpp:430–444`），settings-only 且原字幕未 dirty 时可能禁用；Save As 无该 Validate（448–457），或后续实际内容修改后 Save 可达。 |
| Gac Save/Save As → ASS | `SubtitleDocument::Save` → `SaveAs` (`subtitle_document.cpp:2043–2084`) → `StagedSubtitleWrite::Write` (`staged_subtitle_write.cpp:27–45`) → core writer → rename | project=true, extradata=true, ui=相同 option；但 generator=false，UTF-8 固定，无 loaded fps。与 wx **不是相同 writer 参数**，只是共享同一个遗漏 map 的函数。其 Save/Save As 的 enabled 条件均为 loaded 且非 loading（`editor_window.cpp:2734–2735`），不要求 IsModified；仍受既有 modal/busy 等命令门控。 |
| wx 定时 AUTOSAVE | `SubsController::AutoSave` (`subs_controller.cpp:425–453`) 复制 file、迁移引用 → ASS format WriteFile | 与 wx 保存同类 writer；应为恢复项目保留设置，当前遗漏。按 history revision 门控，不因纯 settings 更新自动生成副本。 |
| Gac 定时 AUTOSAVE | `PeriodicAutosave::Tick` (`periodic_autosave.cpp:70–104`) → CreateSaveSnapshot → core writer | project=true、ui=true、extradata=true、UTF-8；保留 map 的内存 snapshot 仍在 serializer 丢掉它。以 IsModified/CommittedRevision 门控，settings-only 更新不保证触发。 |
| wx Save on Every Change | `SubsController` 对 UI-thread UpdateProperties 后 clone → stage writer WriteFile (`subs_controller.cpp:505–537`) | 输出沿 format WriteFile；不另有 settings 补写。 |
| Gac Save on Every Change | `SaveEveryChange::Queue` snapshot (`save_every_change.cpp:156–168`) → worker StagedSubtitleWrite (`48–74`) | 与 Gac 普通 ASS stage writer；不新增 settings-only 调度契约。 |
| wx crash recovery save | `AegisubApp::UnhandledException` (`main.cpp:637–667`) → SubsController::Save(recovered .ass) | 仍经普通 ASS writer。这里仅静态链路，不启动异常或诊断，也不承诺 crash 时一定成功。 |
| Gac recovery picker | `EditorWindow::OpenAutosave` (`editor_window.cpp:4484–4506`) Discover 后 OpenPath；`SubtitleDocument::Load` 新建 AssFile | 是读已有副本的入口，不是 crash writer。`.github/Memories/gacui-recovery-boundaries.md` 已明确 crash-format fixture 不证明 crash writer 执行。本轮没有据目录标签推断 Gac 已有 crash-save 能力。 |
| ORIGINAL 备份 | wx `subs_controller.cpp:305–313`；Gac `BackupLoadedSubtitles` (`editor_window.cpp:185–200`) | 直接复制源文件字节，不序列化 live map。只能保留文件原先已有的信息，不能“补回”新参数。 |
| wx Export → ASS | `AssExporter::Export` (`ass_exporter.cpp:83–98`) → `AssSubtitleFormat::ExportFile` (`subtitle_format_ass.cpp:56–61`) | core options 仅 generator=true；project/ui/extradata=false。明确输出契约排除项目 metadata。修普通 Save 不应使 Export 带上参数。 |
| Gac Export → ASS | `ExportSubtitleSnapshot` (`subtitle_export.cpp:110–145`) → 同上 ExportFile | 与 wx 共享 ASS Export 路线；参数用于执行过滤器，不代表输出文件应保留参数。 |
| core facade `SubtitleSession::Save` → ASS | `src/core_api_facade.cpp:800–807` → core writer，默认 AssWriteOptions | project=false，另一个明确不保留项目状态的 session/native API 契约；不可为了 GUI 保存修复随意改成 project save。 |
| Save As SRT / 其他 Export 格式 | Gac staged writer `35`；wx format dispatch；Export format dispatch | 不具有 ASS project-metadata 容器，不能声称此修复提供跨格式参数持久化，也不向其他格式增字段。 |

**证据边界：** 表中“当前 map 不输出”依赖完整底层 writer 和调用 options，是源码结论；本轮没有保存一个真实 ASS、运行 UI 或重新加载文件。共享字段现在不在任何已核对 save completion callback 中补写；不能把“已核对路线没有补写”扩张为任意第三方脚本绝不可能自行写文件。

## 4. Parser 的实际格式、旧兼容与隐蔽第二缺口

### 4.1 当前接受的 wire grammar

`src/ass_parser.cpp:168–215,288–330`：

- section header trim、转小写后识别 `[Script Info]` 和 `[Aegisub Project Garbage]`；两个 section 都调用同一个 `HeaderToProperty::ProcessProperty`。
- property 名本身大小写敏感；首个 `:` 分离 key/value，value 左 trim。metadata 先以 SanitizeLine 把 NUL 替换成 U+FFFD；Script Info 没有相同的这一层替换。
- 精确前缀为 `Automation Settings `（尾随一个空格）。没有 quote、JSON、额外类型 tag，也没有 parser 对 suffix 的 inline decode；suffix 应保持与 SettingsIdentifier 的**编码态 key**一致。value 是不再外层解码的整段 dialog payload。
- **当前错误：** `key.substr(strlen("Automation Settings"))` 少吃掉分隔空格（123–125）。因此 `Automation Settings F#3A: note:ok` → map[` F#3A`] = `note:ok`，而 filter name `F:` 查 map[`F#3A`]。对名字本身以空格开头的过滤器，必须只去掉协议的**一个**空格，不能用 trim 修复，否则损害合法身份。
- 重复相同外层 key 用 map 赋值，按文件读取顺序最后一条覆盖；section 顺序没有特殊优先级。map 天然按编码态字节 key 排序，但 parser 不要求磁盘排序；writer 尚未给 map 定义输出排序。
- 未知普通 metadata 字段被忽略；未知 Script Info key 进入 Info 并可以由 Info writer 留存；任何匹配前缀的未知 filter settings 仍作为不透明 string map 保留，不应因插件暂未加载就删除。未知控件 name 则在 LuaDialog 层忽略。
- 没有完整严格类型验证：外层一概 string；内层由当次 dialog 的控件类型解释。已有 integer/checkbox/float 旧宽松行为见 §2.2，保留它们与设计一个新 schema 是两件事。

### 4.2 跨磁盘的空白损失

`ReadAssFileForCore` 创建 `TextFileReader(filename,encoding)`（`ass_io_core.cpp:180–190`）；其默认 `trim=true`（`text_file_reader.h:39`），读每行先 trim、再去 BOM（`text_file_reader.cpp:36–43`）。因此最后一个 edit/dropdown 值若以普通空格结束，现有 `LuaDialog::Serialise` 会保留这些空格，但读磁盘整行时裁掉；内层已有 `#20` 解码能力不代表当前 encoder 会生成它。外层 arbitrary raw value 的前导空白同样不能保证字节保真（parser 左 trim）。

结论：writer loop + 前缀修正足以修复普通无尾空白的 canonical 参数，却不足以宣称完整 text parameter round-trip。可以在**参数值拥有层**对结尾空白做既有 `#XX` 兼容编码，不应把整个 payload 再 inline 编码一次，否则 `|`/`:` grammar 被破坏；也不应无差别改全局 string_codec 的所有调用者。另一条互斥路线是改变 ASS 读取层保留 metadata 原始空白，其波及面更大，见 §6。本轮未实施任一路线。

## 5. 历史：可归因的共享回归，而非 Gac 新功能缺失

本地 Git 已核对父子差异：

- **引入提交** `9c7119fdc29cf2bb306e8684d280cfe7ee78bd96`，subject `Redesign how project metadata is stored in the file`（2014-05-21 author date）。正文解释 metadata 从 Script Info 迁到独立、不进 Undo 的 typed section。
- 父提交 `src/auto4_base.cpp` 的 `ExportFilter::GetScriptSettingsIdentifier` 返回 `inline_string_encode("Automation Settings " + GetName())`，`LoadSettings` 将非空 dialog serialization `SetScriptInfo`；父提交 `src/ass_file.cpp::SetScriptInfo` 写 Info；父提交 `src/subtitle_format_ass.cpp::WriteFile` 输出 `writer.Write(src->Info)`。因此旧的非空参数有完整的源码持久化通道，不是从未实现。
- 引入提交同时把 key 改成只 encode Name、把 load/save 改为 `Properties.automation_settings`，加入当前少一个空格的 parser 截取式，并新增 `Writer::Write(ProjectProperties)`，但没有遍历 settings map。旧通道被切断、替代通道未完成。
- `6074dc9782628f98b3d6ebac05d487d78d49b810`（`subtitle: extract ASS IO core from subtitle format`）仅把继承 writer 抽到 `ass_io_core.cpp`；基线 blame 的函数行归此 extraction，不应误认它是原始根因。原始 2014 diff 已直接显示遗漏和截取式。
- 2026 shared AutomationRuntime 抽取保留了 Name 编码和 map API。现有浮点修复 `af9a929d8` / Gac 集成 `c4f72b654` 改内层精度，不是磁盘丢 map 的引入提交。

这是静态历史因果证据；不宣称本轮 checkout 2014 二进制并复现。也没有证据证明作者有意停止保存 Export 参数，commit 正文更符合迁移遗漏；“非故意”属于有上下文支撑的推断，不当成作者声明。

## 6. 必须明确的兼容与产品政策

以下选择互斥，不能一边修复一边隐式改变用户参数的泄露/保存范围：

### 决策 P：是否恢复普通 ASS project 文件的参数持久化

- **P1（建议）：恢复历史项目契约。** 普通 ASS Save、Save As 和实际触发的恢复副本保存 accepted Export 参数；不受 `App/Save UI State` 控制（与 Automation Scripts、Export Filters 一样属于项目 metadata），Export 和 core facade 默认无项目输出保持不变。代价：当前只存内存的参数会开始进入用户 ASS，可能含文本/路径/令牌，产品应明确这个可见变化；不发明隐式敏感值扫描或字段过滤。
- **P2：明确维持 session-only。** 不新增 writer 输出；修改未来产品说明/验收目标承认跨重开重置，LUA-05 不是可交付磁盘持久化任务。这样就不应以“已修复 round-trip”关闭它；旧 literal 文件的读取错位可另作为共享 parser 兼容修复评估。

### 决策 W（选择 P1 时）：空白与不透明值的承诺

- **W1（建议的有限实现）：保留已有 ASS reader 容错规则，在 Lua 参数序列化拥有层让 edit/dropdown 的尾空白以已有 `#XX` 表达。** 使用现有 `Automation Settings <encoded-name>: <payload>`，不添加新 ASS 格式字段，不双重 encode map。旧 reader 能 decode 新产生的 `#20` 控件值；无尾空白值字节不变。承诺实际 Lua typed 参数的往返，不额外承诺 arbitrary raw metadata 前/尾空白字节保真。
- **W2：要求 arbitrary outer map key/value 的完整字节保真。** 必须另定 reader/metadata whitespace 兼容规则，评估所有 ASS/SSA 行裁剪行为、手写文件、旧 parser 的互通；这超出最小参数修复。不应临时通过 padding、尾随分隔符或不可见 sentinel 绕过。本批材料没有将此广义协议设计成可直接实施的承诺。

空值建议按 map 存在性保留行（而非套 `WriteIfNotEmpty` 默默删键），LoadSettings 继续不以空串覆盖 defaults；unknown canonical filter payload 原样留存，不清理未知项。排序建议为现有 std::map 的编码态 key 顺序。要恢复 2014 前 `[Script Info]` 兼容，应让两段共同的 parser 只剥协议分隔空格、保留 suffix 编码，不另对 key decode/re-encode。修复后再次保存统一写 Project Garbage；不是保留未知普通 metadata 的新迁移任务。

另外，**本次最小范围不增加 settings-only dirty/autosave 调度，也不改变宿主 Save 命令的 enabled 契约**：选定 P1 并修复后，实际进入保存 writer 的调用才会写最新 map；不能理解为两个宿主都能在 settings-only 后随时点普通 Save。wx 的 `subtitle_save::Validate` 返回 `SubsController::IsModified()`（`src/command/subtitle.cpp:430–444`），设置改变但原字幕未 dirty 时普通 Save 可能 disabled；Save As（448–457）或后续真实内容修改再 Save 才是可达路线。Gac 的 Save/Save As enabled 条件为 loaded 且非 loading（`src/ui/gacui/editor_window.cpp:2734–2735`），不要求 IsModified，仍遵守既有其他命令门控。后续实际内容保存/触发的副本才可携带新设置；是否让“成功 Export 后即使无字幕修改也提示保存/启用 wx Save/触发自动备份”是独立产品决定，不能从 setter 或底层 writer 的可调用性推断已有 UI 承诺。

## 7. 有限实施范围、ownership、独立 oracle 与未来验证

### 7.1 入口与冲突

选择 P1+W1 后，先在 exp 的干净独立 worktree 做共享原子修复：

- 实现 ownership：`src/ass_io_core.cpp::Writer::Write(ProjectProperties)`；`src/ass_parser.cpp::HeaderToProperty::ProcessProperty`；`src/auto4_lua_dialog.cpp` 的 edit/dropdown value 序列化（仅为实际尾空白问题所需，避免全局 codec 变化）。
- 先写必要行为测试：`tests/tests/ass_project_garbage.cpp` 可扩展 literal parser/writer 用例；真实 Lua 模型精度/空白用例在已有 `tests/gui-automation/automation-neutral-runtime-e2e.cpp` 或其现有测试拥有层。不要为了单测新造完整 host framework。
- 当前 `tests/tests/ass_project_garbage.cpp:19–55,77–119` 的 fixture 虽含 map，`ExpectPersistedProjectProperties` 不断言它；copy 测试才单独断言 map（58–72）。当前 Gac session E2E 的 `export_ass_literal_roundtrip` 检查 event 内容，runtime reload 后再用当前内存 map 恢复（`tests/smoke/gacui_automation_session_e2e.cpp:278–310`）。不能把这些现有名称当磁盘设置 oracle。
- Gac 整合只迁入共享提交，增加真正 close/reopen 路线验证；原则上无需修改 `editor_window.cpp` 或参数 UI。NumericSpinner 当前会改 `editor_window.cpp`/smoke 文档，避免为本修复并行碰这些热文件；共享修复和 NumericSpinner 可以分树开展，Gac 合入/最终组合验证串行。
- 所有运行 artifacts 限构建目录/临时目录/显式 artifacts 目录。此处只是未来建议，不授权本轮运行。

### 7.2 独立 literal oracle（不能由待测 writer 生成 expected）

先手写固定 fixture（Windows 字节测试用 UTF-8 BOM+CRLF；其他平台使用其明确换行契约，不能忽略任意 byte 差异）：

```ass
[Script Info]
ScriptType: v4.00+

[Aegisub Project Garbage]
Automation Settings Filter#3A#7C#23: text:A#7CB#3AC#23D#2CE#0AF|count:7|enabled:1|ratio:1.25|color:#23FF0080|choice:two
Automation Settings Other: text:untouched
```

独立 expected：

- map 精确两个 key：`Filter#3A#7C#23`、`Other`；没有前导协议空格。
- 第一个 payload 与 literal 行冒号后内容逐字节相等，值不被外层 decode。
- filter name `Filter:|#` 重建 config dialog 后，`text == "A|B:C#D,E\nF"`、int=7、bool=true、double=1.25、RGB=(255,0,128)、choice=`two`。typed expected 直接写 literal，不调用 production encode/decode 生成。
- 再加手写 `[Script Info]` 旧格式同一行、重复 key 后者覆盖、unknown filter、未知控件、合法以空格开头的 Name、空 payload；区分同名重复 controls 与外层 duplicate key。
- W1 尾空白 literal：`Automation Settings Tail: text:tail#20#20` 恢复值必须精确为两个尾空格；从真实 dialog 的 `tail  ` 保存也必须产生已批准的同一 literal，重开仍精确相等。另覆盖 tab/newline、delimiter、Unicode（例如手写 `#CE#A9` → UTF-8 `Ω`），Unicode semantic oracle 不从 decoder 得到 expected。
- 先从手写 literal **只测 reader**；再从手写 map/typed model **只测 writer 的 literal 行和 section**；最后关闭 owner/new AssFile 读文件恢复。不能只做 Write→Read 相等，因为两边同样少/多一个空格可能相互掩盖。

### 7.3 直接测试与有限 GUI 验收建议

先让新测试在未修复基线上失败，保留红证据，再实施；公共 IO/parser/serializer 修改按仓库规则构建受影响 target 并运行完整 C++ 单元测试，另执行已有 neutral runtime/configuration 直接测试，做 changed-cpp tidy。这里没有提供或执行运行命令，避免冒用本轮零运行预算。

有限 GUI 建议（需未来另行授权，预先限定每种宿主最多一次代表性主场景+一次失败分支）：

1. 真 Export 配置含分隔符、Unicode、尾空白、int/bool/precise double；成功输出确认 typed oracle；取消/失败不改变 Gac accepted settings，wx 按其已确认既有时机单独判定，不强行要求与 Gac 相同。
2. 先区分 settings-only 的真实 UI 可达性：干净 wx 文档成功配置后确认普通 Save 的 IsModified 门禁，不以直接调用 SubsController::Save 冒充可点击 UI；以 Save As 保存，或做真正内容修改后再 Save。Gac 在 loaded、非 loading 且其他命令门控允许时可走普通 Save，不能要求它复制 wx 的 dirty 门禁。随后共同执行显式 Save As → 修改另一个字幕字段 → Save → 正常关闭 → 全新文档/进程从文件重开 → 重建 Export dialog → 同一参数再次输出。每步核对 exact ASS project 行、事件、选中/active、全局 history 与文件身份；不能只看第二次 dialog 显示。
3. UI-state on/off 都保留参数；ASS Export 无 Project Garbage；core facade 默认输出不意外扩张。SRT 仍无参数容器。
4. 在确实触发的 periodic/every-change 副本中核对参数，随后通过真实 recovery picker 打开并重建 dialog。settings-only 未触发自动保存不能被记成新修复失败或被偷偷扩大为新功能。
5. 以手写旧 Script Info fixture 进入同样流程，保存迁到独立 section。实际 wx 与 Gac 分别验证；不从共享单测代替两个宿主的 UI acceptance。

本轮上述运行次数均为 0，没有通过记录。其他平台、非 UTF-8 编码、实际 crash-save 成功性与强制异常恢复均未动态覆盖。

## 8. 剩余未知与停止边界

- 用户究竟要 P1 还是 P2，以及 P1 的 W1 还是更宽的 W2，不能靠源码回答；输出参数可能包含私人内容，应让政策显式可见。
- 没有真实用户旧文件样本，不能证明野外全都遵守 canonical suffix/payload；不下载材料、不猜测修复所有畸形第三方字段。
- 当前材料足够判断共享回归和 bounded P1+W1 实施入口，不足以承诺任意 raw map 文本字节、旧版所有 forks 的兼容、所有外部脚本自存储或 crash 行为。
- 不添加宏参数自动持久化，不实现 GenerateConfigDialog stored-options TODO，不变更 Export 污染边界，不增加 settings-only dirty/autosave，不改 native API Save 默认契约。

## 9. 可复制的后续实施 prompt（仅在明确选择 P1+W1 后使用）

> 以本报告固定基线证据为起点，先 reconcile 当前 exp 和 NumericSpinner 最终提交；在 exp 的干净独立 worktree 修复共享 LUA-05 ASS 项目参数持久化，再将完整共享提交迁入 Gac。已批准政策：普通 ASS project Save/Save As 与实际触发的副本保留 accepted Export 参数，不受 App/Save UI State 控制；ASS Export 与 core facade 默认无项目输出不变；保留现有 reader 行容错，在 Lua edit/dropdown 序列化拥有层以既有 #XX 表达所需尾空白；不新增 ASS 字段、不改全局 string codec、不增加 settings-only dirty/autosave、不实现宏参数自动保存。先写并运行有独立 literal/typed expected 的 reader-only、writer-only、真正新 AssFile 重开测试，证明原始 writer 漏 map、parser 少去一个分隔空格和尾空白三个失败；再改最小共享拥有层。保护未知 canonical filter payload、空值、合法 leading-space Name、旧 Script Info 行、重复键 last-wins、legacy typed parsing，保持 Export 项目 metadata 排除。按公共基础设施要求完整 C++ 单测、受影响 target 和 changed-cpp tidy；GUI 仅在另行明确预算后按本报告有限矩阵开展，不将历史或单测通过当 wx/Gac UI 通过。报告真实失败、未知与源码/二进制身份；bug commit message 写明原始引入 9c7119fdc29cf2bb306e8684d280cfe7ee78bd96、完整问题链和最终修复理由。不要修改 NumericSpinner 热文件、公共迁移台账或原工作区 dirty，除非得到后续明确整合授权。
