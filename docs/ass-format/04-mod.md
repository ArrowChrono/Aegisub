# 04 · VSFilterMod 方言与破坏性差异

[目录](README.md) · [标准标签](02-tags.md) · [测试场景](05-validation.md)

本章限 [AmusementClub 快照](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/README.md)。以启用 `_VSMOD` 的解析路径为主，Lua 另受 `_LUA` 控制。该分支还继承了部分不受 Mod 宏控制的功能。检测到扩展时要求显式选择预览方言，保留原稿，通用软字幕另行导出。

## 1. 优先排查会改变已有语义的写法

|输入|xy / libass 0.17.5|此 Mod 分支|建议|
|---|---|---|---|
|`\fsc150`|恢复样式 X、Y 比例|两轴设 150%，支持实数及动画|按目标改写为 `\fscx150\fscy150`；只在确认原意为缩放时改|
|`\fs32.8\fscx99.5`|读实数|此处走十进制整数转换，取 32、99；带符号相对字号也有此差异|做小数精度诊断，别以为所有分支都用同一转换器|
|`\pos(10,20,3)`|参数个数不符，不会正常设位置|占用移动槽并给片段设深度|不能直接删 z 并宣称视觉一致|
|`\org(x1,y1,x2,y2[,t1,t2])`|只接受两项|旋转中心可移动，接受 4 或 6 项|用时间采样烘焙或保留 Mod 依赖|
|`\t(0,2000,\clip(0,0,640,360)\fscx200)`|在 clip 右括号截断，后面的缩放落到变换外|按深度读完，缩放仍在变换中|若想同时动画，写 `\t(0,2000,\fscx200\clip(0,0,640,360))`，让内层右括号后只剩右括号|
|`\be1.8`|xy 保留实数，libass 取近似整数 2|Mod 目标先按整数读为 1|只写整数或重新比较遮罩|

证据链为 [Mod 括号深度](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2419-L2465)、[Mod 缩放](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3136-L3208)、[pos](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3511-L3544)、[org](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3471-L3492)、[be](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2938-L2948)，对照 [xy 首个右括号](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2079-L2138)、[xy 比例](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2451-L2500)、[libass 参数分割](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L309-L354)。

### 未知标签也可能有副作用

xy 最长已知前缀、libass 有序匹配都可能只识别扩展名的一部分。下表给出按这两个解析器推导的风险。仅在识别完整扩展语法后才能决定如何降级。

|原文|可能被消费为|可观察后果|
|---|---|---|
|`\bord8\rnd2`|`\r` 加样式名 nd2|查不到样式时复原，前面的描边消失|
|`\frz45\frs20`|`\fr` 加 s20|数值前缀无效，Z 角可能归零|
|`\fs60\fsvp5`、`\fshp3`|`\fs` 加非数值|字号回到基准|
|`\b1\blendadd`|`\b` 加 lendadd|可能取消粗体|
|`\moves3(0,0,50,100,200,100)`|`\move` 加六项|第三点的两个坐标被当成时间，画出直线，还可能抢占后面的 pos|
|`\movevc(0,0,40,0)`|四项 `\move`|本应平移遮罩，却可能移动整行|

参看 [Mod 前缀次序](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2524-L2672)、[xy 匹配](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2129-L2208)、[libass move](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L489-L531)。不要指望在同一个块里追加标准标签就能兜底。尤其是已被占用的行级槽不会被后面的正确值覆盖。

## 2. 扩展标签表

以下方括号表示可选部分，N 为数值，i 代表通道编号 1、2、3、4。括号内空项可能被丢弃，因此不允许用空逗号占位。内部倍率用于复刻实现，并非写入文件前应手动乘的倍数。

### 几何、间距和滤波

