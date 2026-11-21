# GacUI 主窗口最大化恢复（UI-05）

## 契约与范围

本批只恢复既有 `App/Maximized` 布尔选项。普通启动仍使用主入口既有的 1280×800 逻辑 client、1040×740 minimum 与居中策略；不保存窗口位置、normal size、splitter allocation 或 grid column width，也不新增通用窗口状态服务。

主入口原先未消费或保存该选项。wx 入口已经在启动时消费 `App/Maximized`，在关闭确认通过后保存 `IsMaximized()`；本批不修改 wx，也不把 Windows 上 wx 的平台实现隐含语义当作 GacUI 的契约。

## 生命周期与所有权

- `main.cpp` 在 runtime 初始化后读取选项。`WindowOpened` 只执行一次恢复；不能在 `GuiApplication::Run` 前调用 `ShowMaximized`，因为 Windows window service 的 `Run` 会先执行普通 `Show`。
- 主窗口 `BoundsChanged` 只更新当前会话的 last non-minimized maximized 状态，不写 Options。GacUI Windows `GetSizeState()` 先判断 `IsIconic`，所以 minimized 不是 restored；直接将 `GetSizeState()==Maximized` 写回会丢掉 maximize→minimize 的恢复意图。
- 只在 `WindowReadyToClose` 保存该布尔值。该事件位于 native `BeforeClosing` 及关闭取消检查之后；取消关闭没有设置选项的路径。现有 Close/Exit 命令及 helper 均不修改。
- `Run` 正常返回后显式 `config::opt->Flush()`，在标记 profile success 之前完成。之后 RAII 先断开本批事件订阅，既有 cleanup 再退休 activation、等待 loader、销毁 workspace、flush main queue，最后 `runtime.Shutdown()` 删除 Options。Options 析构仍保留既有 flush；本批不依赖析构作为唯一持久化确认。
- 两个 bool 与事件订阅由主入口栈拥有；`GuiWindow` 和 runtime 的生存期长于这些订阅。不新增平台专用生产代码，不修改 vendor。

源码依据：`src/ui/gacui/main.cpp`、`src/frame_main.cpp`、`src/app_runtime_init.cpp`、`libaegisub/common/option.cpp`，以及 vendor 的 `Import/GacUI.cpp` 中 `GuiControlHost::BeforeClosing/AfterClosing`、`GuiWindow::Moved`、`GuiApplication::Run` 和 `Import/GacUI.Windows.cpp` 中 `GetSizeState`、`Run`。

## P7 可配置窗口命令

Windows GacUI 在 Preferences 的 Hotkeys 和 Commands Bar 中提供三个窗口命令。wx 在 Windows、Linux 和 macOS 的命令目录中提供相同 ID，可在 Hotkeys 中绑定。macOS 保留 Window 菜单的现有入口。

| 命令 | 行为 |
| --- | --- |
| `app/minimize` | 最小化文档主窗口 |
| `app/maximize` | 切换文档主窗口的最大化与还原状态。wx 在 macOS 上沿用 **Zoom** 标签。 |
| `app/bring_to_front` | GacUI 激活当前文档的主窗口。wx 在 Windows 和 Linux 上前置可操作且未最小化的文档窗口，最后前置发起命令的窗口。macOS 沿用 **Bring All to Front**。 |

这些命令沿用宿主的模态拦截。分离视频窗口触发快捷键时，目标仍是该文档的主窗口。窗口前置遵循系统和窗口管理器的焦点规则。用户可自行绑定快捷键。

## 专属真实入口验收

新增 `tests/smoke/gacui_entry_main_maximized_http_scenario.ps1`，通过现有 entry runner 的独立 `-MainMaximizedWorkflow` 开关运行。场景使用同一个隔离 profile 和五个正常 native process lifetimes；不调用 fixture-only close，也不消费任何旧 Close/Exit 的运行额度。

