# Aegisub（本 fork）wxWidgets 主界面参考报告

> 用途：GacUI 移植的对齐基准。所有路径相对仓库根；行号基于撰写时的源码修订，可能随后续改动漂移。
> 默认值出处：`src/libresrc/default_config.json`、`default_toolbar.json`、`default_menu.json`、`default_hotkey.json`。

## 0. 总体结构（frame_main）

`src/frame_main.cpp` / `src/frame_main.h`

### 0.1 窗口本身
- 构造：`wxFrame(nullptr,-1,"",wxDefaultPosition,wxSize(920,700),wxDEFAULT_FRAME_STYLE|wxCLIP_CHILDREN)`（frame_main.cpp:193），随后 `SetSize(FromDIP(wxSize(1000,700)))`（:205）。**实际初始尺寸 = 1000×700 DIP**；无持久化位置（始终默认居中/系统位置）。
- 最大化状态：`OPT_GET("App/Maximized")`（默认 `false`）为真则 `Maximize(true)`（:263）；关闭时写回（:954）。
- 背景色：`wxSYS_COLOUR_APPWORKSPACE`（:260）。
- main.cpp 中无尺寸逻辑，仅 `new FrameMain`（main.cpp:550）。
- 标题格式：`"* "`（有未保存修改时）+ 文件名 + `" - Aegisub <长版本号>"`（:762-778）。

### 0.2 顶层布局层次（InitContents，:538-637）
```
wxFrame
└─ contentsPanel (wxPanel, wxTAB_TRAVERSAL|wxCLIP_CHILDREN)   [:553]
   MainSizer = wxBoxSizer(VERTICAL)
   └─ editGridSplitter (wxSplitterWindow, wxSP_NOBORDER), prop=1, wxEXPAND   [:579,628]
      ├─ editAreaPanel (wxPanel, TAB_TRAVERSAL|CLIP_CHILDREN)  ← 上半 pane
      │  editAreaSizer = wxBoxSizer(VERTICAL)
      │  ├─ TopSizer = wxBoxSizer(HORIZONTAL), prop=1, wxEXPAND   [:595]
      │  │  ├─ [0] videoBox, prop=0, wxEXPAND（按需插入、默认隐藏） [:649]
      │  │  └─ ToolsSizer = wxBoxSizer(VERTICAL), prop=1, EXPAND|LEFT|RIGHT|BOTTOM,5  [:573-574]
      │  │     ├─ [0] audioBox, prop=0, wxEXPAND（按需插入、默认隐藏） [:667]
      │  │     └─ SubsEditBox, prop=1, wxEXPAND   [:572]
      │  └─ subtitleCommandToolbar（WrappingCommandPanel，可配置命令按钮条）,
      │     prop=0, EXPAND|LEFT|RIGHT,2；受 "Subtitle/Edit Box/Command Buttons/Enabled"
      │     控制（默认 false → 隐藏） [:588-599]
      └─ BaseGrid（字幕网格）← 下半 pane
```

### 0.3 Splitter 行为（真实存在，非固定比例）
- `wxSplitterWindow`，**水平分割**（SplitHorizontally：上=编辑区，下=网格），`wxSP_NOBORDER`（:579-612）。
- 初始 sash 位置 = `max(editAreaPanel 最佳高度, OPT "Subtitle/Edit Box/Display Height")`（默认 `-1` → 用最佳高度）（:607-612）。
- `SetMinimumPaneSize(FromDIP(40))`（:611）；拖动时 sash 不低于 editArea 当前内容最佳高度（OnEditGridSplitterSashPosChanging/:835-839）。
- sash 位置**不回写配置**；`Subtitle/Edit Box/Display Height` 只在首选项对话框改（preferences.cpp:796），改动后经 `UpdateEditGridSplitterMinimum` 即时应用（:873-887）。
- 视频/音频面板是懒创建（EnsureVideoBoxCreated/:639, EnsureAudioBoxCreated/:657），打开视频/音频时才 Insert 并 Show；关闭时 `TopSizer/ToolsSizer->Show(...,false,true)` 隐藏（SetDisplayMode :721-760）。

