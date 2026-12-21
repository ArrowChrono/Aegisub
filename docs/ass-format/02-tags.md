# 02 · Override 标签、值域与状态机

[目录](README.md) · [渲染顺序](03-render.md) · [Mod 冲突](04-mod.md)

## 1. 先分块，再解释参数

以 `A{注释\fs30\t(0,500,\bord4\1c&H0000FF&)}B\NC` 为例。先输出 A 和当时的样式快照，跳过块内「注释」，设置字号 30，建立一个含两个子操作的变换，再输出 B、硬换行和 C。变换的起点取执行到该处的属性值。编辑器还要保留「注释」、原始数字和括号跨度。

**xy 路径**见 [GetSubtitle](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2923-L2971)、[指令表](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1695-L1754)、[词法阶段](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2046-L2214)、[执行阶段](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2216-L2726)。**libass** 对照 [ass_parse_tags](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L282-L358) 与 [字符读取](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L1116-L1154)。

1. xy 找到 `{` 后取首个 `}`，没有闭合时走普通文本路径。完整块即使无已知标签也会被消费。块内从反斜杠起扫，到下一反斜杠、左括号或块尾为止。不要把普通注释内的反斜杠当作天然安全的文本。
2. xy 从最长已注册前缀向短匹配。libass 依靠有序前缀分支。例如先识别 `\fscx` 再考虑 `\fsc` 和 `\fs`。`\fnArial Black` 余串是家族名，`\rAlt` 是样式名，`\K` 与 `\k` 不同。禁止统一转小写。完全未命中可忽略，命中短前缀则可能改变状态。
3. 两者先解析括号参数，通常只读到第一个右括号。逗号分隔前置参数，见到反斜杠后将该参数剩余部分作为一串，内部逗号保留。xy 丢弃空项，随后才追加简单指令名后的值。严格写出拒绝空槽、缺括号与多余参数。兼容读取要保存实际消费边界。
4. xy 多处使用 `wcstol`、`wcstod`，数字前缀解析成功不等于整串合法。例 `\bord3px` 可读到 3，`\bord` 空值恢复样式，`\bordxyz` 非空但转换为 0。编辑器分别报「尾随字符」「恢复默认」「无有效数值」。限制十进制有限值、位数、坐标乘积、移位和分配量。不要模仿溢出或无限递归。
5. `\N` 强制换行，`\n` 在当前 q2 时换行、其他常用模式变普通空格，`\h` 变 U+00A0。xy [按片段替换](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1965-L2023)。libass 还把制表符转空格并支持 `\{`、`\}` 字面花括号。xy 先分块，不能依赖该转义。xy [处理部分 HTML](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2750-L2852)，包括 b、strong、i、em、u、s、font。libass ASS 路径会显示这些尖括号文本。xy 的 `</b>` 恢复原始字重，不等于弹出 HTML 嵌套栈。

## 2. 四组状态

完整的逐标签优先级见 [06](06-scope-and-precedence.md)，空参数和命名重置的来源见 [07](07-inheritance-and-reset.md)。

|状态|写入规则|例子|
|---|---|---|
|事件基准|由事件 Style 得到，保持只读|字号 40、描边 2，给空参数和重置使用|
|后续片段|按源码顺序更新，在文本或绘图开始时取快照|`{\bord4\xbord1}A{\bord2}B`，A 横 1 纵 4，B 两轴 2|
|整行|分别保存「已设置」标志、效果和裁剪。允许解析完再放置|`A{\an7\pos(10,20)}B` 对整行 AB 定位，不能在读到 A 时提交像素|
|扫描游标|绘图模式、基线、卡拉 OK 时间和换行模式|`\r` 不应重建整条事件或清除已选位置，也不要假定它结束 `\p1`|

`\r` 恢复事件样式，`\rAlt` 将片段样式切到 Alt，找不到时 xy 回原样式。不会清除已有文字。xy 的后续空值字段仍可从 `org` 读取，例如 `{\rAlt\fs}` 的字号回到事件基准。libass 会切换当前样式基准，同例字号取 Alt。对照 [重置入口](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L805-L815) 与 [重置字段](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L1075-L1113)。不要把一行压缩成「每个名字最后一个值」。

