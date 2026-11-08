# 可复用记忆索引

记忆分为两类：专题保存已核对的稳定契约与经验，[技术限制](open-issues.md)单独保存仍影响决策的未解决项。实现进度和运行历史查[迁移台账](../../docs/gacui-migration-ledger.md)及专题证据，不在这里维护阶段流水账。

| 任务 | 唯一入口 |
|---|---|
| AutomationService、HTTP、桌面、native 对话框、GUI 等待与结果验证 | [自动化边界](gacui-automation-boundaries.md) |
| 共享编辑器、焦点命令、文本单位与历史 | [共享编辑器](gacui-shared-editor-route.md) |
| Visual tools 共享边界、GL 批量路径、性能测量与后续移植 | [视觉工具移植经验](visual-tools-shared-port.md) |
| ASS 导航、配对与双击策略 | [ASS 输入](gacui-ass-input-validation.md) |
| 编辑器颜色与 Restore | [主题](gacui-editor-theme-gui-validation.md) |
| 普通读取、选项、取消与 adoption | [普通接入](gacui-intake-acceptance-boundaries.md) |
| CLI、多输入、主副字幕与媒体聚合 | [项目输入](gacui-project-input-boundaries.md) |
| Windows 拖放适配 | [拖放](gacui-drop-intake-boundaries.md) |
| 自动保存副本发现与恢复 | [恢复](gacui-recovery-boundaries.md) |
| 目录监听与 GUI 投递 | [文件监听](file-watcher-boundaries.md) |
| 字体名称规范化的安全前提 | [规范化](font-normalization-safety.md) |
| 字体使用统计与展示身份 | [字体清单](font-usage-inventory.md) |

## 维护约定

- 通用规则只由上表对应入口拥有，专题链接引用；领域差异留在各自专题，不为减少重复而抹平契约。
- 特定 fixture 的按钮 ID、JSON 深度或窗口拓扑留证据文档，不升为全局规则。
- 有证据且仍影响行为／后续决策的问题才进入技术限制表，写清影响及关闭条件；不混进已验证经验。
- 版本绑定、预算、失败保全、提交及跨平台要求直接遵守仓库 AGENTS.md，不在每份记忆重抄。
- 历史 worktree／ignored 证据的恢复入口统一查[保全映射](../../docs/gacui-shared-editor-evidence-archive.md)；日常组合运行查[daily 记录](../../docs/gacui-daily-integration.md)。
