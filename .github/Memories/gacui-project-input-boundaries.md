# 单项目多输入

- 多操作数按 wx 式聚合字幕、音视频、timecodes／keyframes 到同一项目；不隐含目录递归、多文档或 bitmap 能力。
- 无标志单一已识别非 Matroska 媒体走聚合，MKV/MKA 保持字幕轨道读取；MKS／文本／未知输入走普通 reader／错误边界。多操作数和 drop 按每类首项分类，不以容器推断唯一资源种类。
- --media 显式选择恰好一个已识别媒体，含 MKV video／MKA audio；profile/UI 前验证数量／资格。-- 只结束选项解析。
- 分类不改 active reader，拥有规范化路径并保留字幕候选顺序／重复，每媒体／timeline 类最多一项；header probe 不是 body 读取成功。字幕目的地先明确候选，再交对应消费者。
- 主字幕消费者见[普通接入](gacui-intake-acceptance-boundaries.md)；副字幕是请求拥有的只读发布，不走主字幕 dirty／备份／history／Subtitle MRU，不猜轨道 0。
- 字幕取消／失败不抑制独立显式媒体，owner 过期则终止旧请求，不将媒体附到新文档。
- 显式媒体融入 associated-file 状态机：匹配 video 接受后接 timeline，显式 audio 优先；video 失败不能将其 timeline／副字幕绑定旧 provider。
- aggregate reservation 不阻塞所等待的 post-open 工作，资源 reservation 与交互门禁分开；普通 subtitle worker 期间拒绝 aggregate，不先发布 generation/path，阻塞输入不重放。
- 同步媒体刷新可早于 automation owner 建立或晚于退休；busy 查询反映真实生命周期，不用全局初始化屏障制造恢复协议。
- MicroDVD subtitle-first FPS 来自当时 video；post-open matrix 可合法增加 Undo，Save As 不清历史，重启重新采用才重置。
- 媒体独立可绘制而 primary subtitle readiness=false。副字幕须有独立 source/video/open/timing/frame 及 paired upload/draw；主副 pane 的实际 allocation 各自核对，采用[呈现与几何](gacui-automation-boundaries.md#呈现与几何)的方法。
- Resources teardown 分别证明取消／join、旧 completion 拒绝和 owner 释放；factory 过期不证明私有 pending document 已销毁。

源码：[workspace_input](../../src/ui/gacui/workspace_input.cpp)、[startup](../../src/ui/gacui/main.cpp)。
证据：[聚合](../../docs/gacui-project-input.md)、[单媒体 CLI](../../docs/gacui-sole-media-cli.md)、[Matroska 媒体](../../docs/gacui-matroska-media-cli.md)、[副字幕生命周期](../../docs/gacui-detached-secondary-lifecycle.md)、[FILE-06](../../docs/gacui-file06-closeout.md)、[canvas](../../docs/gacui-video-canvas-layout.md)。