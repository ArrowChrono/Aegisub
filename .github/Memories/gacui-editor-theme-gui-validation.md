# Editor Theme Restore GUI 验收边界

- 2026-10-23 基线 `e1764a000`、`exp-probe-gac`。`bf3cc02bb` 已包含，按授权删除本地 `agent/edit08-frame-splitting`。本批仅测试接线，不改产品/vendor，不用旧 headless 结果替代 GUI。
- `gacui_editor_theme_restore_gui_smoke` 已在原限 3 次失败后，另授权的 1 次完整 CTest 中通过（累计第 4 次、31.9101s）。legacy/custom RGB Cancel/X→重开/正常退出重启，另建含 alpha 的 Apply/OK→dark 重启，8 个不同进程均正常退出0；45/420/435/450 秒边界未变。前三轮失败全部保留，**额度均已用尽，不自动追加或复用旧 ASS 额度**。
- 普通 UI RGB 自定义色须保留；专用 Restore 只更新 pending/HEX-A preview，Apply/OK 才写盘。主 editor 不是 pending live preview；全局 Restore 是独立 immediate reset/Flush，Cancel oracle 不同。`IsDefault()` 不能识别用户意图。
- 外部 seed 必须独立且重启不再 reseed/Flush。直接改 document 不会自动重载实际 body；先用既有 `RefreshAfterAutomation()` 投射，再建立 timing draft/owner snapshot。app/options 须检查同一实际 owner 与 `QueryCommand().enabled`，同步分派前标记 in-flight，避免 nested timer 重入；RunAction 原错误必须先保留，不能被 generic failed-open 断言覆盖。
- pending/Cancel 在进程阶段验证完整 config bytes；正常退出验证完整 typed JSON，不要求 JSON 排版不变。第 3 轮的 19 项假差异是默认颜色拼写经 serializer 规范化（rgb 空格、recent-colour ASS→rgb），应在**seed 侧**规范化，而不是放宽比较/忽略配置分支；第 4 轮与独立严格 typed 审计确认完整配置保留，Apply/OK 各仅变更 15 色。
- 原 CreateProcess handle wait 才绑定本轮进程；primary/cleanup/staging ErrorRecords 分开保存，移动前独立写 exit receipt，确认退出前不移动打开的文件。旧 sharing violation 掩盖的原始 runner 异常已不可恢复，不将其猜为已修复的产品根因。
- Options 可加载 `&HAABBGGRR`，却不把 `#RRGGBBAA` 识别成 Color；共享 Flush→GetRgbFormatted 只保存 RGB，既有任意 alpha 普通退出丢失限制未修复。非零 alpha pending 检查不等于无损重启证明。
- 空数组经 PowerShell pipeline 序列化可能不生成文件；不能把可选零差异摘要的缺失当“0”。本轮保留全部 raw config，独立审计 42 份阶段+4 份最终配置及非空 delta；没有补造 native 收据或在通过后改 runner。
- 实际按钮是 bound Clicked/native WM_CLOSE，不是物理鼠标；15 preview 有真实滚动/render/allocation 检查与 composition BMP，root 复核代表性图像。run RGB 集合不证明所有 syntax role，BMP 结构校验不等于自动像素颜色验收；未覆盖任意 alpha 重启、UIA/IME、分数 DPI、其他平台及全局 Restore。完整失败目录、6 个精确 case IDs 和范围见 [验收记录](../../docs/gacui-editor-theme-gui-acceptance.md)。