## 3. 常用及兼容标签全表

下表按 xy 的命令表分组。实数允许小数，整数写十进制。写出范围优先保证可移植性，未列硬上限的值不代表能无限分配。标记 **T** 表示两边都有对应的连续插值路径，整型和颜色还会量化。其余标签不要放入 `\t` 期待平滑变化。

### 字体与几何

|语法|写出值域与作用|解析细节|
|---|---|---|
|`\fn家族名`、`\feN`|非空家族名，字符集建议沿用样式 1|`\fn` 和 `\fn0` 复原。`\fe` 影响 xy 选字，避免在跨平台文件内切换|
|`\bN`|0 常规、1 粗体；显式字重常用 100–900|两者接受至少 100 的整数，其他值回退到样式；实际可用字重由字体决定|
|`\iN`、`\uN`、`\sN`|0 关、1 开，依次为斜体、下划线、删除线|无值或解析出的整数不在 0、1 时恢复样式。和样式行的 -1 区分|
|`\fsN`、`\fs+N`、`\fs-N` **T**|绝对正实数，建议结果不超过 511；带符号是相对变化|以当前字号乘 $1+N/10$（N 带符号）。40 经 `\fs+2` 成 48，随后 `\fs-2` 成 38.4。非正结果回退|
|`\fscxN`、`\fscyN` **T**|百分数，100 原大，负值截 0|独立改变横纵比例。裸 `\fsc` 恢复两轴；`\fsc150` 在这两个版本也走恢复分支，不能用作等比放大|
|`\fspN` **T**|有符号实数字距|负值可令字重叠，xy 非零字距还可能切换测量路径|
|`\frxN`、`\fryN`、`\frzN`、`\frN` **T**|有符号度数，fr 同 frz|角度可以超过一圈。按数值插值，350 到 10 不自动选最短路|
|`\faxN`、`\fayN` **T**|有符号无量纲剪切系数|不是角度。两个方向均读原坐标；变换矩阵见下一章|
|`\r`、`\rStyle`|恢复或切换样式|后续标签仍按顺序生效|

依据 [xy 字体和比例](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2400-L2510)、[libass 比例和字号](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L413-L489)、[开关与编码](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L825-L918)。

### 颜色、透明度与轮廓

|语法|作用与值域|边界行为|
|---|---|---|
|`\c`、`\1c`、`\2c`、`\3c`、`\4c` 后接 `&HBBGGRR&` **T**|主色、主色、次色、描边、阴影。每通道 0–255|只写 RGB，保留各自透明度。`\c&H0000FF&` 是红。空值按通道复原|
|`\alpha`、`\1a`、`\2a`、`\3a`、`\4a` 后接 `&HAA&` **T**|全部或单通道透明度 00–FF|`\alpha&HFF&\1a&H00&` 仅主色恢复不透明，反过来全部透明。事件 fade 另算|
|`\bordN`、`\xbordN`、`\ybordN` **T**|两轴或单轴非负实数|插值后负值截零。0 去相应描边，不等于透明描边|
|`\shadN`、`\xshadN`、`\yshadN` **T**|整体非负，单轴允许负实数|`\shad-2` 两轴截零，`\xshad-2` 向左。正 Y 向下|
|`\blurN` **T**|非负实数，高斯模糊|xy 解析截下界，光栅器另有启用阈值。libass 限 0–100|
|`\beN` **T**|建议小的非负整数，边缘模糊|xy 保留实数强度，libass 加 0.5 后转整数并限 0–127。不能直接换算成 blur|

