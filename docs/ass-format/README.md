# ASS 实现手册

以 **Cyberbeing/xy-VSFilter** 为默认兼容目标，逐项对照 **libass 0.17.5**。VSFilterMod 需要显式选择。新建文件采用 v4.00+。维护旧文件时先确定原作者的播放环境，再决定哪些行为需要复现。

|要解决的问题|入口|
|---|---|
|如何读写完整文件、处理错列、时间和字体附件？|[01 文件与编辑器](01-format.md) · [事件边距样本](samples/margins.ass)|
|标签吃掉了多少字符、参数是否合法、重复时谁生效？|[02 标签语法与状态](02-tags.md)|
|同一行在给定时间如何变成像素？|[03 布局、动画与光栅化](03-render.md)|
|怎样识别 Mod 方言，哪些标签会误触标准指令？|[04 Mod 扩展与冲突](04-mod.md)|
|怎样定位差异、设计缓存和验证优化？|[05 对照实验与优化](05-validation.md) · [可播放样例](cases.ass)|
|哪些指令跨块、影响前文或先写生效？|[06 同行作用域与优先级](06-scope-and-precedence.md) · [样本](samples/scope.ass)|
|重置后从哪份样式取值，脚本头怎样参与？|[07 继承与重置](07-inheritance-and-reset.md) · [样本](samples/reset.ass)|
|换序、叠加动画或混合裁剪会怎样？|[08 标签组合](08-tag-interactions.md) · [样本](samples/order.ass)|
|错误值、缺参数是否占位？|[09 异常恢复](09-edge-cases.md) · [样本](samples/edge.ass)|
|如何落地为执行器并验证？|[10 状态机、八份样本索引与实测](10-state-machine.md)|
|Effect 列能写什么，怎样算滚动速度、窗口和渐隐？|[11 Effect 解析与渲染策略](11-event-effect.md) · [样本](samples/effects.ass)|

## 兼容性速查

|最容易误判的地方|xy 优先实现|libass 0.17.5 对照|
|---|---|---|
|[段与列](01-format.md)|按键和版本取固定列，识别 v4++|维护段状态、解释 Format，未识别 V4++ Styles|
|[默认描边单位](01-format.md)|缺头按 no|自定义格式和特定旧 FFmpeg 文件有例外|
|[文本扫描](02-tags.md)|支持部分 HTML，花括号先分块|保留 HTML 字面文本，支持反斜杠转义花括号|
|[选字](03-render.md)|GDI、Windows 字符集、非零字距分支|不同的字体回退与塑形路径，Encoding=-1 有特殊意义|
|[换行](03-render.md)|0 和 3 有不同的词宽选择逻辑|两个模式都尝试平衡行宽|
|[倾斜描边](03-render.md)|变换后扩边|描边轮廓也参与投影|
|[效果](01-format.md)|Banner 和 Scroll 有渐隐遮罩|忽略可选渐隐尺寸|
|[滤波](02-tags.md)|be 保留实数，Gaussian 有启用门槛|be 量化为整数，blur 有解析上限|
|[扩展误读](04-mod.md)|与 libass 都可能把 moves3 当 move、rnd 当 r|同样应在普通标签分派前识别方言|

## 证据边界

下文的「共同」指两份指定源码在所述条件下有相同语义，不能据此推断逐像素相同。「xy」「libass」「Mod」描述各自实现。「建议」「可移植」给出作者或工具应采用的约束，可能严于解析器。指定版本的预期来自源码与文档推导。[样例实测](05-validation.md) 使用了本机 FFmpeg 所带的较早版 libass，未做三个指定版本的逐像素对照。仓库分支、系统字体和播放器选项都可能改变结果。

- [xy 快照](https://github.com/Cyberbeing/xy-VSFilter/tree/532b756999bb1ee55afcc6631084ab70257831bd) 以独立 ASS 文件的 STS/RTS 路径为主。不要把 MPC-HC ISR、原版 VSFilter、XySubFilter 各入口的行为互相套用。
- [libass 发布说明](https://github.com/libass/libass/releases/tag/0.17.5) 与 [对应提交](https://github.com/libass/libass/tree/4a05d8127f525943ebf45fdc6497c9e665947f0d)。此版修正字簇上的 `\fay`、叠加 fade 时微小透明度变化的分段、样式 4 的框淡化，并过滤全透明输出。比较旧版时记录这些变量。
- [作者格式指南](https://github.com/libass/libass/wiki/ASS-File-Format-Guide) 和 [实现差异清单](https://github.com/libass/libass/wiki/Differences-between-Libass-and-VSFilters)，读取的 wiki Git 版本为 `b9a4d06bec60a947313cb4ed1cbd47732e86d436`。前者约束可移植文件，后者有跨分支和历史条目。具体版本以各章链接的代码为准。
- [AmusementClub/VSFilterMod](https://github.com/AmusementClub/VSFilterMod/tree/7a00567e4a49b6310691b9a6791646b2a018bfa2) 的 README 明确警告不要在通用软字幕中分发 Mod 标签。

建议让解析器同时输出原始文本跨度、带顺序的语义节点、按目标实现产生的诊断。编辑器改原文，渲染器读语义节点，比较工具记录两者间的映射。这样可以定位「同一个像素差异究竟来自哪一次解析或舍入」。