| Requirement | Evidence |
| --- | --- |
| 新 profile 的普通窗口维持固定 client 与 native work-area 居中 | `EntryMainNormalStartupUsesFixedCenteredGeometry` |
| native maximize→正常关闭→同 profile 重启恢复 maximize | `EntryMainNativeCloseRestoresMaximizedOnSameProfileRestart` |
| restore 后 dirty close→Cancel 不提交 state；随后 Preferences Apply 强制 flush 仍保留旧选项，dirty document 仍在 | `EntryMainCancelledCloseDoesNotCommitStateEvenOnPreferencesFlush` |
| restored 正常关闭写 false；此前 resize/move 不影响下一进程固定 size/center | `EntryMainRestoredCloseClearsMaximizedWithoutPersistingGeometry` |
| maximize→minimize→native close→重启仍 maximize | `EntryMainMinimizedCloseRetainsLastMaximizedState` |
| restore→minimize→native close→重启仍 normal | `EntryMainMinimizedCloseRetainsLastRestoredState` |
| 五个独立 PID 的正常退出、source subtitle bytes 不变 | `EntryMainFiveNativeLifetimesPreserveSourceAndExitNormally` |

每次输入前后验证当前 process/HWND；非 minimized 阶段同时获取真实 HTTP Controls，native state 使用 `GetWindowPlacement`、`IsZoomed`、`IsIconic`，并在显式 per-monitor DPI context 观察几何。正常关闭后检查磁盘 JSON 中实际 typed bool，不从旧 state 文件推导通过。

worker 总截止为 300 秒，supervisor 为 310 秒；HTTP 单次 3 秒、native state 5 秒、ping 2 秒、退出最多 5 秒且受剩余总时间约束。所有失败保存并停止后续阶段，不自动重试；原始授权最多三轮完整场景，诊断占一轮；原 3/3 耗尽后，用户两次分别追加最多一轮完整场景，两个独立补充 1/1 均已耗尽。第 5 次完整运行通过，前 4 次失败全部保留。没有重置预算或借用组合 / Close/Exit 的额度，不再自动运行。

## 当前验证状态

- PowerShell 场景与 runner 语法解析通过；内嵌 C# observer 已离线编译，未执行 native 调用。
- 首次 configure 因遗漏显式 RagBag include root 失败，保留 `build-dir/artifacts/ui05/configure-01.*`；补齐已存在的只读依赖路径后 configure 成功（36.488 秒）。构建配置为 Windows x64 RelWithDebInfo，wx/GacUI/test/smoke/CSRI/Gac Skia Audio 开启，automation trial 开启，旧 wx Skia 与 PluginBridge 关闭。头文件和 installed dependencies 为共享只读输入，不宣称 hermetic。
- `AegisubGac` 与 `gtest-run` 已按上述配置 fresh build，1992.965 秒、exit 0；完整未过滤 `test-aegisub` console suite 一次 42.862 秒、exit 0。实际 XML 为 2838 cases / 281 suites：2792 passed、46 skipped、0 failed、0 not-run，XML failures/disabled/errors 均为 0。46 skips 包括 drawing Skia 关闭 11、AviSynth runtime 缺失 3、LsmasNative runtime 缺失 13、xy-VSFilter 未配置 17、libplacebo runtime 缺失 1，另有 native-library case 1；这些边界不改写为通过，也不借用其他配置的计数。
- 独立 `build-tidy` Ninja compile database 保持同功能开关与 TRIAL ON，禁用 PCH，仅对 `src/ui/gacui/main.cpp` 执行完整 `.clang-tidy` 规则：31.010 秒、exit 0、无 timeout/fallback。main 的 modernize/performance 告警为 0（新增亦为 0）；新增两条 braces readability 告警保留，不能称 warning-clean。其余诊断及已有 HTTP automation 字符串拼接的 Vlpp reference-count analyzer 路径保留在原始日志，没有把静态候选当成已动态确认的内存 bug。
- 完整 XML、构建/静态日志、源码 diff 与少量关键产物身份保存在 `build-dir/artifacts/ui05/`。专属 native 前四轮失败，第五轮在第二次单独补充授权后通过，原始结果与绑定见下；不以离线结果或历史主树结果代替本版本行为验收。
- Linux/macOS、不同 DPI/monitor 配置、真实输入桌面与其他关闭入口组合不在当前已验证范围。
### 第 1 轮 native：fixture startup 契约失败