### 0.4 工具栏 / 菜单栏 / 状态栏（frame 级）
- 主工具栏：`toolbar::AttachToolbar(this,"main",...,"Default")`，受 "App/Show Toolbar"（默认 true）控制（:521-536）。图标尺寸 "App/Toolbar Icon Size" 默认 `16`（MSW 下经 `AEGI_BITMAP_ICON_SIZE(parent,16)` = FromDIP(16)，toolbar.cpp:393）。
- 菜单栏：`menu::GetMenuBar("main", this, (wxID_HIGHEST+1)+10000, ...)`（:272）。
- 状态栏：`CreateStatusBar(4)`，列宽 `{-4,-3,-3,FromDIP(140)}`（:276-281）。字段：
  - `[0]` 选择锚点：`"Anchor: line %d"` 或 `"Anchor: line %d (unavailable)"`（1 起始行号），无锚点为空（:906-917）。
  - `[1]` 临时状态消息：`StatusTimeout(text, ms)`（默认 ms=10000），定时器到期清空（:896-900, :965-967）。
  - `[2]` 最近执行的命令显示名（SetLastCommand，:902-904）。
  - `[3]` `"%d lines selected"`，选中 ≤1 行时为空（:969-973）。

## 1. 字幕编辑框 SubsEditBox（subs_edit_box.cpp/.h）

面板：`wxTAB_TRAVERSAL|wxRAISED_BORDER|wxCLIP_CHILDREN`，名称 `"SubsEditBox"`（subs_edit_box.cpp:219）。
主 sizer = 垂直 BoxSizer；三行控件带 `Border(wxALL|L|R|B, 3)`（:326-328）。

### 1.1 top_sizer（水平，:226-264）
| 顺序 | 控件 | 文本 | tooltip | sizer 参数 | 备注 |
|---|---|---|---|---|---|
| 1 | comment_box `wxCheckBox` | `&Comment` | "Comment this line out. Commented lines don't show up on screen." | Expand, Border(RIGHT,5) | GTK 下不可聚焦 |
| 2 | style_box 样式下拉 | 初始 `"Default"`，只读 | "Style for this line" | prop=2, Expand, Border(RIGHT) | MSW: wxOwnerDrawnComboBox `wxCB_READONLY|wxODCB_STD_CONTROL_PAINT`；其他: wxComboBox `wxCB_READONLY|wxTE_PROCESS_ENTER`（:783-810） |
| 3 | style_edit_button `wxButton` | `Edit`，`wxBU_EXACTFIT` | 无 | Expand, Border(RIGHT) | 打开 DialogStyleEditor；仅在能解析到当前样式时启用（:1029） |
| 4 | actor_box `Placeholder<wxComboBox>` | 占位符 `"Actor"`，可编辑下拉 | "Actor name for this speech. This is only for reference, and is mainly useless." | prop=2, Expand, Border(RIGHT) | wxCB_DROPDOWN|wxTE_PROCESS_ENTER；下拉项=全文件去重排序的 actor |
| 5 | effect_box `Placeholder<wxComboBox>` | 占位符 `"Effect"` | "Effect for this line. This can be used to store extra information for karaoke scripts, or for the effects supported by the renderer." | prop=3, Expand | 同上 |
| 6 | char_count `wxTextCtrl` | `"0"`，只读居中 | "Number of characters in the longest line of this subtitle." | Expand | 宽度 = 文本 `"000"` 的 GetSizeFromText（:257-262） |

- char_count 计数规则：最长行字符数，忽略块+可配置的忽略空白/标点（默认都 true）；超过 "Subtitle/Character Limit"（默认 40，0=不限制）时背景变 "Colour/Subtitle/Syntax/Background/Error"（默认 `rgb(255,200,200)`）（:1480-1493）。

### 1.2 middle_left_sizer（水平，:267-296）
| 顺序 | 控件 | tooltip | 备注 |
|---|---|---|---|
| 1 | layer `wxSpinCtrl` | "Layer number" | `wxSP_ARROW_KEYS|wxTE_PROCESS_ENTER`，范围 0..0x7FFFFFFF，宽度按 `"00"` 文本（:269-278） |
| — | AddSpacer(5) | | |
| 2 | start_time `TimeEdit` | "Start time" | 宽度按 `"0:00:00.000"`（:658-664） |
| 3 | end_time `TimeEdit` | "End time" | 同上 |
| — | AddSpacer(5) | | |
| 4 | duration `TimeEdit` | "Line duration" | 同上 |
| — | AddSpacer(5) | | |
| 5-7 | margin[0..2] `wxSpinCtrl` | "Left Margin (0 = default from style)" / Right / Vertical | `wxSP_ARROW_KEYS|wxTE_PROCESS_ENTER|wxTE_CENTER`，范围 -10000..10000（AssStyle::MinMargin/MaxMargin，ass_style.h:52-53），步进 = "Subtitle/Edit Box/Margin Spin Step"（默认 1），宽度按 `"00000"`（:616-633） |
| — | AddSpacer(5) | | |

