# 08 · 标签组合与顺序依赖

[目录](README.md) · [order.ass](samples/order.ass#L19) · [异常恢复](09-edge-cases.md)

以下是 O 系列每两秒一组的判据。所有时间戳为视频时间。测试先读属性，后比像素；黑色描边在黑底可能不可见。可用中灰背景观察描边和阴影。

## 1. 先找共同写入的字段

|ID / 起秒|A 的操作与结果|B 的操作与结果|
|---|---|---|
|O01 / 0|`\bord8\xbord1` 写成 X=1、Y=8|`\xbord1\bord8` 写成 X=8、Y=8|
|O02 / 2|`\alpha&HFF&\1a&H00&` 只有主色不透明|倒序时四路全透明。B 仍参与排版，C 经 r 恢复全部样式|
|O03 / 4|`\fs20\fs+5` 得 30|注意 B 继承 A 的 30，先相对加到 45，再被绝对 20 覆盖|
|O04 / 6|7 秒，描边从 2 先向 6 走一半得 4，再向 10 走一半得 7|先向 10 得 6，再向 6 仍为 6|
|O05 / 8|`\t(0,2000,\fs80)\fs20` 的动画结果被静态 20 覆盖|先 fs20 再 t，9 秒为 50|
|O06 / 10|11 秒，A 从 20 向 80 得 50；B 经 r 回 40|后面的 C 再从 40 向 80 得 60。既有 A 不会被 r 追改|

**可推广到其他字段**：`\fr20\frz50` 的 Z 是 50；`\c&H0000FF&\1c&HFF0000&` 最终主色是蓝；`\xshad-4\shad3` 两轴为 3，倒序则为 -4 和 3。`\1a` 与 `\1c` 在标准普通赋值时写不同字节，`\be` 与 `\blur` 写不同滤波参数。即使两条指令互不覆盖，也要按 [固定几何和滤波管线](03-render.md) 绘制。Mod 材质模式有额外副作用。

xy 的 [两轴赋值](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2290-L2325)、[单轴赋值](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2684-L2722) 和 libass [颜色、透明度操作](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L139-L177) 说明为什么去重键不能只取标签拼写。做自动整理时必须证明中间没有文本、相对值、动画或其他读取，且删除不会改变事件分类。

## 2. 裁剪有两个独立状态

O07–O09 共用画布上 [80,280) × [80,160) 的白色矩形。下表横坐标取 90、130、170、240，纵坐标固定 100。1 表示白，0 表示黑。只测外包框看不出 O07 的中间缺口。

|ID / 采样秒|解析后的状态|预期四点|
|---|---|---|
|O07 / 13|初始正矩形被后写反矩形替换。扣掉 [140,200)，两侧可见|1 1 0 1|
|O08 / 15|两个正矢量路径争用同一遮罩。首次 [80,150) 保留|1 1 0 0|
|O09 / 17|首个矢量遮罩 [80,150) 与后写正矩形 [120,200) 同时存在，交集 [120,150)|0 1 0 0|

xy [分派](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2328-L2359) 在 1/2 项路径分支检查 m_pClipper，4 项矩形分支独立写 m_clipInverse。libass 的 [反向](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L405-L426) 与 [正向](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L729-L748) 也分开保存路径和矩形模式。Mod 见 [clip 分支](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2953-L3000)。

**动画例外**：`\clip(0,0,100,100)\t(0,1000,\iclip(0,0,200,100))` 的坐标可插值，但反选标志直接赋值，即使 t 的当前权重是 0 也可能已经反选。不要期待从「保留内部」平滑变到「保留外部」。路径分支也不会逐控制点插值。编辑器生成动画时保持同类矩形和同一极性。

## 3. 时间指令会读取已有状态

### O10 · 18 秒起

```ass
{\k30\k40}A{\kf60}B{\kt150\ko30}C
```

|指令|相对事件时间|可见效果|
|---|---|---|
|k30|0–300 ms|还没有文字，仍推进时钟|
|k40|300–700 ms|A 在视频 18.3 秒由次色切主色|
|kf60|700–1300 ms|B 在 19.0 秒约扫过一半|
|kt150、ko30|1500–1800 ms|跳过 200 ms，C 在 19.5 秒切色并显示描边|

xy 的 [ParseString](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1965-L2019) 在发出词、空格或换行后把 start 推到 end，随后 [Append](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L179-L195) 可合并同样式、同类型且后项零时长的词。不能将每个 CWord 都当成独立音节。libass 先把待处理时间挂到字形，随后 [按分段处理跳时及零时长](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L1025-L1078)。例如 `\k30\k0` 在没有新分段时，跳过的时间可能推迟下一音节而不截断当前音节。Mod [用整数读取 k 系列](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3242-L3272)，xy [用实数](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2508-L2549)，小数百分秒需单独对照。

### O11 · 20 秒起

`\t(1000,1800,\b1\fs80)` 在 20 秒已写粗体，字号仍是 40。21.4 秒字号 60，21.8 秒到 80。原因是 b 分支没有读取权重，fs 读取了权重。类似地，把 r、定位或矢量裁剪放进 t 不能实现定时切换。即使当前没有任何像素变化，xy 仍可能标记事件为 animated，libass 仍可能关闭碰撞检测。见 [xy t](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2645-L2676)、[libass t](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L670-L728) 和 [开关](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L825-L836)。

### O12 · 22 秒起

内层 clip 的右括号在 fscx 前面。xy 与 libass 在这里收束 t，缩放落到外层，22、23 秒均为 200%。Mod 计括号深度，22 秒为 100%，23 秒为 150%。把 clip 调到最后可令缩放在三者中均参与动画。参见 [Mod 破坏性变化](04-mod.md)。

## 4. Effect 与行内定位谁先算

xy 在扫描块前 [建立 Banner 或 Scroll](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L1915-L1963)，最终按 [效果枚举](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.h#L175-L184) 而非源码出现顺序执行。先用 move/pos 得到矩形，再由 [Banner 改横坐标或 Scroll 改纵坐标](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3235-L3258)。libass [设备坐标分支](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L2878-L2928) 也让水平滚动接管 X、垂直滚动接管 Y。不要把它们塞入 pos/move 的首次占位槽。

完整取值范围与异常分支见 [11 · Effect](11-event-effect.md)。用 [effects.ass](samples/effects.ass) 单独测试，FX1 在 0–4 秒，FX2 在 4–8 秒。在 640×360、同尺寸布局下，Banner 默认从右向左，delay=10，局部 1000 ms 时左边约 540；Y 仍由 pos 设为 80。Scroll up 在区域 [40,300) 内向上，X 来自 pos，Y 随滚动高度变化。行内 q 可再改 Banner 初始化的换行模式。

在 1 秒和 5 秒分别检查 X、Y，避免用单个「定位成功」布尔值描述两个方向。