|标签|输入、换算与语义|代码|
|---|---|---|
|`\fsvpN`、`\fshpN`|有符号实数，分别为纵向和横向附加间距，内部乘 8，能插值。注意正文名称 fsvp 的字母次序|[赋值](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3173-L3187)|
|`\frsN`|字形自身方向，度数乘 10，区别于绕行原点的 frz|[解析](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3108-L3116)、[字形](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L702-L735)|
|`\zN`、`\orthoN`|深度为有符号实数乘 80；正交投影开关 0/1，其他值回样式。后者直接赋值|[状态](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3702-L3715)、[投影路径](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L606-L660)|
|`\distort(x1,y1,x2,y2,x3,y3)`|至少六项，用前三对。轮廓框归一化到 u、v，固定零角，另三角做双线性变形。`(1,0,1,1,0,1)` 是恒等参数。空参不会关闭|[解析](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3036-L3053)、[标量变换](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L575-L624)|
|`\xblurN`、`\yblurN`|非负实数，各轴高斯强度，负值截零。该分支的 `\blur` 同时改两轴。两个轴标签位于宏外，在本手册指定 xy 与 libass 中均无同名分支|[两轴](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2915-L2927)、[单轴](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3686-L3701)|

### 运动与随机性

|标签|语义|实现限制|
|---|---|---|
|`\mover(x1,y1,x2,y2,a1,a2,r1,r2[,t1,t2])`|两中心之间直线移动，同时插值角度和半径，叠加 $(r\cos a,-r\sin a)$。角度写度|8 或 10 项。起止半径分别按横、纵比例换算，非等比布局需单测|
|`\moves3(x1,y1,x2,y2,x3,y3[,t1,t2])`|二次贝塞尔，第二点控制|6 或 8 项|
|`\moves4(x1,y1,x2,y2,x3,y3,x4,y4[,t1,t2])`|三次贝塞尔，中间两点控制|8 或 10 项|
|`\movevc(x1,y1[,x2,y2[,t1,t2]])`|移动矢量裁剪，2 项固定偏移，4/6 项插值|独立 EF_VECTCLP，需提供矢量遮罩。六项时间有下述比例问题|
|`\rndN`、`\rndxN`、`\rndyN`、`\rndzN`、`\rndsS`|前三轴一起或分别设路径点扰动，强度乘 8，正值才产生偏移。S 按十六进制解析|`\rnds10` 表示十进制 16。固定种子时不应假设每帧换随机轮廓|
|`\jitter(left,right,up,down[,period[,seed]])`|四向位移取整数绝对值乘 8，周期毫秒乘 10000，十进制种子|至少四项。getOffset 用传入时间除周期分段，零周期被替换为内部单位 1。取模令正方向上界不含端点|

