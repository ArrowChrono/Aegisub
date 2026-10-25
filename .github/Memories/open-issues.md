# 仍影响决策的技术限制

这里只收录本轮记忆核对中有明确现状、影响和关闭条件的项目，不是全库缺陷清单。已结束诊断的未知根因、一次性 fixture 故障和常规待验收状态留在历史证据，不作为长期待办，也不视为已修复。

## Color option 的 alpha 持久化

- **现状：代码确认的格式限制；未新增 GUI 复现。** Options::Flush 对 OptionType::Color 调用 GetRgbFormatted，仅写 r/g/b；内存颜色的 alpha 不随该保存路径输出。不能据此推断其他 option 类型或所有配置格式。
- **影响：** 输入可被解析且 pending alpha 正确，不代表普通保存／退出后可无损恢复。需要保留 alpha 的功能不能借用既有 RGB Restore 验收作为保证。
- **关闭条件：** 明确产品是否承诺此路径保留 alpha；若承诺，另开兼容序列化修复并验证加载→保存→重启；若明确为 RGB-only，转为格式契约并移除本项。本次不改 serializer。
- **依据：** [Options::Flush](../../libaegisub/common/option.cpp)、[Color::GetRgbFormatted](../../libaegisub/common/color.cpp)、[主题验收的独立限制](../../docs/gacui-editor-theme-gui-acceptance.md)。

## GAC-EDITOR-MARKER-001：当前行字符标记的 SDK 呈现边界

- **现状：静态确认的能力边界，功能已由用户明确搁置；不是已动态复现的上游回归。** 当前 pinned GacUI 的 caret 几何以 shaping cluster 为边界，不能为合法 ZWJ／VS 序列内部每个 scalar 提供独立 caret 矩形；stock document 也没有逐软换行视觉行的标记空间契约。本轮未找到同时满足原文无损、密集零宽标记分别可命中且不遮挡正文的 stock-only 接入方案。
- **决定与影响：** 2026-10-25 用户要求“这个功能先搁置，不改上游代码”。不修改 vendor，不以构建期 SDK 补丁绕过；不把只读 Preferences 解锁、背景着色或单独诊断列表当作该功能交付。共享分类器及既有 syntax／calltip／spelling／thesaurus 不受撤回影响。
- **关闭条件：** 用户重新明确授权范围，或后续 SDK 提供符合要求的公开能力后，再核对原文／cluster 编辑语义、标记几何和 hover 生命周期，并完成定向及同会话组合验收。未经新决定不自动重启；本轮没有构建、测试或 GUI 通过证据。
- **依据与恢复：** [SDK 边界与用户决定](../../docs/gacui-sdk-known-issues.md#gac-editor-marker-001-current-line-character-markers-shelved)、[已搁置草稿](../../artifacts/gac-character-markers-20261025/shelved/README.md)、[收尾核对](../../artifacts/gac-character-markers-20261025/shelved-status.json)。本批 WIP 已单独保全并撤回，原六项用户 dirty 字节不变、未暂存。