依据 [xy 颜色和描边](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2225-L2326)、[轴向覆盖](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2685-L2722)、[libass 限幅](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L355-L433)、[blur 常量](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.h#L24)、[be 常量](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L32)。

### 整行控制与裁剪

|语法|参数和单位|冲突与优先级|
|---|---|---|
|`\anN`、`\aN`|an 从底到顶为 123、456、789。旧 a 从底到顶为 123、9/10/11、5/6/7|共用首次设置位。首个非法 an 也可能锁定原对齐。旧 4、8 有异常映射，不写出|
|`\qN`|0 智能偏上、1 尽量填满、2 禁自动换行、3 智能偏下|后写更新，越界恢复头设置。已消费的 `\n` 不会重新扫描。0/3 实际差异见下一章|
|`\pos(x,y)`、`\move(x1,y1,x2,y2[,t1,t2])`|有符号脚本坐标，可在画面外；整数毫秒相对事件起点|二者共用首次成功设置的位置。move 只能 4 或 6 项。重复定位无法串成折线|
|`\org(x,y)`|两个脚本坐标|首个有效值，独立于 pos。缺省用对齐锚点|
|`\fad(in,out)`、`\fade(a,b,c,t1,t2,t3,t4)`|时长或时刻均为事件内毫秒；透明度整数 0–255|共用首个有效效果。行中首次出现时 [xy 与 libass 的前文淡化范围不同](06-scope-and-precedence.md)。两份代码都将两个名字归并后按 2 或 7 项分支。写出仍需与名称相符|
|`\clip(x1,y1,x2,y2)`、`\iclip(…)` **T**|建议整数，左上到右下，后者保留矩形外|矩形可重写，更新反选标志。xy 各坐标先加 0.5 转整再缩放，负数尤其要测；libass 使用整数参数读取|
|`\clip([scale,]path)`、`\iclip([scale,]path)`|路径用下节语法，scale 正整数默认 1|首个满足项数的路径可在几何验证前占位，与矩形状态分存。不要依赖混用、反选叠加或路径动画|

依据 [xy 裁剪](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2328-L2359)、[定位](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2550-L2617)、[libass 行级状态](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L566-L752)。

### 时间与绘图游标

- `\t(tags)`、`\t(accel,tags)`、`\t(t1,t2,tags)`、`\t(t1,t2,accel,tags)`。时间为整数毫秒，建议 $0\le t_1<t_2\le D$，加速指数为正实数，默认 1。末项是一串带反斜杠的标签。省略时间覆盖整行，显式结束 0 也有「用整行时长」语义。xy 对 `\b` 等离散分支直接赋值，即使位于变换内部。不要用它们表示延迟开关。
- `\kN`、`\KN`、`\kfN`、`\koN` 设音节持续时间，`\ktN` 将游标改到相对事件起点的绝对时间。单位为百分秒，建议非负整数。两边普通时长缺参默认 100，kt 缺参默认 0。分别见 [xy](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2508-L2549) 与 [libass](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L837-L874)。
- `\pN` 正整数开启绘图，0 返回文本，负值按关闭处理。一个路径坐标单位对应 $2^{1-N}$ 个脚本单位。`\pboN` 调整绘图基线，xy 读有符号整数，libass 读实数。建议保持较小的正绘图级别，xy 使用移位求分母，不能对任意输入直接移位。矢量 clip 使用自身 scale，不继承 p。

|路径命令|读法|
|---|---|
|`m x y`、`n x y`|移到新点，m 闭合前轮廓，n 不主动闭合。xy 要求首个有效图形从 m 开始|
|`l x y …`|每对坐标一条直线|
|`b x1 y1 x2 y2 x3 y3 …`|每三点一段三次贝塞尔曲线，前两点控制、第三点终点|
|`s x1 y1 x2 y2 x3 y3 …`|由当前点加至少三点开始均匀三次 B 样条，更多点延长|
|`p x y …`、`c`|追加样条控制点、闭合样条。这里没有反斜杠，与绘图开关、颜色标签不同|

例 `{\an7\pos(20,30)\p2\bord0\shad0}m 0 0 l 200 0 200 100 0 100{\p0}` 的原始路径宽 100、高 50 脚本单位。坐标相对绘图局部空间，矢量裁剪则用画布坐标。编辑器应检查点对完整性、曲线分组和轮廓方向，保留无法解释的尾串。见 [xy CPolygon](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L764-L900)、[libass 分词](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_drawing.c#L175-L245) 与 [建轮廓](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_drawing.c#L314-L390)。
