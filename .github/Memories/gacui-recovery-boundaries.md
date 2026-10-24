# 自动保存副本发现与恢复

- recovery 是普通 replacement 消费者，不是新 writer/adoption owner。先选候选再 dirty prompt；picker 取消不启动 loader、不 flush draft、不更新 MRU，交付 owned path 前核对 lifetime/revision/path 并释放 pending gate。
- 可发现格式不等于可写：periodic copy 为 ASS；original-copy catalog 识别 ASS/SRT/TTXT/TXT/SUB，实际自动原始备份仍取决于 CanSave。TXT 不支持直接保存，带 tag 的 MicroDVD 可能不满足继承检查；手写 fixture 不证明 writer 产出。
- discovery 冻结当前 ?script／目录 resolver；空设置沿用 writer fallback。目录是快照，不是 watcher；按 raw basename 分组，不猜源身份，同 path/category 去重而不同 category 保留。
- 文件名时间须完整、calendar-valid 且可由本地时间表示，不能只用 mktime 正规化验证。无效时用 mtime，同时间确定性排序；缺目录视为空，其他 I/O 错误保持可见。测试比较固定文件名时间时也固定 mtime，不用 now-minus-duration 漂移基线。
- 采用被选副本的实际路径，不猜原文件、不自动覆盖原件或禁用正常备份。crash-format fixture 不是 crash writer 执行证据。
- periodic writer 可先发布旧 committed revision；等完整最终内容收据，保留中间副本，以完整候选 inventory 建版本 oracle。
- MRU manager 的默认内存值不表示已创建文件；未发生改变前保留真实文件缺失／原字节，不为方便断言 seed 或强制 Flush。

源码：[恢复发现](../../src/ui/gacui/editor_window.cpp)的 OpenAutosave、[保存资格](../../src/ui/gacui/subtitle_document.cpp)的 CanSave。
普通接入见[intake](gacui-intake-acceptance-boundaries.md)，真实控件／取消等待见[自动化边界](gacui-automation-boundaries.md)，完整场景见[恢复记录](../../docs/gacui-autosave-recovery.md)。