- 本线独立预算已消耗 1/3。`gacui-entry-persistence-c411ae674ee945d88eeea535bdb211fd-profile Ω space` 保留原始结果、startup inventory 和 `scenario-at-failure.ps1`；supervisor 7023 ms / exit 1，无 timeout。仅 `EntryMainNormalStartupUsesFixedCenteredGeometry` 完成；首进程 native maximize/close 后 exit 0，配置为 true。第二进程在 startup 失败，后续 case 未运行，不把首轮局部结果外推为整个场景通过。
- 第二生命周期使用 positional ASS，但新 fixture 错用无文档启动默认的两次 Automation progress。公共 helper 每次创建独立 `StartupReadiness` 并按当前 PID 枚举，不存在跨 PID 累加；原始 receipt 实际看到第二 PID 的三个独立 owned HWND。`AutomationSession::Initialize` 先加载 global/local，成功字幕采用还会触发 `DocumentAdopted`，故成功 positional 启动应恰好三次。既有 committed startup scenario 已使用这一契约。
- 仅该一次 positional `Entry-Start` 显式传 `ExpectedAutomationModals 3`；其余四次无 positional 参数仍为 2。公共 helper/default、产品代码、二进制、超时与断言保持不变。五次调用已离线逐项核对，parser 无错误；未自动重跑。
- 失败清理后已观测本轮两个 PID 均不再存活，端口 listener 为 0；只有首进程有正常 exit 0 收据，第二进程的正常退出未被验证。`round-1-closeout.json` 保留这一差异。
### 第 2 轮 native：grid-only 输入前置未建立

- 独立预算累计消耗 2/3；第二轮目录 `gacui-entry-persistence-218704820ebb4bcd8f1ce0d10a7d5ca2-profile Ω space` 保留原始结果及 `scenario-at-failure.ps1`。supervisor 11990 ms / exit 1，无 timeout。normal size/center 与同 profile maximize 重启两项完成；之后等待 dirty 标题 5 秒失败，尚未进入 Cancel / Preferences / 后三次重启。
- `failure-script-stack.txt` 指向当时场景第 110 行。唯一输入为 request 12 的 `!KeyPress:Ctrl+Shift+I`；后续 live Controls 仍是同一个窗口、clean title 与原三行，resize 已生效。配置也确实含该快捷键。生产 `subtitle/insert/after` 是 grid-only，`OnKey` 在非 Grid 焦点下不会执行它；新 fixture 没有任何建立 Grid 焦点的点击。原 Controls 没有 focus 字段，因此不把具体旧焦点值写成已观测事实。
- 候选 3 在键之前定位实际第二 source row，核对同窗口、native client 和全部祖先包含，发送真实点击并等待 ASS DocumentViewer 显示对应正文；显式开启既有 `Subtitle/Grid/Focus Allow`。保留原插入、dirty、Cancel 与持久化断言，不修改产品或等待预算。
- 定向检查后续前置还补齐专属场景对既有 native-prompt UIA helper 的显式导入和 `try/finally` 退休，并使用既有 `Entry-WaitPreferences` 的实际 owner/footer-ready 边界，不以窗口出现当可操作证明。
- 首两轮新增 native observation 文件误用 pretty JSON 连续追加，而不是 NDJSON。原始文件保留，第二轮四个完整对象已无损提取至 `native-observations-recovered.json`；新 writer 只增加 `-Compress`，已离线 round-trip 验证。不能宣称旧文件是有效 JSONL。
- 两轮均仅首进程有正常 exit 0 收据，失败进程均已清理退休；当时第三轮尚未执行；后续执行由单独授权触发，不将前两轮局部成功改写成整轮成功。
### 第 3 轮 native：新局部变量遮蔽共享 HTTP client

