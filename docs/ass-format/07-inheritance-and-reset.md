# 07 · 从 Script Info 到空参数与重置

[目录](README.md) · [作用域](06-scope-and-precedence.md) · [R 系列样本](samples/reset.ass)

## 1. 每个字段分别找来源

以下按文件输入、无宿主强制覆盖。E 表示 Dialogue 声明的样式，A 表示最近一次重置选中的样式，W 表示逐指令修改中的片段状态。初始三者内容相同。实现时保留样式身份与原始引用，避免把 W 写回共享样式表。

|最终读取项|来源顺序与读取阶段|
|---|---|
|坐标、布局、单位|Script Info 的 PlayRes、LayoutRes 和宿主尺寸决定比例。`\pos`、`\move` 改锚点，`\r` 不改变坐标系。SBAS 对样式和行内提供的描边、阴影都生效|
|换行|WrapStyle 初始化，Banner 可设 2，随后 `\q` 更新。空 q 或超范围整数回脚本 WrapStyle，`\r` 不改。`\qbad` 非空且解析成 0 时会按 0 处理|
|对齐|初始取 E.Alignment。首次 a/an 才显式写入。`\rAlt` 本身不改已选对齐。非法值的回退见 R12|
|边距|Dialogue 三个非零字段逐个优先；零值各自查样式。xy 和 Mod 查 E，libass 在排版时查最后的 A。左右边距还参与可用宽度计算，显式 pos 不一定消除换行差异|
|颜色和透明度|每个样式色提供 RGB、AA 两部分，行内按字段更新。事件 fade 是合成时额外因子。改变主色不清主色透明度|
|字体、字距、旋转、缩放、描边与阴影|每次重置用目标样式初始化 W，普通标签修改 W。裸字段恢复来源在两实现间有差异，见下表|
|Layer、起止时间、读序、Effect|事件所有，重置不改。Banner/Scroll 在解析正文前建立；其运动与 pos 是不同状态，参见 [08](08-tag-interactions.md)|
|绘图与音节时钟|事件开始初始化，由 p、pbo、各类 k 更新，不从样式读取|

