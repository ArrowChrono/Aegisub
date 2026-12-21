# 10 · 渲染器状态机与样本验收

[目录](README.md) · [作用域矩阵](06-scope-and-precedence.md) · [继承表](07-inheritance-and-reset.md) · [组合](08-tag-interactions.md) · [异常](09-edge-cases.md)

## 1. 样本索引

所有文件独立可播，640×360，使用 Arial。事件 Name 是测试编号，不在画面上另加说明文字，以免干扰碰撞、字距和裁剪。除 FX 每条四秒外，每条两秒，每个文件从 0 秒开始。编号从 01 开始，取第 n 条中点时用 $2n-1$ 秒。测试初值还要取该条的首帧。

|文件|事件|首选断言|
|---|---|---|
|[scope.ass](samples/scope.ass)|S01–S12|空块、跨视觉行、后置整行指令、淡化分段|
|[reset.ass](samples/reset.ass)|R01–R12|命名重置、空值来源、尾块对边距的影响、音节和绘图游标|
|[header-yes.ass](samples/header-yes.ass)、[header-no.ass](samples/header-no.ass)|各 H01–H06|WrapStyle 与 SBAS，自动换行与显式软换行分开测|
|[order.ass](samples/order.ass)|O01–O12|同字段覆盖、两次 t、裁剪交集、卡拉 OK|
|[margins.ass](samples/margins.ass)|M01–M12|[事件边距范围](01-format.md)、逐轴继承、负值、非标准数字与画外位置|
|[effects.ass](samples/effects.ass)|FX1–FX18|[滚动、渐隐、定位与错误恢复](11-event-effect.md)|
|[edge.ass](samples/edge.ass)|E01–E16|非法参数占位、数值转换、时间端点、Mod 前缀冲突|

## 2. 建议的数据边界

|生命周期|保存内容|常见错误|
|---|---|---|
|文档|原始字节跨度、头部、样式记录和引用、读序、方言|直接覆写重名样式，无法恢复旧引用|
|解析后的事件|原始字段、按序排列的文本、标签块、注释、异常节点和 t 子操作|把同名标签塞入字典，丢失顺序|
|每次事件求值|事件基准 E、当前样式来源 A、可变片段 W、整行状态、扫描游标|沿用上一帧的 W，拖动后结果不同|
|整行状态|对齐及占位标志、位置、原点、淡化、矩形与路径、Effect、换行模式、定位分类、碰撞资格|用一个 positioned 布尔值替代所有状态|
|扫描游标|绘图级别、基线、音节类型、起止时刻和待消费时间|遇到右花括号或 r 全部清零|
|片段快照|样式值、字符区间、绘图或音节信息。libass 还要保存读取时的 fade|快照引用后续仍在修改的 W，前文被意外追改|
|布局与帧|行框、相对原点、目标尺寸、当前时间、碰撞历史、已绘区域|拿上帧合成结果当作本帧样式基准|

## 3. 参考执行伪代码

以下按依赖关系组织。具体分段、舍入、合成及碰撞顺序按 [03](03-render.md) 选择。预扫描只用于宿主分类，不能提前执行所有行级标签再重复执行一次。

```text
evaluate(event, now, target):
    if now < event.start or now >= event.end: return inactive
    clock = (now - event.start, event.end - event.start)
    E = resolveEventStyle(event, target)
    line = initializeLine(E, headers, event.effect)
    A, W = initialStyleState(E, target)
    cursor = newCursor()
    runs = []
    for node in event.nodesInSourceOrder:
        if node.isBlock:
            for op in node.operations:
                apply(op, weight=1, insideTransform=false)
        else if cursor.drawingLevel > 0:
            emitDrawing(node, snapshot(W), cursor, line, runs)
        else:
            emitText(node, line.wrap, snapshot(W), cursor, line, runs)
    marginBase = A if target == libass else E
    margins = chooseNonzeroPerField(event.margins, marginBase.margins)
    layout = shapeAndWrap(runs, margins, line.wrap, line.alignment)
    return finishEvent(layout, line, clock, target)
```

`apply` 必须能写入当前事件上下文。用区分「未设置」「已设置为零」「错误后回退」的状态，不能用数值是否为零判断占位。

```text
apply(op, weight, insideTransform):
    updateClassification(op, target)
    if op is transform:
        k = weightAt(clock, op.times, op.accel)
        for child in op.children: apply(child, k, true)
    else if op is reset:
        A = lookupNamedOrEvent(op.name, E, target)
        W = copyStyleFields(A)
    else if op is alignment:
        if not line.alignmentClaimed:
            line.alignment = decodeOrFallback(op, E, A, target)
            line.alignmentClaimed = true
    else if op is position, move, origin or fade:
        slot = sharedSlotFor(op)
        if slot.empty and acceptsArity(op, target):
            slot.value = convertArguments(op, target)
            slot.claimed = true
    else if op is clip or inverseClip:
        if op.arity == 4: updateRectangleAndPolarity(op, weight)
        else if op.arity in [1, 2] and line.path.empty: claimPath(op)
    else if op is wrap, drawing, baseline or karaoke:
        updateScannerOrLine(op, cursor, line)
    else if op is recognizedStyleOperation:
        base = A if target == libass else E
        writeAffectedFields(W, op, base, weight, insideTransform)
    else:
        retainUnknownSpan(op)
```

