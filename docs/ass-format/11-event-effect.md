# 11 · Events 的 Effect 列：解析、滚动与兼容策略

[目录](README.md) · [事件十列](01-format.md#L70) · [定位优先级](08-tag-interactions.md#L61) · [18 条可播放样本](samples/effects.ass#L19)

## 1. 这一列可以写什么

在 v4+ 文件中，Effect 是第九列，位于 MarginV 和 Text 之间。它属于整条事件，在解析正文的第一个 override block 前读取。留空时仍要写两个相邻的逗号。参数用 ASCII 分号，不能用逗号。`Comment:` 可保存同样的字段，但不进入绘制。以下三条是独立写法。

```ass
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:00.00,0:00:08.00,Default,,0,0,0,,Static
Dialogue: 0,0:00:08.00,0:00:16.00,Default,,0,0,0,Banner;10;1,Left to right
Dialogue: 0,0:00:16.00,0:00:20.00,Default,,0,0,0,Scroll up;40;300;10,Credits\NSecond line
```

|Effect 原文|行为|可移植写出策略|
|---|---|---|
|空串|不建立传统滚动效果|普通事件首选，仍可使用正文标签|
|`Banner;delay`|从右向左横滚，初始换行模式为 2|方向默认 0，省略时不带末尾分号|
|`Banner;delay;lefttoright`|方向 1 从左向右，0 从右向左|只写 0 或 1|
|`Scroll up;y1;y2;delay`|从下往上，初始块顶在下边界|按上界、下界、延迟顺序填写|
|`Scroll down;y1;y2;delay`|从上往下，初始块底在上边界|同上。不要通过交换上下界反转方向|
|`Banner;delay;lefttoright;fadeawaywidth`|xy / Mod 左右边缘渐隐|仅目标支持时写。要用默认方向也必须补 0|
|`Scroll up;y1;y2;delay;fadeawayheight`、`Scroll down;y1;y2;delay;fadeawayheight`|xy / Mod 滚动窗口上下边缘渐隐|libass 0.17.5 忽略最后一项|
|`Karaoke`、`karaoke`、`template syl`、`code once`、自定义标记|本章三条渲染路径均没有对应传统效果分支|保存原串，供编辑器或外部脚本处理。音节效果由正文 `\k`、`\kf`、`\ko` 等触发|

[格式指南 Effects](https://github.com/libass/libass/wiki/ASS-File-Format-Guide#effects) 区分「未知名称」与「已知名称但参数错误」。前者可以作为元数据，后者应修复。专用编辑器标记一旦被插件处理，可能产生新的 Dialogue；单纯预览原文件不会自动执行这些脚本。

### 参数类型、单位和边界

|字段|必填性与写出范围|读取和显示策略|
|---|---|---|
|delay|必填，十进制整数 **1–100**，含两端|名义上每移动一脚本单位所需的毫秒数。越小越快。没有「省略就用 1」的通用规则。实际按布局尺寸量化，见第 3 节|
|lefttoright|可选，整数 0 或 1，默认 0|三者对成功读入的非零方向均按向右处理。2、-1 等只作兼容输入|
|y1、y2|必填，脚本 Y 坐标整数。普通画内窗口建议 $0\le y_1<y_2\le PlayResY$|三者会把反序值排成小到大。相等时普通正裁剪窗口为空。负值和画外坐标不等于「取默认值」|
|fadeawaywidth|可选，默认 0；建议非负整数，单位为脚本 X|0 关闭。为避免两端重叠，建议不超过 PlayResX 的一半|
|fadeawayheight|可选，默认 0；建议非负整数，单位为脚本 Y|0 关闭。为避免重叠，建议不超过窗口高度的一半|

1–100 是作者指南约束。三份代码没有把输入 delay 强行截到 100。边界坐标和渐隐尺寸也没有指南规定的四位数上限。上述半宽、半高是排版建议。不要将负渐隐、超大数字、缩放后越界的值交给分配器或滤波器。持续时间完全由 Start/End 给出，Effect 不会自动把一趟滚动压缩到事件时长。

## 2. 解析分歧和错误恢复

**xy 优先路径**：独立文件 [STS 取列](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/STS.cpp#L1466-L1486) 后，取 Effect 和 Text 中较短者的长度比较两者前缀。相同则清空 Effect。例，Effect 为 `Banner;10`、正文恰为 `Banner` 时，即使效果本身合法也会消失。Mod [有同类逻辑](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/STS.cpp#L1964-L1985)。此结论限定于这条文件入口，不推广到解复用器直接送入的事件。

[xy ParseEffect](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1915-L1963) 去掉起始空白，取截至首个分号的名称，忽略大小写比较。Banner 使用 `%d;%d;%d`，至少成功转换 1 项；Scroll 使用 `%d;%d;%d;%d`，至少成功转换 3 项。扫描遇到不匹配就停，不会为了下一项盲目跨过错误。未读到的可选变量初始为零。[Mod](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2113-L2165) 采用相同基本策略。

[libass 0.17.5](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L923-L1013) 在字段分词后以区分大小写的 `strncmp` 检查含分号的前缀。逐个找分号，最多四次，每次把后缀交给 atoi。计数是找到的分号数，空项和非数字项也能贡献一项 0。不要复用 override 标签会丢空参数的分割器。

|输入|xy / Mod|libass 0.17.5|
|---|---|---|
|`banner;10`|识别并向左滚动|未知名称，不滚动|
|`Banner ;10`|分号前多空格，名称不匹配|同左|
|`Banner`|缺名称后的分号，无效果|同左|
|`Banner;` 或 `Banner;bad`|首个整数失败，无效果|已有一个分号，延迟按 0 进入最小步长分支|
|`Banner;10;;80`|方向扫描失败，仍按 10 向左，无渐隐|空方向为 0，忽略额外渐隐。不能把 80 前移为方向|
|`Banner;10 ;1`|10 后的空格阻断字面分号匹配，向左|仍能找到下一分号，方向 1 向右|
|`Banner;10;80`|80 占方向，向右，无渐隐|同左|
|`Scroll up;40;300`|缺 delay，无效果|只有两项，无效果|
|`Scroll up;40;300;`|第三个整数失败，无效果|第三项为 0，启用快速上滚|
|`Scroll up;10;40;300`|窗口 10–40，delay=300。不会猜测作者把 delay 写在第一位|同左|
|`Banner;10;1;30;extra`|接受已读的三项，尾部不再消费|按前两项运动，不支持渐隐|

**编辑器建议**：保留原串、空项和未消费的尾部，单独产出规范诊断和目标解析值。有效的已有元数据不要在保存时清空。避免自动修正大小写令原本静止的字幕开始滚动。已知名下多余参数、缺必填项、方向非法、尾随分号都应可定位到原始字段。

## 3. 速度、位置与结束条件

记局部时间 $t=now-Start$，单位毫秒。沿运动轴取 $s=LayoutRes/PlayRes$，缺 LayoutRes 时按 [布局回退](03-render.md) 选择实际参考尺寸。横滚取 X 比例，纵滚取 Y 比例。xy 每个布局像素用 8 个子像素。

$$d=\operatorname{trunc}(\max(delay/s,1)),\qquad D_8=\operatorname{trunc}(8t/d)$$

$d$ 是每个布局像素的整数毫秒延迟。xy 用 $D_8$ 直接计算布局位置。libass 先算同样的 $d$，再折回脚本单位 $D_{script}=t/(d\,s)$，到后续阶段映射为输出像素。取整发生的阶段不同，不能要求每个子像素一致。

- 等比例时 delay=10 对应每秒 100 布局像素。delay=0 或负值进入最小延迟 1，不代表静止；delay=200 则每秒 5 像素。
- 例如横向 PlayRes=640、LayoutRes=1280，delay=5。先除以 2 得 2.5，再截成 2。局部 1000 ms 位移为 500 布局像素，即 250 脚本单位。直接用原始 delay 会算成 200，滚动时间越长偏差越大。

下表全部用同一套布局子像素单位。$W$ 为布局宽，$w,h$ 为排版得到的块宽高，$T,B$ 是排序后的上下边界分别乘 $8s_y$ 再截整。公式描述布局框，不包括阴影、模糊外扩和字形边距。

|效果|每帧覆盖的坐标|另一轴|
|---|---|---|
|Banner 向左|$left=W-D_8$|保留普通排版或 pos/move 的 Y|
|Banner 向右|$left=-w+D_8$|同上|
|Scroll up|$top=B-D_8$|保留普通排版或 pos/move 的 X|
|Scroll down|$top=T+D_8-h$|同上|

xy 见 [每帧定位和裁剪](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3231-L3261)，libass 对照 [设备空间定位](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L2876-L2928)。Mod 在 [RelativeTo=1](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L4455-L4489) 时横向使用视频矩形左右边，纵向另加视频顶偏移。黑边环境要单测。

**时长估算**：完整横滚一趟约需 $(W+w)d/8$ 毫秒，纵滚约需 $(B-T+h)d/8$ 毫秒。等比例 640 宽、100 宽图块、delay=10 需要 7400 ms；只给 4000 ms 将在画内结束。窗口 40–300、高 50 的图块同速需要 3100 ms，超过该时间即使事件仍活动也可能看不到任何像素。不会自动循环。若字号被 t 改变，向右和向下的起始偏移还依赖当帧块尺寸。

## 4. 与行内标签、裁剪和碰撞的组合

1. 初始化头部 WrapStyle，读 Effect，随后扫描 Text。Banner 设 q2，后写 `\q1` 可改，裸 `\q` 回到头部，`\N` 仍强制换行。Scroll 不自动设 q2。`\r` 不清滚动。见 [xy 初始化](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2904-L2934) 与 [libass 初始化](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L1118-L1153)。
2. 正常排版并应用 pos/move，再按上表接管单轴。首次 pos/move 的占位规则仍在。Banner 横向入口取布局左右边界，不取 MarginL/R；边距仍可能影响换行和另一轴。`\org` 固定旋转中心不会取消滚动。两类滚动绕过正常碰撞避让。
3. 普通正矩形 clip 与滚动窗口相交。xy Scroll 用 `(bound8+4)>>3` 转成整像素裁剪边界。libass [映射后收紧上下限](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L2950-L2986)。反矩形要保持分支次序，xy 先更新裁剪矩形，再 [分成外部四块](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3516-L3554)。不能把「窗口与反选结果求交」当成所有实现的统一规则。
4. xy 的 [CreateClippers](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1507-L1534) 有渐隐时复用现有矢量遮罩，否则建立全屏遮罩。Banner 沿左右两端、Scroll 沿窗口上下两端改变覆盖率。`\fad` / `\fade` 则随时间改变透明度，两者可以叠加。libass 不实现 fadeaway，仍执行滚动、窗口裁剪和时间淡化。
5. 缓存时复用静态字形和局部覆盖图，逐帧更新位移及与固定窗口的交集。把渐隐烘到随文字移动的纹理上会让亮度梯度跟着字走。跳转时从局部时间重算位移，不累加上帧的舍入值。

### xy 渐隐计算

[横向](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1044-L1072) 或 [纵向](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1073-L1122) 先把输入宽高按脚本到布局比例截整，再按布局到目标比例截整得 $n$。对正尺寸取步长 $\lfloor16384/n\rfloor$。低坐标一侧系数从 0 递增，高坐标一侧从 16384 递减，每步执行 `mask = (mask * coefficient) >> 14`。两侧重叠时会先后相乘，末像素不一定恰为零。Mod 参见 [遮罩实现](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L1767-L1878)。

新实现应在两次量化后检查尺寸，零宽关闭或报告精度损失，禁止除零。渐隐区域还须裁到目标缓冲区。面向 libass 导出时，可将效果烘焙或在报告中列出丢失的渐隐；不要用整行的 fad 替代空间渐隐。

## 5. 样本与验收

[effects.ass](samples/effects.ass) 总长 72 秒，每条 4 秒。除 FX1、FX2、FX18 使用文字外，其余是无描边的 100×50 白矩形。下表为 640×360、同尺寸布局下的源码预期，采样时间是**视频绝对秒数**。部分事件故意含非法值。

|ID / 采样秒|测试项|预期|
|---|---|---|
|FX1 / 1，FX2 / 5|文字与 pos|Banner 保留 Y=80，Scroll up 保留 X=120，字形墨迹可内缩|
|FX3 / 9，FX4 / 13|省略方向和方向 1|左上分别 (540,80)、(0,80)|
|FX5 / 17，FX6 / 21|向下与反序窗口向上|左上分别 (120,90)、(120,200)|
|FX7 / 24.5，FX8 / 28.5|渐隐宽 80、高 60|取 (620,100)、(130,280)，对比 FX3 的 8.5 秒和 FX6 的 20.5 秒。xy 应减弱，libass 仍满亮|
|FX9 / 33|Scroll down 与正 clip|可见区域 [140,180) × [110,135)，宽 40 高 25|
|FX10 / 37|Banner 与四秒 move|横滚接管 X=540，move 的 Y 从 80 到 240，此时为 120|
|FX11 / 41|小写 banner|xy 横滚到 (540,80)，libass 保留 (120,80)|
|FX12 / 44.5|`Banner;bad;1`|xy 静止在 (120,80)，libass 从左向右快速移到 (400,80)|
|FX13 / 49|缺 delay 的 Scroll|均未建立滚动，保留 (120,80)|
|FX14 / 52.5|延迟 0|左上 (140,80)，53 秒已经移出|
|FX15 / 57|`Karaoke`|普通静止矩形，无自动音节处理|
|FX16 / 61|上下界同为 40|普通裁剪区域为空|
|FX17 / 65|方向 2|按非零向右，左上 (0,80)|
|FX18 / 69|正文恰为 Banner|xy 文件入口清空效果，文字静止底中；libass 横滚|

```sh
ffmpeg -hide_banner -f lavfi -i "color=black:s=640x360:r=4:d=72" -vf "ass=samples/effects.ass,bbox=min_val=24" -an -f null -
```

[本机旧版 libass](10-state-machine.md) 共加载 18 条，输出 288 帧。上述矩形位置与 libass 的预期一致。FX7、FX8 及两个对照点用灰度原始帧读取均为 255。FX18 在 69 秒的可见框从 x=542 开始，符合滚动路径。未用指定三份二进制实测；xy 渐隐、Mod 视频偏移和 0.17.5 取整仍按固定源码推导。
