# GacUI Close／Exit 生命周期组合验收

## 范围与结论

2026-10-24，`exp-probe-gac`，受测基线为 `a9c003dff` 加本批补丁。`gacui_close_exit_gui_smoke` 在最后一次完整执行中通过：**六个场景、六个不同进程正常退出 0、30 个阶段快照、33 张原始 BMP**。CTest 32.80 秒，worker 31.611 秒；各进程均确认退出，私有 desktop 均关闭，无强杀、primary、cleanup 或 staging 错误。

产品只增加 File 菜单的 `subtitle/close`、`app/exit` 绑定、分隔及顺序；两个命令均走现有窗口关闭流程，以实际窗口 enabled 状态作 live guard。这里的 Close 是当前单窗口工作区关闭，不扩展为多文档管理。菜单文本沿用 Localize，原有 native 关闭、未保存询问、保存、loader 取消和 shutdown 所有权不另建旁路。

本轮后续修复均属于新接入的、此前未提交的验收 fixture／driver，没有确认需要 exp-first 的共享既有产品缺陷；未修改 vendor。失败不能归因到一个不存在的“产品引入提交”。

## 真实组合覆盖

| Requirement | Evidence |
|---|---|
| Unicode／ASS 正文、精确 timing draft、真实媒体播放；Preferences Restore pending 下 Close／Exit 禁用，Cancel 保留自定义色；native Cancel 后继续编辑，最终 Discard | `NativeDiscardClosePreservesPendingPreferencesAndCancels`，7 阶段，8 张 BMP |
| Close 与 Exit 两条命令取消均不丢正文或 timing；接受 Save 后保存完整 ASS，而不是只核对文件存在 | `CommandsCancelThenSaveBodyAndTiming`，5 阶段；完整事件、Script Info、styles、附件、section 顺序及精确零 generator 注释 |
| 未命名文档的真实 Save As 取消，不创建采用路径、意外文件或 MRU；随后可丢弃退出 | `SaveAsCancelKeepsUnnamedDocument`，4 阶段；真实未保存提示及系统 chooser |
| 真实只读写入失败保留磁盘原字节、脏正文和已应用 timing；错误提示关闭后仍可取消／丢弃 | `SaveFailurePreservesDiskDataAndAppliedTiming`，5 阶段；完整实际错误内容及独立 native/UIA 证明 |
| 重开上一 command-save 的同一 profile 和已保存文档，经真实 File popup Exit，无脏询问；完整 config／hotkey／MRU／自定义色持久化 | `CleanRestartFileExitPreservesSavedState`，3 阶段，含两个真实菜单 BMP；不是独立重新 seed 的假重启 |
| 真实 Open chooser 启动 replacement reader，保留新 worker 对象身份、暂扣 completion；Close Cancel 前 reader 终止，释放旧 completion 后不能 adoption | `LoaderCloseCancelRejectsQueuedReplacement`，6 阶段；原文档 owner、完整正文、精确 timing、MRU 和 loader gate 联合核对 |

配置基线由测试独立生成，不读取或覆盖用户真实 profile。5 项自定义 RGB 在整套流程及重启中保留；pending Restore 不等于 Apply，取消不允许将预览写成配置。正常退出按完整 typed JSON 验证，不把排版变化当数据变化。

## 自动化与状态所有权

