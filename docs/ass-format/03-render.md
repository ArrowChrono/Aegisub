# 03 · 从事件到像素

[目录](README.md) · [标签参数表](02-tags.md) · [实验与优化](05-validation.md)

## 1. 一帧的执行顺序

下图是建议的分层。xy 有可复用的字幕对象，libass 会在产生事件图像后修正碰撞位置，实际调用顺序不同。

```mermaid
flowchart TD
  A[按时间选事件并确定读序] --> B[加载事件样式和 Effect]
  B --> C[按源码顺序求当前时刻的标签状态]
  C --> D[文字塑形与绘图路径度量]
  D --> E[换行和行框对齐]
  E --> F[定位和旋转中心]
  F --> G[路径变换与描边]
  G --> H[光栅化和模糊]
  H --> I[裁剪与颜色覆盖]
  I --> J[按层和读序合成]
```

**xy** [ParseScript](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3111-L3163) 把 100 ns 时间戳除以 10000 取整数毫秒，查活动段，取 layer/readorder 排序。每事件设相对时间 $t=now-Start$ 和时长 $D=End-Start$。先 [ParseEffect、解析片段、生成行](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2871-L2998)，再 [定位、淡入淡出、碰撞](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3164-L3271)。

**libass** [ass_render_frame](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L3370-L3429) 收集当前事件图像，排序后按层处理碰撞并串联。单事件见 [塑形到定位](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L2826-L2900)。播放器应按 PTS 采样，不能用帧计数累加一个取整的帧周期。每帧从基准或等价的不可变快照重算，拖动时间轴和顺播应产生相同的标签值。碰撞历史另测。

## 2. 脚本、布局、目标三个空间

共同约定为左上原点、X 向右、Y 向下。记脚本 PlayRes 为 $P$，布局参考尺寸为 $L$，视频内容矩形尺寸为 $V$，内容左上偏移为 $o$。以下按轴计算，先假设无额外播放器缩放、黑边和字体覆盖。

$$s_i=L_i/P_i,\qquad u_i=V_i/L_i,\qquad x_{out,i}=o_i+u_i(s_i x_i)$$

虽然理想点坐标可约掉 $L$，字形度量、取整、透视、模糊和不随脚本缩放的描边都可能在中间空间计算。不能删掉布局阶段。

|属性|xy 的计算位置|libass 对照|
|---|---|---|
|布局尺寸|LayoutRes 两轴均正则覆盖 original_video_size|优先 LayoutRes，再取 storage size，缺失时结合 PAR、内容尺寸和 PlayRes 回退|
|位置、边距|先乘相应的 $s_i$，布局常用每像素 8 单位，再乘目标比例 $u_i$|映射到内容矩形；用户边距设置可能为非显式排版选择 fit 区域|
|文字|字号乘 $s_y$，字距乘 $s_x$，还要乘 64 进入路径度量。另有可选 PAR 补偿|按屏幕比例初始化字号；有 LayoutRes 时从显示宽高比除以布局宽高比重算横向 PAR|
|描边、阴影|SBAS=yes 先乘 $s_i$，no 先乘 1，再进入目标变换|分别取 screen_scale 或 blur_scale。在上述简化条件下约为 $V_i/P_i$ 或 $V_i/L_i$|
|高斯模糊|强度和 target scale 传入滤波器，不能照搬描边开关|blur_scale 根据内容与布局尺寸计算，另有半径变换和量化|

参考 [xy 选择布局](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3339-L3370)、[Init](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1855-L1876)、[脚本比例](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2871-L2915)、[单位换算](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2953-L2989)、[libass 比例](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L1008-L1068)、[PAR](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L3076-L3092)、[模糊量化](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L2514-L2524)。

**算例**：PlayRes 640×360、LayoutRes 1280×720、内容 1920×1080。`\pos(100,80)` 先到 (200,160) 再到 (300,240)。`\bord2` 在 yes 下约 6 输出像素，no 下约 3。若布局改成 1920×1080，位置不变，no 下约 2。这个实验能分离布局选错和坐标映射错误。

**非方形像素**：以 720×576 存储、1024×576 显示为例，若布局取存储尺寸，横向目标比例为 $1024/720$。测试正圆、正方形和文字各一组。若只有文字变宽，检查字体 PAR 补偿是否与最终视频拉伸重复。记录宿主提供的是存储尺寸、裁剪后内容还是已拉伸画布。

## 3. 动画是有顺序的属性计算

对 `\t(t1,t2,a,tags)`，在正常递增区间内令

$$k=\left(\mathrm{clamp}\left(\frac{t-t_1}{t_2-t_1},0,1\right)\right)^a,\qquad v'=v+(v_{target}-v)k$$

