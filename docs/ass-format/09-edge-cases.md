# 09 · 异常输入与兼容恢复

[目录](README.md) · [edge.ass](samples/edge.ass#L19) · [状态机](10-state-machine.md)

此文件故意包含错误写法。不要在导入时自动修正后再做兼容测试。表中结果针对该样本的 Default、640×360 输出与原始标签顺序。编辑器可以拒绝生成非法值，同时保留既有文件的原串和目标预览结果。

## 1. 先判断是否占位，再判断值是否合法

|ID / 起秒|触发条件|xy 优先判据和实现差异|
|---|---|---|
|E01 / 0|`\an0\an7`|首个非法 an 仍把初始锁写回对齐 2，后续 an7 被忽略。libass 同样设置 PARSED_A；命名重置后的分歧见 R12|
|E02 / 2|`\pos()\pos(320,100)`|首个无参数未建立 EF_MOVE，第二个成功。事件分类仍可能受首个名字影响|
|E03 / 4|三参 move 后接 pos|move 项数不匹配，不占用，位置 (320,100)|
|E04 / 6|`\pos(bad,60)\pos(320,100)`|两项齐全，bad 转换得 0，位置 (0,60) 先占用。语法错误不保证后面的正确标签能补救|
|E05 / 8|`\fad(800)\fad(1000,0)`|一项不占淡化槽，第二项生效。视频 8 秒全透明，9 秒正常|
|E10 / 18|`\pos(80,,100)` 后接第二个 pos|两边分词均丢空项，第一条实际两项，位置 (80,100)。按 CSV 保留空槽并直接计数会得出相反结论|

见 [xy 分割](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2101-L2138)、[对齐](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2276-L2289)、[位置](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2550-L2607)、[libass push_arg](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L39-L65)、[行级指令](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L584-L668)、[Mod 分割](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2434-L2465)。首次成功只指实现走入写入分支，不代表符合作者指南。`\clip(垃圾)` 也可能先占路径槽，不能等光栅化验证成功后再决定优先级。

## 2. 空、零、转换失败、部分成功

|ID / 起秒|输入|应记录的状态|
|---|---|---|
|E06 / 10|60 后分别用 fs-10、fs0、空 fs|第一种相对倍率变 0，第二种绝对 0，第三种无值。三者在本样本都回 40，但恢复原因不同|
|E07 / 12|bord8px、bordabc、裸 bord|数值前缀 8、非空转换得 0、恢复 2。保留 px 和 abc 的原始跨度|
|E08 / 14|`\t(0,0,\fs80)`|结束 0 取事件时长。14 秒 40，15 秒 60，16 秒已切到下一事件，不能要求看到末帧 80|
|E09 / 16|矩形坐标 100.8、90.8、160.8、120.8|xy 先加 0.5 转整，左上 (101,91)。libass 和 Mod 读整数前缀，左上 (100,90)。都宽 60 高 30，仅比尺寸会漏报|
|E11 / 20|move 时间 1500、500|交换时间，不交换端点。20.5 秒 x=80，21 秒 240，21.5 秒 400|
|E12 / 22|move 时间均为 1000|23.000 秒仍取起点 80，23.001 秒取终点 400。不可用 move 的边界规则代替 t|

[xy 时间求值](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L3172-L3199)、[xy 坐标](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2344-L2359)、[libass 整数和浮点读取](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_utils.h#L250-L262)、[libass 矩形](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L729-L746)、[Mod 矩形](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2973-L2999)。负坐标是另一种舍入陷阱：xy 的 `int(-1.8+0.5)` 得 -1，不能改写成对称四舍五入。时间相等且均为 0 时，两端非正的整段回退先执行，和 E12 不同。

## 3. 块边界与方言冲突

|ID / 起秒|输入|预期|
|---|---|---|
|E13 / 24|`{\fs60}A{\fs20` 缺右花括号|前块正常，后一个左花括号找不到闭合，走文本路径。不要跨物理行借用下一条事件的右括号|
|E14 / 26|`\fsc150`|xy、libass 恢复两轴 100%，Mod 设 150%|
|E15 / 28|`\fs60\rnd0`|xy、libass 可识别为 `\r` 加 nd0，样本没有该样式，回 40。Mod 设随机强度 0，字号仍为 60|
|E16 / 30|`\moves3(80,80,320,200,500,100)`|xy、libass 按 move 六项解释，时间交换成 100–500 ms，30.5 秒已到 (320,200)。Mod 用三点二次曲线，31 秒中心参数为 0.5，锚点 (305,145)|

核对 [xy 文本扫描](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2925-L2969)、[libass 文本扫描](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_render.c#L2051-L2086)、[Mod 曲线](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L4314-L4345)。扩展降级表见 [04](04-mod.md)。未知标签不能只按字符串报告「已忽略」，还要报告短前缀命中、消耗的参数和副作用。

## 4. 进一步变体与诊断策略

- `{\an7\a3}` 和 `{\a3\an7}` 分别先取左上和右下。非法旧编号 a4、a8 更特殊。xy [按位计算](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2283-L2289) 分别给出内部 10 和 7，libass [把二者映射为旧 5](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L594-L605)，不要把内部 10 当合法 an10 输出。
- `\q9` 回头部，`\qbad` 的转换结果可落到合法 0。`\i2` 回样式，`\ibad` 可能转为 0。用 Italic=-1 的样式作对照才能看出区别。
- `\fade(300,400)` 与 `\fad(255,0,255,0,300,1600,2000)` 的名称和参数数目不配套，但目标按参数个数选分支。规范导出先确认实际语义再改名。
- `\t(1000,1000,\fs80)` 在局部 1000 ms 时已到目标。`\t(1500,500,\fs80)` 不按 move 交换，先判断早于起点，再判断终点。xy、libass 在正常有限数字下都在 1500 ms 跳变。`\t(0,1000,\b1)` 则从开头就生效。
- `\c&H&` 的原串非空。xy 对余串剥去两端的 `&H` 字符后可走空值恢复；libass 先有参数再跳过前缀，余下无数字可得黑色。用白色样式和浅灰底分辨。参见 [xy 预处理](https://github.com/Cyberbeing/xy-VSFilter/blob/532b756999bb1ee55afcc6631084ab70257831bd/src/subtitles/RTS.cpp#L2178-L2196)、[libass 颜色读取](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L231-L252)。
- 未闭合圆括号只扫描到当前块末尾。内部反斜杠后的内容可能被前一指令吞掉。诊断应显示实际参数边界，避免把后续未被执行的标签当独立节点高亮。

异常输入分为「能安全模拟」「能保留但需告警」「超资源限制拒绝渲染」。对超大绘图等级、极端半径、无限值和递归深度在分配及移位前校验，返回明确的诊断。不以历史崩溃或未定义行为为兼容目标。
