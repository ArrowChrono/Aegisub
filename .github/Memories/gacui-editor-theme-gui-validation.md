# 编辑器主题与 Restore

- 保留所有已保存颜色，包括旧白底黑字和 partial custom；不能根据 RGB 或 IsDefault() 猜用户意图。新 profile 的 dark defaults 归 Gac frontend defaults 层，不改 shared wx defaults 或创建通用主题服务。
- 专用 Restore Editor Theme Colors 只更新 Preferences pending／预览；Apply/OK 才保存，Cancel／关闭不持久化。主 editor 不是 pending live preview；全局 Restore 是独立 immediate reset/Flush，不能复用同一取消 oracle。
- EditorColorKeys／DarkEditorColors 集中维护编辑器颜色，既有 palette／option subscription 消费；caret 跟随 Normal，selection 使用 stock skin。不把只读预览或 runtime option 误称完整逐色编辑／系统主题切换。
- fixture 独立 seed；重启不再 reseed/Flush。配置 pending 阶段核对原字节，正常退出核对完整 typed 数据。等值颜色的 serializer 拼写规范化应在 seed 侧处理，不忽略配置分支求绿。
- 直接修改 document 后，先通过 RefreshAfterAutomation 投射真实 body，再建立 timing draft／owner 基线；分派 app/options 前检查实际 owner／enabled 并标记 in-flight，避免 nested timer 重入。
- Options 可读 ASS &HAABBGGRR，但共享 Flush 的 GetRgbFormatted 只保存 RGB。任意 alpha 的普通退出无损持久化尚不能宣称支持；pending alpha 正例不能证明重启。
- BMP 文件结构／RGB 集合不等于全部角色像素验收；真实滚动、render、allocation 和代表性图像检查各自报告。bound Clicked／WM_CLOSE 不等于物理鼠标。

通用桌面、HTTP、等待及退出证据见[自动化边界](gacui-automation-boundaries.md)。实现见[配色记录](../../docs/gacui-editor-colors.md)，实际 GUI 场景与失败见[Restore 验收](../../docs/gacui-editor-theme-gui-acceptance.md)。