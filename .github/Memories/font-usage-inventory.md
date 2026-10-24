# 字体使用清单

- 每主窗口一个非模态清单，仅扫描磁盘已保存 ASS；拖入来源不替换或修改主字幕。监听后枚举并补扫，复用既有文件／系统字体失效链，每窗最多一个运行扫描＋一个 pending dirty。
- 计数按每文件同字体的事件 (start_ms,end_ms) 去重再跨文件相加，不用行数。同区间已确认 family 的别名／变体不增加次数；只在可靠匹配证据下合并，未匹配保留原请求及错误。
- family ID 只在当前目录快照有效；刷新恢复焦点／选区需稳定身份与完整文本均不变。GDI 替代名是证据，不证明实际渲染身份，也不能替换未找到的 ASS 原名。
- 本地化字体名随系统显示语言，独立于应用 UI 语言。所有字体名用 editbox 字体显示，不用被检查字体自绘；完整原因与匹配证据留详情，摘要只显示次数和最高问题。
- threshold>0 且 usage_count<threshold 才为低频；0 仅关闭低频分类。缺字／缺字体、warning、低频、正常保持优先级和文字原因，不只用颜色。
- 非 400/700 字重、合法 CFF 或粗体全名不能单独证明错误。noncanonical_font_variant／implicit_variant_fallback 为根级 info，不变成行 warning；真实合成粗／斜体和明确歧义仍 warning。
- 批量复制区分名称与完整清单，保留约定的 TAB／本地化文本和 Windows CRLF，不加来源路径／视觉换行。空、过期或无选区状态不替换／清空用户剪贴板。
- GUI 与 fontcollector inventory 共用分析汇总；清单 schema1 不改变既有 schema2、严格退出码或 C API。CLI 机器消费者用 code，消息仍英文。

源码：[分析汇总](../../src/font_usage_inventory.cpp)、[GUI／复制](../../src/dialog_font_usage_inventory.cpp)、[CLI](../../src/fontcollector_subcommand.cpp)。字体名称改写另见[规范化安全](font-normalization-safety.md)；不要把清单展示分类当成规范化安全证明。