- 时间小于起点取源值，到达终点取目标值。先做分支再做除法。xy [CalcAnimation](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2854-L2869) 在差值绝对值小于 0.0001 时直接返回目标。libass [变换分支](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L670-L728) 将权重传给内部标签。颜色拆通道处理，不能对整个打包整数做浮点插值。
- 例 `\bord2\t(0,1000,\bord6)\t(0,1000,\bord10)` 在 500 ms 时，先得到 4，再从 4 到 10 得 7。交换两个变换得到 6。末尾再加 `\bord1` 则结果恒为 1。不能把每个变换都绑定到初始样式，也不能以上帧结果为起点。
- `\t(0,1000,2,\fscx200)` 从 100 开始，半程为 125。若内部有 `\clip(...)`，把带括号的内层标签放末尾，否则 [括号规则](04-mod.md) 会改变后续标签作用域。
- `\move` 线性插值，与 t 的指数无关。两实现交换逆序时间，两端时间都非正时覆盖全事件。$t\le t_1$ 取起点，之后若 $t\ge t_2$ 取终点。相同时刻在该毫秒仍取起点。xy 先把端点转成布局子像素整数再插值截断，libass 在此阶段保留双精度。见 [xy](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3172-L3207)、[libass](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L489-L535)。
- `\fade(a,b,c,t1,t2,t3,t4)` 先保持 a，第一段线性到 b，中间保持 b，第二段到 c，之后保持 c。`\fad(i,o)` 相当于透明度序列 255、0、255 和时间 0、i、$D-o$、D。推荐 $i+o\le D$。重叠时按实际分支优先级测试。透明度不直接相加，见第 7 节。

## 4. 选字、塑形、换行与碰撞

### 文字度量

**xy** 见 [创建字体](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L93-L134) 与 [CText](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L646-L727)。GDI 的 GetTextExtentPoint32W 与 TextOutW 产生度量及路径。常规零字距可以整段处理，非零字距分支逐个 WCHAR 测量并累加字距。这会改变连字、组合字符、代理对和复杂文字的表现。兼容模式应保留片段边界和相同的测量策略。测量与绘制走不同分段会导致每字累积偏移。

