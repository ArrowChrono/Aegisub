# 编辑器主题与 Restore

- 保留全部已保存 RGB，包括旧白底黑字及 partial custom，不按 RGB／IsDefault() 猜用户意图；新 profile 的 dark defaults 归 Gac frontend defaults，不改 shared wx defaults。
- 专用 Restore Editor Theme Colors 只改 Preferences pending／预览，Apply/OK 才保存，Cancel／关闭不持久化；主 editor 不是 pending live preview。全局 Restore 是独立 immediate reset/Flush，不能套同一取消 oracle。
- EditorColorKeys／DarkEditorColors 集中维护颜色，既有 palette／option subscription 消费；caret 跟随 Normal，selection 为 stock skin。只读预览／runtime option 不等于完整逐色编辑或系统主题切换。
- 颜色 seed 的等值拼写须预先符合 serializer 表示；配置比较方式引用[配置与结果](gacui-automation-boundaries.md#配置与结果)，不在比较端忽略配置分支。
- 直接改 document 后，先 RefreshAfterAutomation 投射 body 再建 timing draft／owner 基线；分派 app/options 前检查 owner／enabled 并标记 in-flight，防 nested timer 重入。

颜色持久化的能力限制只记在[技术限制](open-issues.md)。
图像与交互验证见[自动化边界](gacui-automation-boundaries.md)；实现见[配色记录](../../docs/gacui-editor-colors.md)，场景见[Restore 验收](../../docs/gacui-editor-theme-gui-acceptance.md)。