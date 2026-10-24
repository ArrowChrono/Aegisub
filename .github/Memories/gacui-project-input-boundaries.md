# 单项目多输入

- 多操作数不是多文档 owner：当前按 wx 式把字幕、音视频、timecodes／keyframes 聚合到同一项目。目录递归、多文档和 bitmap 能力不能从“多输入完成”推导。
- 未带标志的单一已识别非 Matroska 媒体走聚合；MKV/MKA 保持普通字幕轨道读取，MKS／文本／未知输入保留普通 reader／错误边界。多操作数和 drop 仍按每类首项分类，不做“容器只有一种资源”的推断。
- --media 是恰好一个已识别媒体操作数的显式选择，含 MKV video／MKA audio；在 profile/UI 前验证数量和资格。-- 只结束选项解析，不跳过文件识别或 provider 错误。
- 分类不改变 active reader；拥有规范化路径，字幕候选保留顺序和重复，每种媒体／timeline 最多选一项。header probe 不是 body 读取成功。
- 主字幕复用普通 replacement；副字幕是请求拥有的只读发布，不走主字幕 dirty、备份、history 或 Subtitle MRU。主副目的地与选择收据必须明确，不猜轨道 0。
- 字幕取消／失败不抑制独立显式媒体；owner 已过期则终止整个旧请求，不把其媒体附到新文档。
- 显式媒体接入真实 associated-file 状态机；匹配 video 接受后再接 timeline，显式 audio 优先。新 video 失败不能把其 timeline／副字幕绑定到旧 provider。
- aggregate reservation 不能阻塞其等待的 post-open 工作；将资源 reservation 与本地交互门禁分开。普通 subtitle worker 期间拒绝新 aggregate，且不先发布 generation/path；阻塞输入不重放。
- construction／teardown 的同步媒体刷新可能早于 automation owner 建立或晚于其退休；busy 查询须反映实际生命周期，不能用初始化全局屏障制造额外恢复协议。
- MicroDVD 的 subtitle-first FPS 快照来自当时 video，不是稍后聚合的视频。普通 adoption 后的 matrix 发布可产生合法 Undo；Save As 不清历史，重启重新采用才重置。
- 媒体独立可实际绘制且 primary subtitle readiness=false；副字幕对象存在也不代表已呈现。主副 pane 分别核对 source/video/open/timing/frame、upload/draw 和实际可见 allocation，重挂不能借另一个 host 的几何。
- Resources teardown 的取消／join、旧 completion 拒绝与 owner 释放分别验证；factory 过期不证明它内部私有 pending document 已销毁。

普通 reader/adoption 见[接入边界](gacui-intake-acceptance-boundaries.md)，GUI 等待／呈现／helper 复用见[自动化边界](gacui-automation-boundaries.md)。
实现：[workspace_input](../../src/ui/gacui/workspace_input.cpp)、[startup](../../src/ui/gacui/main.cpp)。
证据：[聚合](../../docs/gacui-project-input.md)、[单媒体 CLI](../../docs/gacui-sole-media-cli.md)、[Matroska 显式媒体](../../docs/gacui-matroska-media-cli.md)、[副字幕生命周期](../../docs/gacui-detached-secondary-lifecycle.md)、[FILE-06 收口](../../docs/gacui-file06-closeout.md)、[canvas 布局](../../docs/gacui-video-canvas-layout.md)。历史能力通过不认证后来的共享编辑器或 daily 合并组合。