时间框交互：Enter 强制提交（time_edit_char_hook :173-181）；改 start 时若 start>end 则钳制 end（CommitTimes :1278-1333）。显示模式由单选钮/文件默认决定（ASS 存 `h:mm:ss.cs`、Exact `h:mm:ss.mmm`、Frame 帧号）。

### 1.3 middle_right_sizer（按钮条，:299-322）
全部为 `wxBitmapButton`（图标按钮，Expand 加入）+ 单选 + 复选：
1. `edit/style/bold` 图标 button_bold，"Toggle Bold"，help "Toggle bold (\b) for the current selection or at the current cursor position"
2. `edit/style/italic` button_italics，"Toggle Italics"
3. `edit/style/underline` button_underline，"Toggle Underline"
4. `edit/style/strikeout` button_strikeout，"Toggle Strikeout"
5. `edit/font` button_fontname，"Font Face"，help "Select a font face and size"
6. Spacer(5)
7-10. 四个颜色按钮 `edit/color/{primary,secondary,outline,shadow}`，图标 button_color_one..four，显示名 "Primary Color"/"Secondary Color"/"Outline Color"/"Shadow Color"；tooltip = 命令 help + `"\n"` + "Double-click to pick this color straight from the video."（:692-703）
11. Spacer(5)
12. `grid/line/next/create` 图标 button_audio_commit，"Next Line"，help "Move to the next subtitle line, creating a new one if needed"（快捷键 Enter/KP_Enter，上下文 "Subtitle Edit Box"）
13. Spacer(10)
14. 单选组：`A&SS`（组首、默认选中，"Display ASS storage timestamps (h:mm:ss.cs)"）、`E&xact`（"Display exact timestamps (h:mm:ss.mmm)"）、`F&rame`（"Time by frame number"，**默认禁用**，加载时间码/视频后才启用）（:314-317, :1125-1134）
15. split_box `wxCheckBox` "Show Original"，tooltip "Show the contents of the subtitle line when it was first selected above the edit box. ..."，状态持久化到 "Subtitle/Show Original"（默认 false）（:319-322）

### 1.4 文本编辑区（:330-380）
- 主编辑框："Subtitle/Use STC"（默认 true）→ `SubsStyledTextEditCtrl`（Scintilla），否则 `SubsTextEditCtrl`（wxTextCtrl 派生）；样式 `wxBORDER_SUNKEN`，prop=1, Expand, Border(L|R|B,3)。**构造后 SetFocus**（:436/441）。
- secondary_editor（"Show Original" 原文区）：`SubsTextEditCtrl`，`wxBORDER_SUNKEN|wxTE_MULTILINE|wxTE_READONLY`，prop=1，**默认隐藏**（:348, :372）；勾选 split_box 才显示，同时显示 bottom_sizer 并 Fit + 更新 splitter 最小高度（:1417-1435）。
- bottom_sizer（默认隐藏）：四个文字 `wxButton`：`edit/revert`("Revert")、`edit/clear`("Clear")、`edit/clear/text`("Clear Text")、`edit/insert_original`("Insert Original")，前三个带 Border(RIGHT)（:374-379）。
- 编辑框字体："Subtitle/Edit Box/Font Face"（默认 `""` = 系统 GUI 字体）+ "Subtitle/Edit Box/Font Size"（默认 `10`）（subs_edit_ctrl.cpp:158-168 / subs_edit_ctrl_stc.cpp:993）。