- `writeAffectedFields` 对每个字段分别求值。相对字号读取 W，空值按 [07](07-inheritance-and-reset.md) 回退。只有连续属性读取插值权重，不能用权重 0 跳过整个子列表。剪切和旋转的矩阵推迟到轮廓阶段。
- `emitText` 先按当前 q 解释软换行，换行与绘图都会消费部分游标。`emitDrawing` 与 `emitText` 均不能因当前完全透明而删除占宽。xy 的 fade 保存为事件效果；libass 在指令处算出 fade 并在发出字形时复制，随后按分段着色。
- `finishEvent` 对 xy 需使用最终位置、滚动、淡化及裁剪，另按实际条件决定避碰。libass 可先产出事件图像再分层避碰。Mod 的扩展识别应在普通短前缀之前，启用曲线时与 move 共享位置槽。
- 对不规范嵌套，先按目标词法切出实际子列表。上面只描述正常 t 的权重传递，不定义任意深度变换的组合代数。源串、恢复诊断和执行树三者都要保留。

## 4. 可定位到原文的断言

建议在测试模式输出事件 ID、局部毫秒、原文范围、匹配的命令前缀、原始参数、转换值、占位前后、有效样式来源及产生的片段索引。下面的状态序列可直接变成断言。

|样本|关键断言|
|---|---|
|S03|发出 A 时位置为空，读完尾块后位置为 (80,80)，A 参与同一行布局|
|R01|C 的 W.FontSize 在 xy 为 40，在 libass 为 64，W.Primary 都是黄|
|R04/R05|文字快照相同，libass 最终边距不同。尾块不能按「无可见字符」丢弃|
|O04|局部 1000 ms 时记录每次写入，A 为 2→4→7，B 为 2→6→6|
|O07/O09|先断言矩形、极性与矢量状态，再断言画布内部四个点，避免外框相同掩盖差异|
|E02/E04|首条 pos 执行后的占位分别为空、已占，第二条结果分别为 (320,100)、(0,60)|
|E12|直接调用毫秒接口取 999、1000、1001 ms，X 分别 80、80、400。低帧率视频不能验证 1 ms 精度|

编辑器改动时，从最早变动块之前的快照重新执行。遇到影响整行布局、末尾边距或宿主分类的指令，重新布局全部片段。改样式时同时追踪事件 Style 和命名 r 引用。只改 WrapStyle 也可能改变已有 `\n` 的 token，不能只替换最终行宽。对照同事件冷启动、热缓存、回退 seek 三种结果，另记录碰撞分配历史。

## 5. 本机验证记录

从项目根目录运行。替换文件名和时长即可复测，S、R、O、M 各 24 秒，E 为 32 秒，H 各 12 秒，FX 为 72 秒。

```sh
ffmpeg -hide_banner -f lavfi -i "color=black:s=640x360:r=4:d=24" -vf "ass=samples/order.ass,bbox=min_val=24" -an -f null -
```

本机 FFmpeg 报告 libass API `0x1600000`，源码 `1472ccf73bc8ba8d4bdd37364b52771c4bfa8a8f`。八份文件共 94 条事件均载入。下表是抽查结果，bbox 记作宽、高、左、上；文字墨迹的边缘不等于对齐锚点。

|检查|实际结果|
|---|---|
|S08、S09、S10、S11|14 秒框为 80、40、140、120。转灰度后，16、18、20 秒亮度大于 20 的像素分别为 245、0、246。此旧版在 S11 起点仍能看到 A，不能证明 0.17.5 的分段行为|
|R04/R05|同一 Margin 文字在 6、8 秒框均为 177×63，左上分别 (252,212)、(232,278)。尾 r 带来向左 20、向下 66 的变化|
|O07–O09|对 `ass=samples/order.ass,format=gray` 的原始灰度帧取样。13、15、17 秒四点分别为 (255,255,0,255)、(255,255,0,0)、(0,255,0,0)|
|E09、E12|16 秒框 60、30、100、90。23 秒文字左边 81，23.5 秒为 401|
|M01–M12|M07 画内宽 90，M11 无可见区域，M12 恢复。M10 的 `&H28` 在本机旧版得到左边 30，与 0.17.5 源码预期 40 不同。其余各例的可见框符合 [事件样本表](01-format.md)|
|FX1–FX18|1 秒左上 (542,86)，5 秒左上 (121,206)。[完整判据与渐隐取样](11-event-effect.md)|
|H01、H05/H06|yes/no 的 H01 墨迹高分别 107、27。两文件 H05/H06 的高度均依次为 67、27|
|H02–H04|**未复现预期的 SBAS 宽度差**。两文件框宽均依次为 112、100、104。该 API 版本早于 [LayoutRes 支持版本](https://github.com/libass/libass/wiki/Differences-between-Libass-and-VSFilters#layoutres)，不能用它确认布局 1280×720 时 no 的换算|

这里没有执行固定版本 xy、libass 0.17.5 或 Mod 的二进制。目标实现判据以各章源码为依据，以上观测只覆盖列明的宿主和时间点。
