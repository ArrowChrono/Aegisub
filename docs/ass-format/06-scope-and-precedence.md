# 06 · 同行作用域与优先级

[目录](README.md) · [S 系列样本](samples/scope.ass) · [继承](07-inheritance-and-reset.md) · [组合](08-tag-interactions.md)

**先分清三种边界。** 本章「行」指一条 Dialogue，包括其中所有 `\N` 产生的视觉行。「块」指一对 `{…}`。「片段」指带着当时的状态交给下游的文字或路径。`}` 只结束指令扫描，普通标签没有在右花括号自动恢复的规则。`{}`、`{note}` 和 `\N` 都不会弹出上一份样式。作用域和优先级是两个独立问题，整行状态既有先写赢，也有后写赢。

## 1. xy 全部 54 个注册名按写入目标分类

按正常 v4+、有效初始对齐、无宿主强制覆盖分析。表中「后写」限于所写字段，不能追改已生成的片段。「首次」跨越整条事件的所有块。数字范围见 [02](02-tags.md)。

|标签|何时生效|重复及交叉写入|裸 `\r` 的作用|
|---|---|---|---|
|`\an` `\a`|整行，含前文|首次解析锁定，共用对齐；超范围也可能占位|不解锁|
|`\pos` `\move`|整行|共用 EF_MOVE，首次满足参数个数并建效果者生效|不清|
|`\org`|整行，包括先前已带旋转的文字|独立 EF_ORG，首个两参形式；不抢位置|不清|
|`\fad` `\fade`|xy 整行，libass 注意下文|共用 EF_FADE，首个 2 或 7 项形式|不清|
|`\clip` `\iclip` 四参|整行|同一个矩形及反选位，后写更新；动画用当前矩形插值|不清|
|同名路径形式|整行|首个 1 或 2 项占据矢量遮罩，后续路径不能顶替；独立于矩形|不清|
|`\q`|读到 `\n` 时看当前值，自动断行看最终值|后写，空参回头部 WrapStyle|不清|
|`\fn` `\fe` `\b` `\i` `\u` `\s`|后续片段|各写各的，后写覆盖。字体选择可能同时依赖多项|恢复事件样式|
|`\fs` `\fsp`|后续片段|绝对值覆盖，带符号 fs 读取当时字号；fsp 独立|恢复|
|`\fscx` `\fscy` `\fsc`|后续片段|单轴后写；xy 的 fsc 同时恢复两轴|恢复|
|`\fr` `\frz` `\frx` `\fry` `\fax` `\fay`|后续轮廓|fr 与 frz 共用 Z，其他按轴独立。矩阵顺序固定|恢复，Z 回样式 Angle|
|`\bord` `\xbord` `\ybord`|后续片段|bord 同写 X、Y，单轴只改一个|恢复|
|`\shad` `\xshad` `\yshad`|后续片段|shad 同写两轴，单轴可写负值|恢复|
|`\blur` `\be`|后续片段|各自后写，两种滤波可并存|恢复|
|`\c` `\1c` `\2c` `\3c` `\4c`|后续片段|c 与 1c 共用主色，按通道后写，保留透明度|恢复|
|`\alpha` `\1a` `\2a` `\3a` `\4a`|后续片段|alpha 广播四路，其余按通道后写，保留 RGB|恢复通道值，保留 fade|
|`\p` `\pbo`|下一个非标签片段|分别设置解释模式、绘图基线，后写；p0 不清 pbo|均保留|
|`\k` `\K` `\kf` `\ko` `\kt`|音节游标|前四者推进时间，K 同 kf，kt 跳到绝对时刻|不重置时钟|
|`\r`|从当前位置替换片段样式|连续重置取最后一次，命名样式的空参来源见 [07](07-inheritance-and-reset.md)|回事件样式|
|`\t`|执行末项子指令时使用该次时间权重|依次求值，结果写回属性；子指令可触及整行状态|清当前样式结果，保留已经产生的整行副作用|

源码分工见 [xy 注册与分类](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1695-L1819)、[按序执行](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2216-L2726)、[块间保留状态](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2904-L2989) 和 [libass 扫描](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L2051-L2169)。Mod 沿用许多相同槽位，但额外标签与扩展参数会抢占位置，见 [04](04-mod.md)。