- 原始预算累计消耗 3/3，目录 `gacui-entry-persistence-dc5f89ba32fb4e7ea8cfe3ea0cc05737-profile Ω space` 保留原始结果与 `scenario-at-failure.ps1`。supervisor 5536 ms / exit 1，无 timeout；仍仅前两项 marker 完成。
- 候选 3 的 grid 几何前置将 native client rectangle 赋给局部 `$client`。PowerShell 动态作用域令 `Entry-ClickTarget` → `Entry-Request` 解析到该 rectangle，而非 runner 的 HttpClient，故首次点击在 `PostAsync` 处失败，尚未实际发送。
- 仅将这六处局部变量引用改为 `$nativeClientBounds`；公共 helper、产品、二进制与时间预算不变。40 个可达 helper 的 13 个 shared unscoped dependency 与本场景局部变量扫描无剩余碰撞。实际公共 click/request 调用链用 in-memory HttpMessageHandler 离线验证，不发网络、不执行 native 调用或启动应用。
- 首 PID 有正常 exit 0，第二 PID 由失败清理退休；全部 owned app PID 与端口均已退休，不能把第二 PID 计为正常退出。

### 补充第 1 轮 native：字体选项 oracle 归属错误

- 用户另行授权的最多一轮完整场景已消耗 1/1，原 3/3 保持耗尽。目录 `gacui-entry-persistence-774cb96757d043f2965d02572dc1e0ee-profile Ω space` 保留原始结果、脚本和 closeout；supervisor 12978 ms / exit 1，worker 11574 ms，无 timeout。
- grid 行点击与正文 readback、插入 dirty、native Cancel 的完整 message / button set / owner，以及 Preferences Apply/关闭均实际完成。首 PID 正常 exit 0，第二 PID 最后 live Controls 仍是同 owner dirty document、无子窗口；UIA helper 正常 exit 0。所有本轮 app PID 与端口已退休。
- 失败断言检查了 `Subtitle/Edit Box/Font Size`，但 Interface 的 `Font Size (pt)` 对应 XML `gridFontSize` / `GridFontSize`，经 `preferences_dialog.cpp` 捕获，最终由 `preferences_options.cpp` 写入 `Subtitle/Grid/Font Size`。真实磁盘快照证明 Grid 从 8 改为 11、Edit Box 保持 10、`App/Maximized` 保持 true；这是已发生的独立 Flush 与 Cancel 部分证据，不是产品持久化失败。
- 候选 5 只离线将 Grid seed 与 oracle 统一为 10→11，并另断言 Edit Box 保持 10。原始失败结果不改写；没有以修正 oracle 后离线读旧结果代替新候选实际运行，也未再次启动 GUI。

### 第四轮结束时的验收边界及剩余生命周期审查（历史）

截至第四轮，完整场景**未通过，不可作为已完成提交或合入验收**。该四轮原始结果均保留；当时最多只有下列两个 marker 实际完成：

- `EntryMainNormalStartupUsesFixedCenteredGeometry`
- `EntryMainNativeCloseRestoresMaximizedOnSameProfileRestart`

`EntryMainCancelledCloseDoesNotCommitStateEvenOnPreferencesFlush` 只有上述部分原始证据，未完成 marker。其余四个 marker 均为 NotRun；`main-restored`、`main-minimized-maximized`、`main-minimized-restored` 三个后续进程生命周期当时从未启动。没有截图 artifact；已留真实 Controls、native state、完整 prompt 与磁盘 JSON，不能声称完成视觉验收。

未执行部分已离线逐项核对，但静态核对不等于运行通过：