### 1.5 交互细节
- **自适应换行**：OnSize 中若可用宽度 < middle_left 最小宽度，按钮条 middle_right 移到独立行（button_bar_split），宽度足够时并回 middle_left 行尾（:1350-1372）。
- 颜色按钮：单击延迟一个系统双击间隔（`wxSYS_DCLICK_MSEC`，取不到按 400ms）后打开拾色对话框；双击直接执行 `edit/color/*/pick/video` 从视频取色（:188-203, :692-745）。
- 所有按钮执行后焦点回编辑框（CallCommand :1464-1478）。
- 提交粒度：文本/amend 合并撤销；undo_timer 30s 重置 commit id（:1240-1251）。
- 热键上下文："Subtitle Edit Box"（code_mode 即 karaoke-code 行时用 "Lua Code Edit Box"）（:1192-1216）。
- Tab 焦点顺序 = 创建顺序：comment → style → Edit → actor → effect → char_count → layer → start → end → duration → margin×3 → 各按钮/单选/Show Original → 编辑框。

## 2. 视频区 VideoBox（video_box.cpp）

垂直 VideoSizer（:144-156）：
1. topSizer（水平, prop=1, EXPAND）：toolbarSizer(垂直) [visualToolBar prop=1 + visualSubToolBar]（:129-131），videoDisplay（detached 时 prop=1 否则 0）（:133-135）。
2. `wxStaticLine`（:146）。
3. videoSlider（自定义 VideoSlider，prop=0, EXPAND）：tooltip "Seek video"；尺寸 `ScaleVideoUi(this, wxSize(20,25))`（video_slider.cpp:102-105）。
4. videoBottomSizer（水平, prop=0, EXPAND|BOTTOM,5）（:137-142）：
   - mainToolbar（"video" 工具条，居中，prop=0）
   - VideoFrameInput `wxSpinCtrl`（Center, Border(LEFT)）：`wxSP_ARROW_KEYS|wxTE_PROCESS_ENTER`，初始范围 0..max(current_frame,0)，宽度按 `"000000"`，tooltip "Current frame; enter a frame number to jump"；无视频时禁用（:90-110, :206-215）。Enter/箭头 → 停止播放并跳帧（:219-229）。
   - VideoPosition `wxTextCtrl` 只读，**固定宽 110px（非 DIP）**，prop=1, Center, Border(LEFT)，tooltip "Current frame time"；当前帧是关键帧时背景="Colour/Subtitle Grid/Background/Selection"、前景="Colour/Subtitle Grid/Selection"，否则恢复默认（:83-88, :251-261）。
   - VideoSubsPos `wxTextCtrl` 只读 110px，prop=1，tooltip "Time of this frame relative to start and end of current subs"；格式 `"%+dms; %+dms; %dms"`（相对行开始/相对行结束/行时长）（:112-116, :267-271）。
   - zoomBox `wxComboBox`（Center, Border(LEFT|RIGHT)）：`wxCB_DROPDOWN|wxTE_PROCESS_ENTER`，24 个选项 12.5%…300%（步进 12.5），构造初值 "75%"，随即被 VideoDisplay 按 "Video/Default Zoom"（默认 `7` → zoom = 7×0.125+0.125 = **1.0 = 100%**）覆盖（video_box.cpp:118-121, video_display.cpp:502, :521）。SetZoom 下限 0.125（video_display.cpp:3222-3231）。
5. 次要字幕条分隔线 + SecondarySubtitleStrip（默认隐藏；"Video/Secondary Subtitles/Enabled" 默认 false，高度 "Video/Secondary Subtitles/Height" 默认 96）（:149-155, default_config.json:795-805）。
- visualSubToolBar：`wxTB_VERTICAL|wxTB_BOTTOM|wxTB_NODIVIDER|wxTB_FLAT`，由 VideoDisplay 填充当前可视工具的子按钮（:124-126）。
- Tab 顺序：`videoDisplay->MoveBeforeInTabOrder(videoSlider)`（:127）。
- "video" 工具条命令（default_toolbar.json:67-73）：`video/play`("Play", button_play, Ctrl-P)、`video/play/line`("Play line", button_playline)、`video/stop`("Stop video", button_pause)、`video/opt/autoscroll`（开关, toggle_video_autoscroll）、`video/secondary_subtitles/toggle`（开关, toggle_video_secondary_subtitles）。
- "visual_tools" 工具条（default_toolbar.json:74-86）：`video/tool/cross`("Standard", visual_standard, Video 上下文快捷键 A)、`video/tool/drag`(visual_move, S)、`video/tool/rotate/z`(visual_rotatez, D)、`video/tool/rotate/xy`(visual_rotatexy, F)、`video/tool/scale`(visual_scale, G)、`video/tool/clip`(visual_clip, H)、`video/tool/vector_clip`(visual_vector_clip, J)、`video/tool/measure`(visual_measure, K)、`video/tool/motion_track`(motion_track_button)、分隔、`help/video`(visual_help)。