前三种曲线与 pos/move 争用 EF_MOVE，时间可选，通常覆盖全事件。源码见 [解析与槽位](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3334-L3437)、[运动求值](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L4273-L4389)、[裁剪运动](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L4492-L4524)、[随机点](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3557-L3588)、[jitter](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3215-L3240)、[偏移计算](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/STS.cpp#L4252-L4266)。随机路径调用 srand/rand，跨线程或跨运行库比较应记录随机序列，不能只比种子。

**特别注意时间换算**：此版 movevc 把 t1、t2 分别乘 scalex、scaley；移动 org 还各乘 8。随后 [org 求值](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L4390-L4424) 和裁剪求值直接与 m_time 比。例，两轴比例为 1，org 传入 100、200 则存入 800、1600。此为源码分支推导，尚无该构建的播放实测。建议分开提供「忠实复现」与「按毫秒重新导出」并提示作者。

### 材质和外部能力

- `\1vc(c1,c2,c3,c4)` 到 `\4vc`、`\1va(a1,a2,a3,a4)` 到 `\4va`。颜色 `&HBBGGRR&`，透明度 `&HAA&`，至少四项，读取前四项。按 [取色函数](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/STS.cpp#L4131-L4154) 的内部归一化 $x,y$，依序权重为 $(1-x)y,xy,(1-x)(1-y),x(1-y)$。先用四种纯色确定实际位图 Y 方向。主次色模式联动，首次进入渐变时从现值补另一属性，见 [初始化](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2808-L2868)。
- `\1img(file[,xoff,yoff])` 到 `\4img`。PNG 纹理，整数偏移，代码注释的第四个角度参数在[该分支](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2744-L2806)未消费。非动画时才查缓存或加载，动画内更新偏移。图片和渐变复用同一模式字段。普通非动画 `\1c` 会退出该层渐变模式，`\1a` 会更新角透明度和图像 alpha 但不清模式，见 [颜色与透明度](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2676-L2743)。`\r` 恢复片段样式，不撤销先前事件运动。
- `\blendadd` 等混合方式，名称有 `over`、`add`、`sub`、`mult`、`scr`、`diff`、`rsub`、`isub`。还接受短数字串强转枚举，写出优先使用已知名称。见 [分派](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3716-L3735) 和 [枚举](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/STS.h#L82-L92)。背景参与运算，不能仅靠改变字幕 RGB 等价转换。
- `\lua(func,…)` 需 Lua 构建。还存在[先查同名全局函数](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2466-L2523)再匹配内置标签的路径。即使文件中没有 lua 字样也不能推断安全。见 [显式调用](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3273-L3331)。新编辑器默认只保存并标记脚本节点，不执行不可信字幕指令；图片限用户授权的资源目录，限制尺寸和解码总量。

### VSFilterMod 2.5.2.7 的两项只读边界

2026-12-29 结束本轮方言核对。[110 项对照](../ass-language.md#evidence-limits-by-target)中，108 项可判定影响。以下两项保留原文和来源，影响未知，不能据此自动改写。识别出标签或复现单个画面都不足以判定其一般语义。

**脚本调用（`lua/*`）。** 显式调用和同名全局函数拦截都可能改变输出。离线分析不执行脚本，受影响字段保留 `unsupported_renderer_script`。复查时只用自建函数。历史对照把事件设为 1000–3000 ms，时长不符返回字号 30，否则以事件内 1000 ms 为界从 60 切换到 70。在视频时刻 1500、1999、2000、2500、1500 ms，重新打开及复用实例都依次匹配 60、60、70、70、60。libass 与 pinterf 均保持 40。这组结果只验证了该函数的相对时钟和回跳行为。

**三参数定位（`pos/3`）。** 首个 `\pos(x,y,z)` 可占用定位槽，片段深度可单独判定。屏幕坐标保留 `mod_position_projection`，不能把声明的 XY、原点或后续两参数定位当成可靠落点。复查可用 2 秒事件、`\an7`、零描边和阴影、32×24 绘图及 `\pos(0,120,0)`。四个独立进程在 0 ms 均匹配 `\pos(120,0)`，500 ms 首个蓝色通道非零像素的 Y 却依次为 0、48、48、0。仅加载这一条并直接取 500 ms 首帧，另四个进程得到 0、0、20、0。

[三参数解析](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3510-L3544)只写 `param[0..3]`，而 `param[0]` 为零时[线性求值](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L4234-L4388)还读取 `param[4]`。尚未确认该二进制中第五项的实际取值来源。复查时固定构建、画布和时间，保留逐进程像素对照，并分别检查[位置与深度](../../tests/tests/ass_semantics.cpp#L2302)和[两项未知原因](../../tests/smoke/verify_ass_evidence.py#L113)。

## 3. 导出决策

1. 建立完整的 Mod 语法树，并在副本上用 xy 的消费规则复扫。并列显示同一跨度的两种解释，优先报告位置、重置、动画作用域和资源依赖。
2. 能精确改写的比例等转换为标准指令。曲线可按帧采样为分段 move，先评估最大屏幕误差。拆事件会重新起算 fade、t、卡拉 OK 和碰撞，每段要重建局部时间及起始状态。
3. 依赖背景的混合、图片、脚本或随机路径没有通用无损转写。保留工程源，发布独立简化稿或在目标环境预渲染。导出报告列出被舍弃的效果与对应时间段。