- 六个进程均在**私有、非当前输入 desktop** 上启动。GacUI 控件发现、菜单导航、正文输入和窗口关闭走 AutomationService＋HTTP；不切换输入 desktop，不占用当前键盘、鼠标或真实剪贴板。
- 系统未保存提示、错误框和文件 chooser 保留 native handling。每次输入须关联本轮 PID、editor owner、UI／dialog TID、活动请求 sequence、精确 title／text、实际按钮和 live 状态；不能仅凭标题或 Button 文本点任意窗口。
- HTTP `Queued` 只证明排队，不等于正文已提交或异步作业完成。测试在原截止时间内等待实际字段、owner 和 UI fence；嵌套等待仍须允许 AutomationService 的 UI 队列推进，不能用 fixture 的轮询阻断它。
- HTTP 正文从原始字节严格 UTF-8 解码；已取消入口必须拒绝返回。状态采用 sequence／transition 命名的不可变完整 JSON，不覆盖正在被读的 latest 文件，不吞 sharing／AccessDenied。
- Controls 的真实 Preferences 树达到 131 层。此处完整解析上限为 256，并复制真实 HTTP response bytes 保存菜单证据；其他 native／状态 JSON 仍保留原有限边界，不用截断或 depth100 再序列化冒充完整树。
- API 逻辑答案和物理控件 ID 分开：本机 only-OK 错误框逻辑答案仍为 **OK 1**，实际 native control／UIA ID 为 **2**。proof 同时保存 `button_id` 与 `native_button_id`，按实际 HWND 核对 UIA Button／Invoke 及 localized caption，输入前再次验证物理 ID。此为本次 Windows 的严格观测契约，不宣称所有 Windows 内部布局恒定。
- 系统 UIA 观测范围明确为 `native-action-HWNDs`：保留完整 native 树作为额外按钮、重复角色和层级的独立 oracle，再对已证明的行动控件 HWND 定点读取完整 UIA 属性。不要遍历与本次断言无关的整个 Shell 虚拟树，也不能把选中项冒充完整 UIA inventory。
- 本次真实 `OFN_EXPLORER` filename 路径为 `dialog → ComboBoxEx32(1148) → ComboBox(1148) → Edit(1148)`；native 记录、UIA writable Value 和输入前三节点 live 验证必须一致。地址栏的 Toolbar1001、隐藏的其他 Edit 不得作 fallback。
- 初始视频 acceptance 与连续播放截图是不同采样时刻。既有独立 `close-exit-media-playing.json` 必须严格证明当前 transport target 已实际绘制；owner 截图后的媒体快照允许合法进入下一帧 pending，但仍须满足原非负数／claimed-current 帧身份断言、完整稳定 owner 和单调 revision／present。媒体快照在既有 owner capture 返回后读取，不能将上传而未绘制的 `-1` 当已呈现，也不能要求播放时钟永不推进。

## 实际证据与源码绑定

本次通过的完整产物：

```text
build-gacui-preferences-validation/artifacts/close-exit/
  run-7d7144d2540042b2aa70d11709354c28/
    result.json
    supervisor.json
    phases/<phase>/actual-exit.json
    phases/<phase>/close-exit-result.json
    phases/<phase>/diagnostics/
    phases/<phase>/verified-images.json
```

门禁、JUnit、外层 exit／total、独立审查和失败记录位于 `build-gacui/artifacts/close-exit-r17/`：

- `source-gate.json`：实际 HEAD、关键源码、脚本、生成版本头、EXE/PDB 及运行依赖；通过后 23 个列明输入无漂移。不是全仓库指纹收集。
- `gui-06/ctest.xml`、`r17-gui-06-{result,total}.json`：真实 exit0 和不可重置总时限，不以 console 摘要替代完整阶段。
- `media-boundary-build-binding.json`：最后实际重建与 EXE/PDB 绑定。构建正常重生成同 HEAD 的 version timestamp；旧二进制不能认证新 CPP。
- `r17-build-01`：受影响 `gacui-close-exit-http-smoke` 串行 RelWithDebInfo 构建通过，34.05 秒，保留 binlog；`r17-static-01` clang-tidy 通过，48.33 秒。
- `media-boundary-static-attribution.md`：当前和实际前一轮显示诊断各 263 项；152 项属于 fixture，110 项 headers，另 1 项 `/MP`。fixture modernize／performance、analyzer、error 均 0；headers 仍有 79 项既有 modernize／performance。按唯一移动行归一后诊断多重集无差异，**不是 warning-clean**。
- `visual-evidence-review.json`：主代理复核 4 张代表性实际 BMP；完整 supervisor 检查 33 张 BMP 结构。代表性图像展示 pending Restore、Cancel 后 owner、真实 Close／Exit 菜单及旧 completion 拒绝后的原文档，不替代完整像素或视频布局验收。