## 3. 音频区 AudioBox（audio_box.cpp）

- 容器：`wxSashWindow`（`wxSW_3D|wxCLIP_CHILDREN`），**底部 sash 可拖**调高度（:68, :86-87）；内嵌 panel（`wxTAB_TRAVERSAL|wxBORDER_RAISED`）（:72）。
- 初始/最小高度 = "Audio/Display Height"（默认 `200`），拖动 sash 后写回该配置（karaoke 栏显示时扣除其高度+6）（:140-141, :207-223）。
- **没有 scrollbar 控件**（滚动由 AudioDisplay 内部 + 鼠标滚轮完成）。

控件与布局（panel 内 MainSizer 垂直，:100-135）：
```
MainSizer(VERTICAL)
├─ TopSizer(HORIZONTAL), prop=1, EXPAND|ALL,3
│  ├─ audioDisplay (AudioDisplay/Skia slot), prop=1, EXPAND
│  ├─ HorizontalZoom wxSlider, prop=0, EXPAND
│  └─ VertVolArea(VERTICAL), prop=0, EXPAND
│     ├─ VertVol(HORIZONTAL), prop=1: VerticalZoom(prop=1) + VolumeBar(prop=1)
│     ├─ link_btn ToggleBitmap("audio/opt/vertical_link"), 0, RIGHT|EXPAND
│     └─ spectrum_options_btn wxButton "CH", 0, EXPAND
├─ "audio" 工具条, 0, EXPAND|LEFT|RIGHT,3
└─ karaoke AudioKaraoke, 0, EXPAND|ALL,3   ← 默认隐藏
```

- HorizontalZoom：`wxSL_VERTICAL|wxSL_BOTH`，值 = `-OPT("Audio/Zoom/Horizontal")`（默认 0），范围 **-50..30**（取负使放大在上）；tooltip "Horizontal zoom"（:82, :89）。
- VerticalZoom：`wxSL_VERTICAL|wxSL_BOTH|wxSL_INVERSE`，值 = "Audio/Zoom/Vertical"（默认 50），范围 0..100；tooltip "Vertical zoom"；幅值 = `pow(pos/50.0, 3)`（:83, :237-246）。
- VolumeBar：同 VerticalZoom 样式，值 = "Audio/Volume"（默认 50）；tooltip "Audio Volume"；"Audio/Link"（默认 true）时跟随 VerticalZoom 且**禁用**（:84, :93-97, :254-262）。
- link_btn：ToggleBitmap，图标 `toggle_audio_link`，图标尺寸 16，控件尺寸 (20,-1)；命令 "audio/opt/vertical_link"，help "Link vertical zoom and volume sliders"（:106-108）。
- spectrum_options_btn：`wxButton` 文本 `"CH"`，尺寸 (20,-1)，`wxBU_EXACTFIT`，tooltip "Spectrum display options"，仅 "Audio/Spectrum"（默认 true）时启用；点击弹出频谱选项菜单（输入格式/混音/计算模式/频率映射）（:111-115, :275-365）。
- "audio" 工具条命令（default_toolbar.json:2-28）：time/prev("Previous Line", button_prev)、time/next("Next Line", button_next)、audio/play/selection("Play audio selection", button_playsel)、audio/play/line("Play current line", button_playline)、audio/stop("Stop playing", button_stop)｜audio/play/selection/before(button_playfivehbefore)、.../after(button_playfivehafter)、.../begin(button_playfirstfiveh)、.../end(button_playlastfiveh)、audio/play/to_end(button_playtoend)｜time/lead/in(button_leadin)、time/lead/out(button_leadout)｜audio/commit("Commit", button_audio_commit)、audio/go_to("Go to selection", button_audio_goto)｜audio/opt/autocommit、audio/opt/autonext、audio/opt/autoscroll、audio/opt/spectrum（4 个 toggle_*）、app/toggle/global_hotkeys(toggle_audio_medusa)｜audio/karaoke(kara_mode)。
- Audio 上下文快捷键（default_hotkey.json:37-108）：S/Space=播放选区、R=播放当前行、H=停止、Q/W/E/D=选区前/后/首/尾 500ms、T=播到文件尾、Enter/G=提交、C/V=lead in/out、Z/X 或 Left/Right=上/下一行、A/F=音频左/右滚动。
- karaoke 栏（AudioKaraoke）：水平 sizer = cancel 按钮(kara_split_cancel_16) + accept 按钮(kara_split_accept_16) + split_area(prop=1)；默认隐藏且禁用（audio_karaoke.cpp:76-96）。

