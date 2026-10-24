# 仍影响决策的技术限制

这里只收录本轮记忆核对中有明确现状、影响和关闭条件的项目，不是全库缺陷清单。已结束诊断的未知根因、一次性 fixture 故障和常规待验收状态留在历史证据，不作为长期待办，也不视为已修复。

## Color option 的 alpha 持久化

- **现状：代码确认的格式限制；未新增 GUI 复现。** Options::Flush 对 OptionType::Color 调用 GetRgbFormatted，仅写 r/g/b；内存颜色的 alpha 不随该保存路径输出。不能据此推断其他 option 类型或所有配置格式。
- **影响：** 输入可被解析且 pending alpha 正确，不代表普通保存／退出后可无损恢复。需要保留 alpha 的功能不能借用既有 RGB Restore 验收作为保证。
- **关闭条件：** 明确产品是否承诺此路径保留 alpha；若承诺，另开兼容序列化修复并验证加载→保存→重启；若明确为 RGB-only，转为格式契约并移除本项。本次不改 serializer。
- **依据：** [Options::Flush](../../libaegisub/common/option.cpp)、[Color::GetRgbFormatted](../../libaegisub/common/color.cpp)、[主题验收的独立限制](../../docs/gacui-editor-theme-gui-acceptance.md)。