此前直接回归记录保留于 `build-gacui/artifacts/ass-theme-lifecycle/close-exit/`：`gacui_editor_smoke` 7.853 秒通过；菜单增加 Close／Exit 后，旧 media 清单失败，定向修正后的 `gacui_media_commands_smoke` 通过。`full-cpp-01` 的 `test-aegisub` exit0，2966 项中 2944 通过、22 skipped、0 failures/errors。它们是本工作链的历史支持证据，本轮没有重跑这些已通过项目，也不冒充最终 PS 版本的完整 GUI 验收。

## 失败保全与有限次数

所有旧轮次、CDB 诊断、seed、raw response、Controls、原图、错误、清理及 wrapper 失败均保留。后续绿色不会升级原 FAIL，也不删除失败场景或扩大原 60／420／435／450 秒边界。

| R17 完整 GUI | 原结果与原因 |
|---|---|
| 01 | FAIL；真实 native 证明使用 integer-keyed hashtable，JSON 不接受该 key 类型 |
| 02 | FAIL；前三场景通过，save-error 逻辑／物理按钮域混用；最后 UIA deadline 耗尽，不能据最终文件断言首次调用一直挂住 |
| 03 | FAIL；前五场景正常退出，Open 的整棵虚拟 UIA descendants 遍历超时；清理后的异常栈明确含 `AutomationElement.FindAll` |
| 04 | FAIL；首进程正常退出，consumer 拒绝了 owner capture 前合法的未绘制媒体瞬态 |
| 05 | FAIL；首进程正常退出；把 capture 后下一帧 pending 状态错当成初始 current-target acceptance |
| 06 | PASS；完整六进程、六次正常退出 |

原限额与追加分别保存，未重置计数。R17 最终累计：GUI **6/6**，offline **8/8**，定向 live 诊断 **2/2**；最后 fixture build **1/2**、static **1/1**。未使用的构建额度不自动转为新测试或 native 次数。

offline01 的 Controls 正负例 10/10、offline03 的 string-key proof 7/7、offline06 的逻辑／物理按钮域 15/15、offline07 的真实 helper 编译与纯选择器 20/20、offline08 的媒体边界 14/14 均有原报告。offline02 的 replay 形状错误、offline05 在案例前的输出路径 guard 失败完整保留；offline04 只是诊断副本的静态 preflight，不是 native 验收。offline08 中 6 例执行实际 consumer 的两个完整 IfStatement，覆盖 owner 和三个 publication 回退；不以只检查未修改 primitive 的正例宣称 caller 已修复。

两次 R17 live 诊断均在 attach 前失败：一次将创建期 hidden candidate 当成错误，另一次边界已推进、UIA 已完成；没有取得预期等待栈或 dump，不计为诊断成功。构建后因版本头 timestamp 更新触发的准备门禁停止也独立保留，没有冒算一次 static 执行。

旧证据根 `build-gacui/artifacts/ass-theme-lifecycle/close-exit/`（含 round01～16 与各 CDB/native 目录）保持原判定。早期 CloseDesktop error170 的唯一根因仍未知；后续包括本次完整运行未复现不等于已修复。Shell UIA 阻塞的调用位置有证据，但底层 provider 原因未确诊；本批修复的是测试过宽的观测范围，不是通用 UIA provider 修复。

## 复现与未覆盖

从仓库根目录，使用已有 `build-gacui-preferences-validation` 的配置及其 CMake／CTest 运行时：

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target gacui-close-exit-http-smoke --parallel 1
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_close_exit_gui_smoke$' --no-tests=error --output-on-failure
```

该 target 要求 GacUI automation trial 配置。新运行须另定次数并使用新 artifacts 目录，保持 fixture60／worker420／supervisor435／CTest450 秒，执行上下文须允许创建本账户私有 desktop；不要改 ACL、切输入 desktop 或吞权限错误使其看似通过。

本次不覆盖物理鼠标键盘、真实 IME／剪贴板、任意 DPI、Linux/macOS、任意 alpha 配置重启、多文档窗口、完整 UIA 虚拟树或全面像素／视频布局质量。Close／Exit 的六场景组合已经通过，不从这一次完整通过推广为所有生命周期竞态都不存在。
