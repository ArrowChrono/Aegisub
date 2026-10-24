# 自动保存副本发现与恢复

- recovery 引用[普通接入](gacui-intake-acceptance-boundaries.md#请求与发布)的 owner／门禁。独有顺序为候选 picker→dirty prompt：picker 取消不启动 loader、不 flush draft、不动 MRU，确认后交付 owned path。
- periodic copy 为 ASS，original-copy catalog 识别 ASS/SRT/TTXT/TXT/SUB；实际原始备份仍取决于 CanSave。TXT 不直接保存，带 tag 的 MicroDVD 可能不满足继承检查；手写 fixture 不证明 writer 产出。
- discovery 冻结当前 ?script／目录 resolver，空设置沿 writer fallback；目录为快照不是 watcher。按 raw basename 分组，不猜源身份，同 path/category 去重，不同 category 保留。
- 文件名时间须完整、calendar-valid 且本地时间可表示，不能只用 mktime 正规化验证；无效时用 mtime，同时间确定排序。缺目录为空，其他 I/O 错误可见；fixture 固定 mtime，不用 now-minus-duration 漂移基线。
- 采用被选副本实际路径，不猜原文件／覆盖原件／禁备份；crash-format fixture 不是 crash writer 执行证据。
- periodic writer 可先发布旧 committed revision；等完整最终内容收据，保留中间副本，按完整候选 inventory 建版本 oracle。

MRU 文件与配置验证只在[配置与结果](gacui-automation-boundaries.md#配置与结果)定义。
源码：[OpenAutosave](../../src/ui/gacui/editor_window.cpp)、[CanSave](../../src/ui/gacui/subtitle_document.cpp)。完整场景见[恢复记录](../../docs/gacui-autosave-recovery.md)。