**查找差异**：xy 文件路径会 [处理未知事件样式](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/STS.cpp#L2193-L2234)，[GetStyle](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/STS.cpp#L2529-L2554) 还可使用宿主强制默认样式。RTS 在 [PAR 补偿后复制 orgstss](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2879-L2909)。命名 r 直接查样式表，不能假设与 E 同名就一定经过完全相同的宿主处理。libass [事件样式查找](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_utils.c#L253-L273) 去前导星号并归一化 Default 大小写，而 [命名重置](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L261-L275) 从后向前严格匹配。缺失的命名样式会传 NULL，回到事件声明样式。测试未知样式时应让 E 与 Default 区别明显。

## 2. 空参数、零和重置

|写法|xy|libass 0.17.5|
|---|---|---|
|`\rAlt`|将 Alt 复制给 W，保留 orgstss|同时更新当前 style 的有效副本及 W|
|`\r` 或未找到的 `\rMissing`|W 回 E|A 和 W 回 E，再考虑选择性覆盖|
|裸 `\fs`、`\fn`、`\fe`、`\b`、`\i`、`\u`、`\s`、`\fsp`、`\frz`|对应项取 E|对应项取 A|
|裸 `\bord`、`\shad`、各单轴形式、`\fscx`、`\fscy`、`\fsc`|从 E 恢复相应轴|从 A 恢复相应轴|
|裸颜色、单路 alpha、整体 alpha|从 E 恢复指定部分，其他部分不变|从 A 恢复指定部分，其他部分不变|
|裸 `\frx`、`\fry`、`\fax`、`\fay`、`\be`、`\blur`|读 org 对应值，常规 v4+ 通常为 0|这些空指令设 0。完整 r 还会读 style.Blur，宿主覆盖时可有差别|
|`\bord0`、`\shad0`、`\fsp0`|显式 0，不能归一化为裸参数|同左|
|`\fs0`、`\fs-10`|正常静态字号结果非正，回 E|回 A。动画中先算当前值再判断|
|`\q`、`\p`、`\pbo`、`\kt`|依次回 WrapStyle、关绘图、基线清零、时间置零|同类语义，均不走样式回退|

依据 [xy 样式赋值](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2414-L2507)、[xy r 与 shad](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2618-L2636)、[libass 切换有效样式](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L906-L1005)、[重置范围](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L1075-L1153)、[字号和描边](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L436-L489)、[颜色和 r](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L749-L812)。Mod [r 分支](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3589-L3594) 沿用 org；其 fsc 带值时另有语义。

## 3. 跟踪同一条事件

[R01](samples/reset.ass#L19) 的 E 为 Default，字号 40、白色、描边 2、对齐 2、边距 30/30/24。Alt 为 64、黄色、描边 5、对齐 7、边距 120/80/90。

```ass
{\fs30}A{\rAlt}B{\fs}C{\r}D
```

|消费位置|xy 字号 / 主色|libass 字号 / 主色|说明|
|---|---|---|---|
|A|30 白|30 白|局部字号|
|B|64 黄|64 黄|完整命名重置|
|C|40 黄|64 黄|只恢复字号，颜色仍黄|
|D|40 白|40 白|完整事件重置|

将 C 前的裸 fs 改成 `\fs40` 可以固定此次字号，但 E 改为 48 时就无法继续继承。编辑器应在 UI 中区分「继承」「显式值」「恢复指令」，并显示来源样式。

|ID / 起秒|对照判据|
|---|---|
|R02 / 2|A 字号 30、描边 1、蓝色。B 连续裸 fs、bord、c，xy 为 40/2/白，libass 为 64/5/黄。C 两边回 E|
|R03 / 4|未知命名重置不保留 Alt。A 黄，B、C 白|
|R04 / 6|只有 `\rAlt`，仍按初始 2 底中对齐。xy/Mod 继承 E 边距；libass 用 Alt 边距，中心向右 20，底边上移 66 脚本单位|
|R05 / 8|同一文字末尾追加 `\r`，已有字形仍是 Alt，libass 的最终边距回 E，xy 无该边距变化|
|R06 / 10|事件边距 60/0/36，xy 合并为 60/30/36，libass 为 60/80/36|
|R07 / 12|首个 an7 锁定左上，rAlt 后 an3 无效。比较两套左、上边距|
|R08 / 14|q0 跨 rAlt 保留，裸 q 回 WrapStyle 2。结果两行 `A BC DE` 和 `F`|
|R09 / 16|r 后仍按 p1 解释矩形，pbo10 保留，p0 后才绘制 TXT|
|R10 / 18|kt80、kf60 跨 r，KARA 从视频 18.8 到 19.4 秒扫色|
|R11 / 20|rAlt 不清矩形裁剪和位置，文字只能出现在 x 为 [80,150) 的区域|
|R12 / 22|rAlt 后非法 an0 先占位，xy 回 E 的 2，libass 回 A 的 7，后续 an5 无效|

关键读取点见 [xy 合并边距](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2975-L2990)、[Mod 合并边距](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L4046-L4067)、[libass 排版前读取](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L2842-L2858)、[libass 对齐锁](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L584-L605)。

## 4. 成对头部试验

[header-yes.ass](samples/header-yes.ass) 和 [header-no.ass](samples/header-no.ass) 的样式和事件完全一致。前者 WrapStyle=2、SBAS=yes，后者 0、no。每个场景只观察其中一个因素；若测像素级差异，先将另一个头统一。用 640×360 输出，PlayRes 同输出，LayoutRes 1280×720。

|ID / 起秒|yes|no|
|---|---|---|
|H01 / 0|三行 A、BC DE、F|一行 A BC DE F|
|H02 / 2|bord6，理论外扩 6|理论外扩 3|
|H03 / 4|末尾 bord0，100×50 主体|同左|
|H04 / 6|裸 bord 回样式 2，理论外扩 2|样式仍为 2，换算后外扩 1|
|H05 / 8|行尾 q1，已读长句自动换行|同左|
|H06 / 10|行尾 q2，长句右端越界|同左|

外扩指直边中部的理想距离，受实际像素覆盖阈值影响。若 no 和 yes 完全同宽，先检查是否支持 LayoutRes、宿主是否另设布局尺寸和强制样式。旧版实测见 [10](10-state-machine.md)。