## 4. 字幕网格 BaseGrid（base_grid.cpp、grid_column.cpp）

- 本体：`wxWindow`，`wxWANTS_CHARS|wxSUNKEN_BORDER`，`wxBG_STYLE_PAINT` 自绘；右侧独立 `wxScrollBar`（wxSB_VERTICAL，id=1730），布局 = 水平 BoxSizer [stretch spacer + scrollBar]（:113-131）。
- **默认字体**：`"Subtitle/Grid/Font Face"` 默认 `"Tahoma"`，`"Subtitle/Grid/Font Size"` 默认 `8`，常规字重（UpdateStyle :318-323；default_config.json:505-506）。
- **行高** `lineHeight = dc.GetCharHeight() + 4`（:331）。
- **折叠列宽** = `FromDIP(20)`（:396-398）；折叠标记 `">"`/`"v"` 画在 x=FromDIP(5), y+2（:733）。
- 单元格文字偏移：x+4, y+2；居中列水平居中（(width-6-textw)/2）（grid_column.cpp:107-115）。

### 4.1 列清单（顺序固定，grid_column.cpp:477-492）
| # | 列 | 表头 | 描述(右键菜单) | 居中 | 宽度来源 |
|---|---|---|---|---|---|
| 0 | LineNumber | `#` | "Line Number" | 是 | 总行数文本宽 |
| 1 | Layer | `L` | "Layer" | 是 | 最大 layer 文本宽（全 0 时 0 → 列隐藏效果） |
| 2 | Start | `Start` | "Start Time" | 是 | 按模式量 `"0:00:00.00"` / `"0:00:00.000"` / 最大帧号 |
| 3 | End | `End` | "End Time" | 是 | 同上 |
| 4 | CPS | `CPS` | "Characters Per Second" | 是 | `"999"`（或开小数时 `"100.0"`）文本宽 |
| 5 | Style | `Style` | "Style" | 否 | 可见行最宽 style 名 |
| 6 | Actor | `Actor` | "Actor" | 否 | 最宽 actor |
| 7 | Effect | `Effect` | "Effect" | 否 | 最宽 effect |
| 8-10 | Margin L/R/V | `Left`/`Right`/`Vert` | "Left Margin"/"Right Margin"/"Vertical Margin" | 是 | 非 0 值最宽文本 |
| 11 | Text | `Text` | "Text" | 否 | 固定 **5000**；不可隐藏 |

- 列宽公式：`width = 10 + max(内容宽, 表头宽)`；不可见列宽=0（grid_column.cpp:96-105）。即**列宽是内容自适应，无固定像素默认**。
- 列可见性持久化于 "Subtitle/Grid/Column"（bool 列表，默认全 true）；表头行（y ≤ lineHeight）右键 → 列显示勾选菜单；行区域右键 → "grid_context" 菜单（:1223-1237）。
- Text 列超长截断 512 字符 + "..."（grid_column.cpp:451-453）；override 标签隐藏模式 "Subtitle/Grid/Hide Overrides"（默认 1=替换为 "Subtitle/Grid/Hide Overrides Char" 默认 `"☀"`）。