**libass** 见 [ass_shaper_shape](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_shaper.c#L947-L1006)、[重排](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_shaper.c#L1088-L1127)。按方向、字体和脚本等切分，区分简单与复杂塑形，使用 FreeType 字形、FriBidi 双向处理及复杂模式的 HarfBuzz。先初排与换行，算卡拉 OK 分界，再视觉重排、对齐、计算包围框、应用基线剪切。实现时保存字符到字簇及字形的双向映射，编辑器选区不能按视觉字形数切分 UTF-8。

**共同测试**：同一字体文件与字面索引，测 `AV`、`ffi`、组合重音、阿拉伯语混数字、CJK 和非 BMP 字符。分别改变字距、样式块边界和缺字。记录选中的字体、advance、bearing、ascent、descent 与墨迹框。排版用前进量，裁剪脏区用实际墨迹加滤波外扩，两者不可混用。

### 换行

可用宽度先扣除左右边距。显式换行切段，空行也应保留行高。行内按最大上升和下降量组织基线，单个词的绘制 Y 偏移包含「行上升量减词上升量」。

- xy [GetWrapWidth / GetNextLine](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1420-L1510) 对 0 和 3 取剩余行宽 $W$、限宽 $M>0$。正常正宽时先估 $w=\lfloor W/(\lfloor W/M\rfloor+1)\rfloor$，累加能装下的词直到达到目标，代码有严格小于限宽的比较。3 在余下内容能容纳末词等条件下再减去该词。1 直接用限宽，2 放宽到 INT_MAX。必须测试刚好等宽、超长单词及负字距。
- libass [初次断行](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L1736-L1816) 后 [再平衡](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L1817-L1930)，尝试把上一行末词移到下一行以减少宽差，硬换行不参加。0 和 3 不能保证与 xy 同一断点；1 不做该再平衡。以空格分隔的长句和无空格 CJK 分测，并记录 Unicode 断行选项。

### 锚点与避碰

先得到未旋转的块宽高 $w,h$。锚点 $p$ 来自 pos、move 或对齐与边距。左中右分别减 $0,w/2,w$，上中下分别减 $0,h/2,h$ 得块左上。xy 显式定位居中用整数 `(extent+1)/2`。旋转中心未指定时取放置后对齐点，指定 org 则用固定画布点。移动物体带固定 org 时，每帧相对原点都会变，不能只平移旧位图。

xy [AllocRect](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1605-L1652) 复用已分配的段和事件位置，只与同层矩形相交时移动。底部向上避让，中部和顶部向下。Reverse 仍有 TODO。显式位置、显式原点或标记为 m_fAnimated 的行跳过该分配，详见 [调用条件](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3250-L3270)。libass [fix_collisions](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L3202-L3302) 在同层事件图像上处理；pos、move、org、t 会影响 detect_collisions。不能笼统把所有含时间参数的行都取消避碰。

## 5. 局部路径、旋转和投影

标签书写顺序决定最终属性。几何计算使用固定矩阵次序。例如同一片段的 `\frz30\frx20` 和 `\frx20\frz30` 给出相同角度集合，不能按出现次序即时旋转轮廓。

**xy 精确复现入口**为 [CWord::Transform](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L419-L550)。下式沿用它的局部路径坐标和相对原点，不能直接输入脚本像素。令 $a,b$ 为百分比除以 100，$f,g$ 为 fax、fay，$O$ 为已换算的相对旋转中心，$u$ 为目标比例。$C_i,S_i$ 是各轴角的余弦、正弦。

$$X=a(x+fy)-O_x/u_x,\quad Y=b(y+gx)-O_y/u_y$$
$$A=C_zX+S_zY,\quad B=-S_zX+C_zY$$
$$U=C_yA+S_yS_xB,\quad V=C_xB,\quad Z=\max(1000,20000+S_yA-C_yS_xB)$$
$$x'=O_x+20000u_xU/Z,\qquad y'=O_y+20000u_yV/Z$$

即两轴剪切缩放、移至相对中心、Z 后 X 后 Y、透视除法并加回原点。末尾还有加 0.5 转整数的细节，特定缩放配置下另有整像素对齐分支。20000 和 1000 是这条内部路径的常量，不能照搬到以脚本单位建模的相机。用零角恒等、单轴 90 度、远 org 和接近投影下限分别测试。

**关键不一致**：xy 先变换轮廓，再按给定半径扩宽扫描区，透视不会让远端描边自然变细。libass 将描边轮廓也带入投影，见 [矩阵及描边参数](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L1350-L1475)、[双轮廓变换](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L1555-L1565)。对照斜立文字的近边和远边。此差异与 SBAS 的分辨率换算是两个问题。

## 6. 扫描、扩边、模糊和裁剪

1. xy [扫描转换](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/Rasterizer.cpp#L3254-L3358) 将直线、三次贝塞尔和 B 样条转换成有向边，遇新 m 和末尾补闭合。按子扫描线排序交点，绕数从 0 变非零时开区间，回到 0 时闭区间。反向内环能挖孔，同向重叠不应按奇偶规则挖空。
2. [扩边](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/Rasterizer.cpp#L3369-L3388) 使用横纵半径，保留主体和扩宽区域。纯横向扩边时 xy 连续调用两次 OverlapRegion，源码注明只调用一次会有伪影。优化此分支前单测 `\xbord4\ybord0` 的细笔画和接缝。[光栅化](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/Rasterizer.cpp#L789-L883) 将带子像素相位的区间转换成覆盖率。完整外扩区与仅描边环用途不同，半透明主体若直接叠在实心描边上会变色。
3. xy [模糊门槛](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/Rasterizer.cpp#L884-L894) 在 be 非正且 Gaussian 强度不超过 0.333333 时跳过；[Blur](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/Rasterizer.cpp#L1044-L1084) 两者都启用时先 Gaussian 后 Be。为滤波保留外沿。先用紧裁剪截断输入再卷积会导致人为暗边。libass 参看 [位图处理](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_bitmap.c) 和 [高斯实现](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_blur.c)。
4. 矩形 clip 在画布空间，与物体的 pos 或 org 分离。iclip 可把可见域拆成互不重叠的上、下、左、右区域。矢量 clip 独立光栅化为覆盖遮罩；反选取补，和字形覆盖率相乘。见 [xy clipper](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L953-L1042)、[反向裁剪分派](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3516-L3562)、[合成遮罩](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/Rasterizer.cpp#L1889-L1960)。

## 7. 着色、卡拉 OK 与输出

- 每事件保持阴影、描边、主体的绘制顺序，不能在所有事件间全局按材质重排。xy [PaintAll](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1214-L1350) 构造绘制项，[分组提交](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/draw_item.cpp#L185-L266)。libass [render_text](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L820-L879) 分三轮输出。样式 3 用框代替普通轮廓，libass 样式 4 另有事件背景，普通阴影路径跳过它。
- `\k` 在音节开始由次色切主色，`\ko` 开始前还抑制描边，`\kf` 和 `\K` 在持续时间内扫过。`{\k20}A{\kt80\kf40}B` 中 B 在 800–1200 ms 扫色。xy 按词处理，libass [使用音节中可见字形的位置和 advance](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L1025-L1108)。两边在 Z 角取余后严格位于 90 与 270 度之间时有反向和换色处理。测正负角及边界，避免假定视觉方向总与字符顺序相同。
- 设通道透明度 A、淡化透明度 F、归一化覆盖率 M、裁剪覆盖率 C。理想源不透明度 $q=MC(1-A/255)(1-F/255)$。例如 A 和 F 都为 128，满覆盖的不透明度约 24.8%。xy 阴影先反转透明度再 MulDiv，主体和描边先修正透明度再反转，见 [取整路径](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1254-L1317)。像素对齐要复刻每步量化。
- 对不透明背景，普通 source-over 为 $RGB_{out}=q RGB_{src}+(1-q)RGB_{dst}$。若目标有 alpha，使用预乘色 $C'_o=C'_s+(1-q)C'_d$ 和 $A_o=q+(1-q)A_d$。避免重复预乘。libass 的 [ASS_Image](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass.h) 是有 stride、目标位置、覆盖率位图及 RRGGBBAA 颜色的链表，最低字节仍表示透明度。逐行只读有效宽度，保留链表顺序。比较渲染器时先比遮罩，再在同一色域、矩阵、范围和采样规则下比较 RGB/YUV。
