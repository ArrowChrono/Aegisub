# 可复用记忆索引

记忆只保存跨任务仍有用的边界、易错点和源码入口；实现状态、分支、验收次数及运行明细查专题文档与实际结果。旧 PASS 只证明其绑定版本，合并后不能自动沿用。

## 按任务读取

| 任务 | 记忆 |
|---|---|
| GUI 自动化、HTTP、私有桌面、系统对话框、等待与证据 | [自动化边界](gacui-automation-boundaries.md) |
| 共享编辑器、焦点命令、文本单位与历史 | [共享编辑器](gacui-shared-editor-route.md) |
| ASS 导航、配对与双击 | [ASS 输入](gacui-ass-input-validation.md) |
| 编辑器颜色与 Restore | [主题](gacui-editor-theme-gui-validation.md) |
| 普通文件读取、选项、取消与 adoption | [普通接入](gacui-intake-acceptance-boundaries.md) |
| CLI、多输入、主副字幕与媒体聚合 | [项目输入](gacui-project-input-boundaries.md) |
| Windows 拖放适配 | [拖放](gacui-drop-intake-boundaries.md) |
| 自动保存副本发现与恢复 | [恢复](gacui-recovery-boundaries.md) |
| 目录监听与 GUI 投递 | [文件监听](file-watcher-boundaries.md) |
| 字体名称规范化的安全前提 | [规范化](font-normalization-safety.md) |
| 字体使用统计与展示身份 | [字体清单](font-usage-inventory.md) |

## 维护约定

- 通用规则只保留一处，专题链接引用，不继续追加每轮流水账。
- 区分产品契约、特定 fixture 的要求和一次平台观察；不要将按钮 ID、JSON 深度或某次窗口拓扑升为全局常量。
- 发现冲突先核对当前源码与对应证据；删除过期“当前状态”，但不改写历史失败或未知根因。
- 历史预算和授权属于具体问题链，不是永久禁测令，也不会因改 runner、换目录或新任务而自动重置。
- 不重复 AGENTS.md 的提交、测试和跨平台总规则；不保存机器路径、进程号、临时分支状态。
功能进度查[迁移台账](../../docs/gacui-migration-ledger.md)；新合入的日常编辑组合见[daily 记录](../../docs/gacui-daily-integration.md)。文档中的历史通过不替代合并后当前组合验收。