### 4.2 颜色（全部可配置，默认值见 default_config.json:253-268）
- 背景 Background `rgb(255,255,255)`；Header `rgb(165,207,231)`；选中行 Selection `rgb(206,255,231)`；注释行 Comment `rgb(216,222,245)`；选中注释行 Selected Comment `rgb(211,238,238)`；当前帧内行 Inframe `rgb(255,253,234)`；左列（行号区）Left Column `rgb(196,236,201)`。
- 文字：Standard `rgb(0,0,0)`、Selection `rgb(0,0,0)`、Collision（与活动行时间冲突）`rgb(255,0,0)`。
- 网格线 Lines `rgb(190,190,190)`；**活动行边框** Active Border `rgb(255,91,239)`（行四周描边，:764-767）。
- 行背景优先级：选中+注释 > 选中 > 注释 > 当前帧内（仅当背景仍是 Default 时）> 默认（:699-710）。"Subtitle/Grid/Highlight Subtitles in Frame" 默认 true。
- CPS 列：cps > 警告阈值（"Subtitle/Character Counter/CPS Warning Threshold" 默认 15）时，用 "Colour/Subtitle Grid/CPS Error"（默认 `rgb(255,0,0)`）按 (cps-min+1)/(max-min+1) alpha 混合铺满单元格背景（max=错误阈值默认 30），文字同比例向黑色混合（grid_column.cpp:399-423）。
- 视频框 VideoPosition 的关键帧高亮复用网格 Selection 色（video_box.cpp:253-257）。

### 4.3 滚动与键盘
- 滚动条参数：`SetScrollbar(yPos, drawPerScreen, rows+drawPerScreen-1, drawPerScreen-2)`；显示行 ≤1 时禁用（:1419-1451）。
- 滚轮：每次 3 行；Shift = 翻页（h/lineHeight-2 行）（:1113-1120）。
- 键盘：Up/Down=1 行，PageUp/Down=h/lineHeight-2 行，Home/End=首/尾（:1632-1663）。
- 热键上下文 "Subtitle Grid"；左右方向键映射到视频帧移动（default_hotkey.json:276-307）。
- 滚动位置持久化到 `ass->Properties.scroll_position`（随文件保存）。

## 5. 主工具栏（toolbar.cpp + default_toolbar.json）

- 实现：`wxToolBar`（`wxTB_FLAT|wxTB_HORIZONTAL`，frame 版无 NODIVIDER），按钮 id 从 5000 起；空字符串 = 分隔符；tooltip = 命令 help + `" (快捷键)"`；无图标的命令用文字徽章位图兜底（toolbar.cpp:134-182, :295-372）。带 Validate/Toggle 的命令在 idle 时刷新启用/勾选态。
- "main" 工具条顺序（default_toolbar.json:29-66，| 表示分隔符）：
  `subtitle/new`("New Subtitles", new_toolbutton, Ctrl-N)、`subtitle/open`("Open Subtitles", open_toolbutton, Ctrl-O)、`subtitle/save`("Save Subtitles", save_toolbutton, Ctrl-S/F2) ｜
  `video/jump`("Jump to", jumpto_button, Ctrl-G)、`video/zoom/in`("Zoom In", zoom_in_button, Ctrl-KP_Add)、`video/zoom/out`("Zoom Out", zoom_out_button, Ctrl-KP_Subtract)、`video/jump/start`("Jump Video to Start", video_to_substart, Ctrl-1)、`video/jump/end`("Jump Video to End", video_to_subend, Ctrl-2) ｜
  `time/snap/start_video`("Snap Start to Video", substart_to_video, Ctrl-3)、`time/snap/end_video`("Snap End to Video", subend_to_video, Ctrl-4)、`subtitle/select/visible`("Select Visible", select_visible_button)、`time/snap/scene`("Snap to Scene", snap_subs_to_scene, Ctrl-5)、`time/frame/current`("Shift to Current Frame", shift_to_frame, Ctrl-6)、`time/align`("Align subtitle to video", button_align) ｜
  `tool/style/manager`("Styles Manager", style_toolbutton)、`subtitle/properties`("Properties", properties_toolbutton)、`subtitle/attachment`("Attachments", attach_button)、`tool/font_collector`("Fonts Collector", font_collector_button) ｜
  `am/meta`("Automation", automation_toolbutton) ｜
  `tool/assdraw`("ASSDraw3", assdraw) ｜
  `time/shift`("Shift Times", shift_times_toolbutton, Ctrl-I)、`tool/style/assistant`("Styling Assistant", styling_toolbutton)、`tool/translation_assistant`("Translation Assistant", translation_toolbutton)、`tool/resampleres`("Resample Resolution", resample_toolbutton)、`tool/time/postprocess`("Timing Post-Processor", timing_processor_toolbutton)、`tool/time/kanji`("Kanji Timer", kara_timing_copier)、`subtitle/spellcheck`("Spell Checker", spellcheck_toolbutton) ｜
  `app/options`("Options", options_button, Alt-O)、`grid/tag/cycle_hiding`("Cycle Tag Hiding Mode", toggle_tag_hiding)。