**真正局部的东西**包括当前块文本范围、该条指令的参数列表和正常 `\t` 内的插值权重。`{\t(\fs80)\bord6}` 后面的 bord 不带 t 权重；但 fs 在该帧算出的值仍传给后续块。xy 的 [缓存](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2728-L2748) 按块文本保存指令列表，每次仍传入当前 style、org 和 sub 执行。没有「仅在这一对花括号内部显示」的普通样式标签。需要短暂变色时显式写回原通道；若已有其他局部格式，整套 `\r` 会一并抹掉。

## 2. 可播放对照

[S01–S12](samples/scope.ass#L19) 每段两秒，从零开始。左列为视频绝对时间，事件时间均重新从零计算。

|ID / 起秒|观察结果与原因|
|---|---|
|S01 / 0|A 字号 20，B、C、D 和下一视觉行 E 都是 60。空块和注释不复原|
|S02 / 2|前两个块之间没有文本，A、B 都用 60；裸 fs 使 C 回 40|
|S03 / 4|A 已经读出，后置 an7 和 pos 仍令 ABC 整块以 (80,80) 左上定位。后置 an3、第二个 pos 无效|
|S04 / 6|move 先占位，跨 r 仍有效。7 秒时 AB 锚点 (240,80)，第二个位置不接管|
|S05 / 8|用首个 org (80,80) 旋转，第二个 (300,200) 不生效。对调两个 org 可见整体位移|
|S06 / 10|头部 WrapStyle=2。依次得到三行 `A`、`BC DE`、`F`。最后裸 q 恢复头值|
|S07 / 12|两行 `A`、`BC D`。最后 q0 不会把首个软换行变回空格|
|S08 / 14|路径已读完，尾块仍裁出 [140,220) × [120,160)。删除「没有后续文本」的块会出错|
|S09 / 16|中途 fad 且 B 换字号，详见下节。r 后的 C 仍受淡化状态影响|
|S10 / 18|起首 fad 生效，后面的常显 fade 不能替换。18 秒起点全透明|
|S11 / 20|只用 fad 分隔两个同样式字形，专门检测是否产生新的合成分段|
|S12 / 22|新事件 NEXT 回到底部居中，字号 40，未继承上一事件的 pos、fade|

## 3. 首次占位不等于对前文生效

**xy** 在 [标签阶段](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2371-L2400) 建立事件效果，[ParseScript](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3209-L3236) 求出一个 alpha，[PaintAll](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1254-L1317) 将它应用到各词。S09、S10、S11 在各自事件起点都应全透明。

**libass 0.17.5** 在 [读取首个 fade](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L622-L656) 后，[每个字形复制当时的 fade](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L2137-L2156)。S09 的 A 已取 0，B 改字号强制新段，B、C 在起点透明。另一个细节是 [新段判定](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L2008-L2045) 比较颜色、字号等但没有单独比较 fade，而 [合成](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L2455-L2504) 取段首 fade。S11 若 A、B 保持同一段，两字可能都沿用 A 的值。对照时要记录 starts_new_run，不能从标签唯一性推断像素结果。不要把旧 libass 的结果外推到此处。

**Mod** 同样有 [EF_FADE 唯一槽](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3055-L3084) 和 [整行计算](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L4424-L4454)。纹理与渐变的额外透明度见 [04](04-mod.md)。跨实现写出时始终把淡化放在首个可见字符之前。

## 4. 「文字没变」也有布局副作用

xy 在判断参数前先更新 [m_hard_position_level](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2220-L2229)。clip、iclip、move、org、pbo、pos、p 为 HARD；剪切、旋转、缩放、字距、字号及卡拉 OK 为 SOFT。该值取累积最大值，`\r` 不降级。两种非零等级都进入 [可移动性判断](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3423-L3439) 和 [黑边处理](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3487-L3514)。这与 [碰撞分配条件](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3253-L3265) 是不同判断。例如删掉 `\fs40` 即使字号仍为 40，也可能改变带黑边时的放置。

libass 有独立的 [硬覆盖预扫描](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L1156-L1177)，用于 [选择性样式覆盖](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L906-L946)。它只看部分前缀，连 `\pos()` 都可能影响分类，后续仍允许正确的 pos 占位。测试时把样式覆盖、黑边和碰撞分别开关。