- 三次 `Entry-Start` 均无 positional 文件，共享既有 profile，使用两次 Automation startup modal 契约。正常 startup 仍断言 1280×800 逻辑 client、native work-area 精确居中及与首轮 baseline 相同的 bounds。
- native maximize / restore / minimize 分别发送 `WM_SYSCOMMAND` 的 `0xF030` / `0xF120` / `0xF020`，不以命令成功当作状态成功。每次观察重新验证 owned PID/HWND，使用 `IsZoomed` / `IsIconic` 判断；minimized 阶段不把 `IsZoomed` 当作最后 non-minimized 状态，也不要求旧 Controls bounds 代表可操作状态。这些数值与 [Microsoft 的 WM_SYSCOMMAND 契约](https://learn.microsoft.com/en-us/windows/win32/menurc/wm-syscommand)一致。
- `CloseOwnedWindow` 只验证 ownership 后发送 `WM_CLOSE`，不先 restore；`ValidateOwnedWindow` 的 `IsWindowVisible` 是 `WS_VISIBLE` style 检查，不是 pixel 可见或非 minimized 的证明。[IsWindowVisible 契约](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-iswindowvisible)与 [IsIconic 契约](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-isiconic)分别说明了两个不同状态边界。最小化 close 的实际行为仍待运行。
- `MainMaximized-Stop` 在剩余总截止内等待最多五秒，只记录真实 exit 0，退休 session 后读取 `App.Maximized` typed bool；三个后续 close 预期依次为 true、false、false，且不读写任何窗口位置或大小键。
- 后续字体不再参与 native state oracle；最终 source-byte 比较与五个不同 PID / ordered phases / exact seven markers / typed exit 0 的 supervisor 检查仍保持原契约。它们当时没有通过证据；第五轮结果另列如下，不改写这四轮原始结果。
### 第 5 轮 native：完整专属场景通过

用户第二次另行授权最多一轮完整场景后，使用已独立复核的 candidate 5 执行一次。worker 仍为 300 秒，supervisor 仍为 310 秒，所有局部截止不变。应用产品源码、entry runner 与 EXE 均未改动或重编；仅前述 fixture 修正生效。

- 原始结果：`build-dir/artifacts/ui05/native-supplemental-2/gacui-entry-persistence-616e37b09c374cea9c104d60900e7b7e-profile Ω space/result.json`，`status=passed`、`normal_exit=true`、七个 marker 按计划顺序全部完成、`failures=[]`。
- worker 15191 ms；supervisor 16363 ms / exit 0、`timed_out=false`。隔离 inactive desktop，未使用全局输入或真实剪贴板。
- 实际五个正常生命周期有序为：`main-normal` → `main-maximized` → `main-restored` → `main-minimized-maximized` → `main-minimized-restored`；五个不同 PID 均有 native exit 0 收据。它们使用同一个隔离 profile、同一个 EXE，startup modal 实测数量依次为 2、3、2、2、2，全部没有 startup error。UIA helper 也正常 exit 0。
- 十二条有效 native JSONL 记录覆盖普通启动、最大化、重启恢复、Cancel owner、restore、两种 minimize 和重启。maximize→minimize 时实际 `IsIconic=true` 且 `IsZoomed=false`，正常关闭仍保存 true，下一进程确实恢复 maximize；restore→minimize 正常关闭保存 false，下一进程确实 normal。
- 三次普通启动实测 native bounds 完全一致，并分别满足 work-area 精确居中和 1280×800 逻辑 client 断言；此前 resize 没有跨进程保存。
- Cancel 后 owner 恢复 enabled 且 dirty document 保留；Preferences 真实修改 Grid Font Size 10→11，Edit Box 保持 10，同时磁盘 `App/Maximized` 仍为 true。随后 undo 到 clean、正常关闭，磁盘才改为 false。
- 五次正常关闭的磁盘 `App/Maximized` typed bool 依次为 true、false、true、false、false。最终 source ASS bytes 与原始 fixture 再次独立比较相等；该断言不是依靠文件存在或标题。
- 末端检查本轮应用进程全部退休、端口 listener 为 0，GUI lease 已释放。没有额外重试；原始 3/3、第一次补充 1/1、第二次补充 1/1 均按真实消耗保留。

结果绑定：scenario Git blob `d1fa9c604d5dea3dec3fa1e79616e01523b801f4`，main blob `df27b226820282245964282cb824cd02c19d5caa`，runner blob `4ba09c1d8eba7ab707cafea75d11396a7cd071a8`；EXE SHA256 `5D5473D9B8B6093F8E89B856801E5FE4FD5D4BE71026F17AC62813CE01F548A5`。独立 `reservation-and-identity.json` 和 `closeout.json` 保存在本轮 artifacts root，包含完整 ordered marker / process / config inventory 与 result 文件指纹。

结论限定为上述 Windows 构建与隔离 profile 下的一次完整专属场景通过；不抹去四次 fixture 失败，不外推为跨平台、多显示器、全部 DPI 或默认用户 profile 验收。没有 screenshot artifact，也不声称已完成独立视觉验收。提交及合入仍由 root 核对原始证据后决定。