- 音频/视频/可视工具条用 `wxTB_NODIVIDER|wxTB_FLAT`，视频系图标尺寸经 `GetVideoUiIconSize`（toolbar.cpp:213-221）。
- 另：编辑区下方的 subtitleCommandToolbar 是可配置换行按钮面板（wxWrapSizer + wxBU_EXACTFIT 按钮，toggle 命令用 wxToggleButton，最多 64 项），默认命令列表为空且整体隐藏（toolbar.cpp:436-592；default_config.json:488-493）。

## 6. 主菜单（default_menu.json:31-41）

顶层（9 项）：`&File`、`&Edit`、`&Subtitle`、`&Timing`、`&Video`、`&Audio`、`A&utomation`（special=automation，动态列出已加载脚本）、`Vie&w`、`&Help`（special=help）。

常用项清单：
- File：subtitle/new、open、open/charset、open/video、open/autosave、save、save/as、tool/export、最近文件 ｜ properties、attachment、font_collector、font_portability_audit ｜ app/new_window、app/exit(Ctrl-Q)。
- Edit：undo(Ctrl-Z)/redo(Ctrl-Y) ｜ line cut/copy(Ctrl-C)/paste(Ctrl-V)/paste over(Ctrl-Shift-V) ｜ find(Ctrl-F)、find/next(F3)、find/all(Ctrl-Shift-F)、find_replace(Ctrl-H)。
- Subtitle：style manager/assistant、translation assistant、resampleres、spellcheck ｜ assdraw、Insert Lines 子菜单(4 项)、duplicate、split before/after、delete(Ctrl-Delete) ｜ Join Lines 子菜单(concatenate/keep first/as karaoke)、recombine、split by karaoke ｜ Fold Groups 子菜单(8 项)、Sort All/Selected Lines 子菜单(各 6 项)、grid/swap、line/select、select/all(Ctrl-A)。
- Timing：time/shift、postprocess、kanji ｜ snap start/end to video、snap to scene、shift to current frame ｜ Make Times Continuous 子菜单(2 项)。
- Video：open/close、最近、open/dummy、details ｜ timecode open/save/close、最近 ｜ keyframes generate、keyframe open/save/close、最近 ｜ detach、Set Zoom 子菜单(50%/100%/200%)、scale_with_dpi、Override AR 子菜单(5 项)、show_overscan、pan_reset ｜ jump、jump/start、jump/end。
- Audio：open、open/video、close、最近 ｜ view/spectrum、view/waveform、open/blank、open/noise。
- View：language、options(Alt-O) ｜ display subs/video_subs/audio_subs/full ｜ grid tags show/simplify/hide ｜ Character Markers 子菜单(7 项) ｜ toggle/toolbar。
- Help：contents(F1)、changelog ｜ website、forums、bugs ｜ updates、about、log。
- grid_context（网格右键）：insert before/after(±videotime) ｜ duplicate、split before/after ｜ Fold Groups、swap、join×3 ｜ make times continuous×2、recombine ｜ audio/save/clip ｜ cut/copy/paste/paste over ｜ delete。
- video_context（视频右键）：frame save/copy（含 raw 变体）｜ copy_coordinates ｜ pan_reset。

## 7. 关键默认值汇总（default_config.json）
- App/Maximized=false、App/Show Toolbar=true、App/Toolbar Icon Size=16
- Subtitle/Edit Box/Display Height=-1（=内容最佳高度）、Use STC=true、Show Original=false、Margin Spin Step=1、Font Face=""、Font Size=10、Character Limit=40
- Subtitle/Grid/Font Face="Tahoma"、Font Size=8、Highlight Subtitles in Frame=true、Hide Overrides=1（替换为 "☀"）、Column=全 true、Focus Allow=true
- Audio/Display Height=200、Zoom/Horizontal=0、Zoom/Vertical=50、Volume=50、Link=true、Spectrum=true、Wheel Default to Zoom=false
- Video/Default Zoom=7（=100%）、Detached/Enabled=false、Secondary Subtitles/Enabled=false、Secondary Subtitles/Height=96
- Timing/Default Duration=3000ms；Audio Lead IN=100ms / OUT=350ms；Play Section Before/After/Begin/End 各 500ms
