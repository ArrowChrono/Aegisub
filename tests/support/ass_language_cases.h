#pragma once

#include <string>
#include <string_view>

namespace ass_cases {
inline constexpr bool WritableScalar(std::string_view name) {
	constexpr std::string_view names[] = {"blur", "bord", "xbord", "ybord", "shad", "fsp", "xshad", "yshad",
		"fr", "frx", "fry", "frz", "fax", "fay", "an", "alpha", "1a", "2a", "3a", "4a"};
	for (auto candidate : names) if (candidate == name) return true;
	return false;
}

inline constexpr char Cumulative[] = R"({\k20}A{\kf30}B{\kt80\ko10}C)";
inline constexpr char Optimize[] = R"({\bord8\bord3.00\xbord3.0\blur0.50\c&H12abef&}ABC)";
inline constexpr char MultiOutput[] = R"({\bord3.00\3c&Hff0000&\3c&H00ff00&\1a&Haa&}A{\xbord3\alpha&H20&\1a&H40&}BC)";
inline constexpr char MultiExpected[] = R"({\bord3\3c&H00FF00&\1a&HAA&}A{\alpha&H20&\1a&H40&}BC)";
inline constexpr char MultiNegative[] = R"({\bord3\3c&H00FF00&\1a&HAA&}A{\alpha&H20&}BC)";
inline constexpr char StaticBorder[] = R"({\bord2\xbord5}ABC)";
inline constexpr char SplitBorder[] = R"({\bord2\xbord6\t(0,1000,\bord10)}A)";
inline constexpr char ResetBorder[] = R"({\rAlt\bord9\bord}A)";
inline constexpr char TimedBorder[] = R"({\bord2\t(\bord4)}A)";
inline constexpr char E01[] = R"({\an0\an5}Align)";
inline constexpr char ConstantRed[] = R"({\1c&H0000FF&\t(0,1000,\1c&HFF00FF&)}A)";
inline constexpr char E02[] = R"({\pos()\pos(320,100)}Pos)";
inline constexpr char E04[] = R"({\an7\pos(bad,60)\pos(320,100)}Bad)";
inline constexpr char E07[] = R"({\bord8px}A{\bordabc}B{\bord}C)";
inline constexpr char E13[] = R"(甲{\blur1}乙{\bord8px}丙{\blur2)";
inline constexpr char E14[] = R"({\fsc150}A)";
inline constexpr char E15[] = R"({\rnd0}A)";
inline constexpr char E16[] = R"({\moves3(1,2,3,4,5,6)}A)";
inline constexpr char O02[] = R"({\alpha&H80&\1a&H20&}A)";
inline constexpr char O04[] = R"({\bord2\t(0,2000,\bord6)\t(0,2000,\bord10)}A{\bord2\t(0,2000,\bord10)\t(0,2000,\bord6)}B)";
inline constexpr char O05[] = R"({\t(0,2000,\fs80)\fs20}A{\fs20\t(0,2000,\fs80)}B)";
inline constexpr char O12[] = R"({\t(0,2000,\clip(0,0,640,360)\fscx200)}A)";
inline constexpr char R09[] = R"({\p1\r}m 0 0 l 2 2{\p0}文)";
inline constexpr char S08[] = R"(A{\clip(0,0,640,360)})";
inline constexpr char S03[] = R"(A{\an7\pos(80,80)}B{\an3\pos(500,300)}C)";
inline constexpr char R02[] = R"({\rAlt\bord}A)";
inline constexpr char ColorTween[] = R"({\1c&HFF0001&\1a&H01&\t(0,1000,\1c&H00FFFE&\1a&HFE&)}A)";
inline constexpr char Accelerated[] = R"({\c&H0000FF&\alpha&H00&\t(0,1000,2,\c&HFF0000&\alpha&HFF&)}A)";
inline constexpr char EmptySlots[] = R"({\pos(80,,100)\pos(1,2)}A)";
inline constexpr char EqualMove[] = R"({\move(80,80,400,80,1000,1000)}A)";
inline constexpr char ClipTween[] = R"({\clip(0,0,8,80)\t(0,1000,\clip(0,0,24,80))}ABC)";

// Fixed 2 s event. Use a contrasting outline so RGB and geometry are observable.
inline std::string Script(std::string const& text) {
	return "[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 360\nWrapStyle: 2\n"
		"ScaledBorderAndShadow: yes\nYCbCr Matrix: None\n[V4+ Styles]\n"
		"Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
		"Style: Default,Arial,40,&H00FFFFFF,&H0000FFFF,&H0000FF00,&H00000000,0,0,0,0,100,100,0,0,1,2,0,7,0,0,0,1\n"
		"Style: Alt,Arial,40,&H00FFFFFF,&H0000FFFF,&H0000FF00,&H00000000,0,0,0,0,100,100,0,0,1,5,0,7,0,0,0,1\n"
		"[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
		"Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,," + text + "\n";
}

inline std::string BlurLayers(std::string const& blur, bool reverse = false) {
	auto rectangle = [](std::string const& tags) {
		return R"({\an7\pos(200,100)\p1\shad0)" + tags + "}m 0 0 l 240 0 240 160 0 160";
	};
	auto script = Script(rectangle(R"(\bord24\3c&H404040&\1a&HFF&)" + blur));
	script.insert(script.find("WrapStyle"), "LayoutResX: 640\nLayoutResY: 360\n");
	if (reverse) script[script.find("Dialogue: 0") + 10] = '2';
	return script + "Dialogue: 1,0:00:00.00,0:00:02.00,Default,,0,0,0,," + rectangle("\\bord0" + blur) + "\n";
}
inline constexpr char BlurAnimation[] = R"(\blur4\t(0,300,\blur1)\t(1200,1500,\blur4))";

// Prefixes expose channels that are normally invisible in the static fixture.
struct PropertyCase {
	char const *name, *value, *reference, *probe = "";
};
inline constexpr PropertyCase Properties[] = {
	{.name = "2c", .value = "&H0000FF&", .reference = R"({\2c&H0000FF&}ABC)", .probe = R"({\k100}A{\k100})"},
	{.name = "4c", .value = "&HFFFFFF&", .reference = R"({\4c&HFFFFFF&}ABC)", .probe = R"({\shad8})"},
	{.name = "1c", .value = "&H0000FF&", .reference = R"({\c&H0000FF&}ABC)"},
	{.name = "c", .value = "&HFF0000&", .reference = R"({\1c&HFF0000&}ABC)"},
	{.name = "3c", .value = "&HFF0000&", .reference = R"({\3c&HFF0000&}ABC)"},
	{.name = "alpha", .value = "&H80&", .reference = R"({\1a&H80&\2a&H80&\3a&H80&\4a&H80&}ABC)"},
	{.name = "1a", .value = "&H80&", .reference = R"({\1a&H80&}ABC)"},
	{.name = "2a", .value = "&H80&", .reference = R"({\2a&H80&}ABC)", .probe = R"({\k100}A{\k100})"},
	{.name = "3a", .value = "&H80&", .reference = R"({\3a&H80&}ABC)"},
	{.name = "4a", .value = "&H80&", .reference = R"({\4a&H80&}ABC)", .probe = R"({\4c&HFFFFFF&\shad8})"},
	{.name = "blur", .value = "2", .reference = R"({\blur2}ABC)"},
	{.name = "bord", .value = "4", .reference = R"({\xbord4\ybord4}ABC)"},
	{.name = "xbord", .value = "5", .reference = R"({\bord2\xbord5}ABC)"},
	{.name = "ybord", .value = "6", .reference = R"({\bord2\ybord6}ABC)"},
	{.name = "fs", .value = "60", .reference = R"({\fs60}ABC)"},
	{.name = "fscx", .value = "150", .reference = R"({\fscx150}ABC)"},
	{.name = "fscy", .value = "150", .reference = R"({\fscy150}ABC)"},
#ifdef __linux__
	// The Linux builder falls back to the same face for Arial and Courier New.
	{.name = "fn", .value = "DejaVu Sans Mono", .reference = R"({\fnDejaVu Sans Mono}ABC)"},
#else
	{.name = "fn", .value = "Courier New", .reference = R"({\fnCourier New}ABC)"},
#endif
	{.name = "b", .value = "1", .reference = R"({\b1}ABC)"},
	{.name = "i", .value = "1", .reference = R"({\i1}ABC)"},
	{.name = "u", .value = "1", .reference = R"({\u1}ABC)"},
	{.name = "s", .value = "1", .reference = R"({\s1}ABC)"},
};

struct FrameCase {
	char const *id, *input, *reference, *negative;
	int ms;
};
// Inputs are followed by a second position. Standard renderers can consume
// the move prefix, while Mod takes the curve. The radial midpoint is one eighth below script Y on Mod.
struct CurveCase {
	char const *id, *input, *mod, *standard;
	int ms;
};
inline constexpr CurveCase CurveFrames[] = {
	{"moves3/6", R"(\moves3(80,80,240,240,400,80))", R"(\pos(240,160))", R"(\pos(240,240))", 1000},
	{"moves3/8", R"(\moves3(80,80,240,240,400,80,0,1000))", R"(\pos(240,160))", R"(\pos(320,100))", 500},
	{"moves4/8", R"(\moves4(80,80,80,240,400,240,400,80))", R"(\pos(240,200))", R"(\pos(320,100))", 1000},
	{"moves4/10", R"(\moves4(80,80,80,240,400,240,400,80,1000,0))", R"(\pos(240,200))", R"(\pos(320,100))", 500},
	{"mover/8", R"(\mover(80,160,400,160,0,180,40,80))", R"(\pos(240,100.125))", R"(\pos(320,100))", 1000},
	{"mover/10", R"(\mover(80,160,400,160,0,180,40,80,0,1000))", R"(\pos(240,100.125))", R"(\pos(320,100))", 500},
};
inline constexpr FrameCase JitterFrames[] = {
	{.id = "jitter/4", .input = R"({\an7\bord0\shad0\p1\pos(160,120)\jitter(10,20,30,40)}m 0 0 l 80 0 80 40 0 40)",
	 .reference = R"({\an7\bord0\shad0\p1\pos(158.25,117)}m 0 0 l 80 0 80 40 0 40)", .negative = R"({\an7\bord0\shad0\p1\pos(160,120)}m 0 0 l 80 0 80 40 0 40)", .ms = 500},
	{.id = "jitter/5", .input = R"({\an7\bord0\shad0\p1\pos(160,120)\jitter(10,20,30,40,500)}m 0 0 l 80 0 80 40 0 40)",
	 .reference = R"({\an7\bord0\shad0\p1\pos(165.625,102)}m 0 0 l 80 0 80 40 0 40)", .negative = R"({\an7\bord0\shad0\p1\pos(160,120)}m 0 0 l 80 0 80 40 0 40)", .ms = 500},
	{.id = "jitter/6", .input = R"({\an7\bord0\shad0\p1\pos(160,120)\jitter(10,20,30,40,500,12)}m 0 0 l 80 0 80 40 0 40)",
	 .reference = R"({\an7\bord0\shad0\p1\pos(175.375,114.875)}m 0 0 l 80 0 80 40 0 40)", .negative = R"({\an7\bord0\shad0\p1\pos(160,120)}m 0 0 l 80 0 80 40 0 40)", .ms = 500},
};
inline constexpr FrameCase OverloadFrames[] = {
	{.id = "t/1", .input = R"({\fs40\t(\fs80)}ABC)", .reference = R"({\fs50}ABC)", .negative = R"({\fs60}ABC)", .ms = 500},
	{.id = "t/2", .input = R"({\fs40\t(2,\fs80)}ABC)", .reference = R"({\fs50}ABC)", .negative = R"({\fs60}ABC)", .ms = 1000},
	{.id = "t/3", .input = R"({\fs40\t(0,1000,\fs80)}ABC)", .reference = R"({\fs60}ABC)", .negative = R"({\fs50}ABC)", .ms = 500},
	{.id = "t/4", .input = R"({\fs40\t(0,1000,2,\fs80)}ABC)", .reference = R"({\fs50}ABC)", .negative = R"({\fs60}ABC)", .ms = 500},
	{.id = "move/4", .input = R"({\move(80,80,400,80)}ABC)", .reference = R"({\pos(160,80)}ABC)", .negative = R"({\pos(240,80)}ABC)", .ms = 500},
	{.id = "move/6", .input = R"({\move(80,80,400,80,0,1000)}ABC)", .reference = R"({\pos(240,80)}ABC)", .negative = R"({\pos(160,80)}ABC)", .ms = 500},
	{.id = "fad/2", .input = R"({\fad(1000,0)}ABC)", .reference = R"({\alpha&H7F&}ABC)", .negative = R"({\alpha&H00&}ABC)", .ms = 500},
	{.id = "fade/2", .input = R"({\fade(1000,0)}ABC)", .reference = R"({\alpha&H7F&}ABC)", .negative = R"({\alpha&H00&}ABC)", .ms = 500},
	{.id = "fad/7", .input = R"({\fad(128,0,200,0,500,1000,1500)}ABC)", .reference = R"({\alpha&H64&}ABC)", .negative = R"({\alpha&H00&}ABC)", .ms = 1250},
	{.id = "fade/7", .input = R"({\fade(128,0,200,0,500,1000,1500)}ABC)", .reference = R"({\alpha&H64&}ABC)", .negative = R"({\alpha&H00&}ABC)", .ms = 1250},
	{.id = "clip/1", .input = R"({\clip(m 0 0 l 205 0 205 360 0 360)\pos(200,150)}ABC)", .reference = R"({\clip(3,m 0 0 l 0 1440 820 1440 820 0)\pos(200,150)}ABC)", .negative = R"({\pos(200,150)}ABC)", .ms = 500},
	{.id = "clip/2", .input = R"({\clip(2,m 0 0 l 410 0 410 720 0 720)\pos(200,150)}ABC)", .reference = R"({\clip(3,m 0 0 l 0 1440 820 1440 820 0)\pos(200,150)}ABC)", .negative = R"({\pos(200,150)}ABC)", .ms = 500},
	{.id = "clip/4", .input = R"({\clip(0,0,205,360)\pos(200,150)}ABC)", .reference = R"({\iclip(205,0,640,360)\pos(200,150)}ABC)", .negative = R"({\pos(200,150)}ABC)", .ms = 500},
	{.id = "iclip/1", .input = R"({\iclip(m 0 0 l 205 0 205 360 0 360)\pos(200,150)}ABC)", .reference = R"({\iclip(3,m 0 0 l 0 1440 820 1440 820 0)\pos(200,150)}ABC)", .negative = R"({\pos(200,150)}ABC)", .ms = 500},
	{.id = "iclip/2", .input = R"({\iclip(2,m 0 0 l 410 0 410 720 0 720)\pos(200,150)}ABC)", .reference = R"({\iclip(3,m 0 0 l 0 1440 820 1440 820 0)\pos(200,150)}ABC)", .negative = R"({\pos(200,150)}ABC)", .ms = 500},
	{.id = "iclip/4", .input = R"({\iclip(0,0,205,360)\pos(200,150)}ABC)", .reference = R"({\clip(205,0,640,360)\pos(200,150)}ABC)", .negative = R"({\pos(200,150)}ABC)", .ms = 500},
};

inline constexpr FrameCase CommonFrames[] = {
	{.id = "sign/pos", .input = R"({\an7\pos(+-50,80)}ABC)",
	 .reference = R"({\an7\pos(0,80)}ABC)", .negative = R"({\an7\pos(-50,80)}ABC)", .ms = 500},
	{.id = "sign/move", .input = R"({\move(+-80,80,400,80,0,1000)}ABC)",
	 .reference = R"({\pos(200,80)}ABC)", .negative = R"({\pos(160,80)}ABC)", .ms = 500},
	{.id = "sign/time", .input = R"({\move(80,80,400,80,+-200,1000)}ABC)",
	 .reference = R"({\pos(240,80)}ABC)", .negative = R"({\pos(160,80)}ABC)", .ms = 500},
	{.id = "sign/size", .input = R"({\fs40\fs+-2}ABC)",
	 .reference = R"({\fs40}ABC)", .negative = R"({\fs32}ABC)", .ms = 500},
	{.id = "sign/first", .input = R"({\an7\bord0\shad0\p1\pos(160,120)}m +-40 0 l 40 0 40 40 m 100 0 l 140 0 140 40 100 40)",
	 .reference = R"({\an7\bord0\shad0\p1\pos(160,120)}m 100 0 l 140 0 140 40 100 40)", .negative = R"({\an7\bord0\shad0\p1\pos(160,120)}m -40 0 l 40 0 40 40 m 100 0 l 140 0 140 40 100 40)", .ms = 500},
	{.id = "sign/middle", .input = R"({\an7\bord0\shad0\p1\pos(160,120)}m 0 0 l 80 0 +-30 20 l 80 40 0 40)",
	 .reference = R"({\an7\bord0\shad0\p1\pos(160,120)}m 0 0 l 80 0 80 40 0 40)", .negative = R"({\an7\bord0\shad0\p1\pos(160,120)}m 0 0 l 80 0 -30 20 80 40 0 40)", .ms = 500},
	{.id = "sign/clip", .input = R"({\clip(m 0 0 l 205 0 +-10 180 l 205 360 0 360)\pos(200,150)}ABC)",
	 .reference = R"({\clip(m 0 0 l 205 0 205 360 0 360)\pos(200,150)}ABC)", .negative = R"({\pos(200,150)}ABC)", .ms = 500},
	{.id = "J01", .input = R"({\1c&H0000FF&\blur1\alpha&H40&}A{\c&H0000FF&\blur1\1a&H40&}B)", .reference = R"({\1c&H0000FF&\blur1\alpha&H40&}A{}B)", .negative = R"({\1c&H0000FF&\blur1\alpha&H40&}A{\1a&HFF&}B)", .ms = 500},
	{.id = "H01", .input = R"({\alpha&H80&\fad(1000,0)}A)", .reference = R"({\alpha&HBF&}A)", .negative = R"({\alpha&H80&}A)", .ms = 500},
	{.id = "H02", .input = R"({\fade(128,0,200,0,500,1000,1500)}A)", .reference = R"({\alpha&H64&}A)", .negative = "A", .ms = 1250},
	{.id = "H03", .input = R"({\kt50\k50}A)", .reference = R"({\1c&H00FFFF&}A)", .negative = "A", .ms = 499},
	{.id = "H04", .input = R"({\kt50\k50}A)", .reference = "A", .negative = R"({\1c&H00FFFF&}A)", .ms = 500},
	{.id = "H05", .input = R"({\K100}AAAA)", .reference = R"({\kf100}AAAA)", .negative = R"({\k100}AAAA)", .ms = 500},
	{.id = "H06", .input = R"({\kt80\ko50}A)", .reference = R"({\bord0\1c&H00FFFF&}A)", .negative = R"({\1c&H00FFFF&}A)", .ms = 500},
	{.id = "H07", .input = R"({\fs20\t(0,1000,\fs60)\t(0,1000,\fs80)}A)", .reference = R"({\fs60}A)", .negative = R"({\fs50}A)", .ms = 500},
	{.id = "G01", .input = R"({\2c&H00FFFF&\k100}A{\k100}B)", .reference = R"({\k100}A{\k100}B)", .negative = R"({\2c&H0000FF&\k100}A{\k100}B)", .ms = 500},
	{.id = "G02", .input = R"({\4c&H000000&\shad8}ABC)", .reference = R"({\shad8}ABC)", .negative = R"({\4c&HFFFFFF&\shad8}ABC)", .ms = 500},
	{.id = "G03", .input = R"({\4c&HFFFFFF&\shad8}ABC)", .reference = R"({\4c&HFFFFFF&\xshad8\yshad8}ABC)", .negative = R"({\4c&HFFFFFF&\xshad8\yshad0}ABC)", .ms = 500},
	{.id = "G04", .input = R"({\pos(200,150)\fr30}ABC)", .reference = R"({\pos(200,150)\frz30}ABC)", .negative = R"({\pos(200,150)\frz0}ABC)", .ms = 500},
	{.id = "G05", .input = R"({\pos(200,150)\a6}ABC)", .reference = R"({\pos(200,150)\an8}ABC)", .negative = R"({\pos(200,150)\an7}ABC)", .ms = 500},
	{.id = "G06", .input = R"({\q0\q2}A\nB)", .reference = R"(A\NB)", .negative = R"({\q0}A\nB)", .ms = 500},
	{.id = "G07", .input = R"({\be2\be0}ABC)", .reference = "ABC", .negative = R"({\be2}ABC)", .ms = 500},
	{.id = "G08", .input = R"({\pos(100,100)\fay0.3\fay0}ABC)", .reference = R"({\pos(100,100)}ABC)", .negative = R"({\pos(100,100)\fay0.3}ABC)", .ms = 500},
	{.id = "G09", .input = R"({\iclip(2,m 0 0 l 32 0 32 160 0 160)}ABC)", .reference = R"({\iclip(0,0,16,80)}ABC)", .negative = "ABC", .ms = 500},
	{.id = "G10", .input = R"({\pos(160,110)\frz45\org()\org(180,110)}ABC)", .reference = R"({\pos(160,110)\frz45\org(180,110)}ABC)", .negative = R"({\pos(160,110)\frz45}ABC)", .ms = 500},
	{.id = "G11", .input = R"({\clip(1,2,3)\clip(0,0,10,20)}ABC)", .reference = R"({\clip(0,0,10,20)}ABC)", .negative = "ABC", .ms = 500},
	{.id = "G12", .input = R"({\clip(0,0,10,20)\t(100,500,\clip(1,2,bad,4))}ABC)", .reference = R"({\clip(0,0,10,20)}ABC)", .negative = "ABC", .ms = 50},
	{.id = "G13", .input = R"({\clip(m 0 0 l 16 0 16 80 0 80)\clip(m 0 0 l 1)}ABC)", .reference = R"({\clip(m 0 0 l 16 0 16 80 0 80)}ABC)", .negative = "ABC", .ms = 500},
	{.id = "G14", .input = R"({\iclip(1.99999999999999999,m 0 0 l 32 0 32 160 0 160)}ABC)", .reference = R"({\iclip(1,m 0 0 l 32 0 32 160 0 160)}ABC)", .negative = R"({\iclip(2,m 0 0 l 32 0 32 160 0 160)}ABC)", .ms = 500},
	{"T01", R"({\fs40\t(999.9,1000.9,\fs80)}A)", R"({\fs80}A)", R"({\fs40}A)", 1000},
	{"T02", R"({\move(80,80,400,80,999.9,1000.9)}A)", R"({\pos(400,80)}A)", R"({\pos(80,80)}A)", 1000},
	{"M02", R"({\move(80,80,400,80,0,2000)}A)", R"({\pos(240,80)}A)", R"({\pos(400,80)}A)", 1000},
	{"C03", R"({\3c&H1020F0&\3a&H12&\t(0,1000,\3c&H302010&\3a&H32&)}A)", R"({\3c&H202080&\3a&H22&}A)", R"({\3c&H802020&\3a&H22&}A)", 500},
	{"B01", R"({\bord5}A)", R"({\xbord5\ybord5}A)", R"({\bord2}A)", 500},
	{"B03", R"({\bord(8)}A)", R"({\bord8}A)", R"({\bord0}A)", 500},
	{"B04", R"({\bord()}A)", R"({\bord2}A)", R"({\bord0}A)", 500},
	{"B03", R"({\bord8(4)}A)", R"({\bord4}A)", R"({\bord8}A)", 500},
	{"B04", R"({\bord8()}A)", R"({\bord8}A)", R"({\bord2}A)", 500},
	{"B03", R"({\bord(,4)}A)", R"({\bord4}A)", R"({\bord0}A)", 500},
	{"B03", R"({\bord(4,8)}A)", R"({\bord4}A)", R"({\bord8}A)", 500},
	{"B03", R"({\bord8(4)\t(0,1000,\bord10)}A)", R"({\bord7}A)", R"({\bord9}A)", 500},
	{"B03", R"({\bord6\t(0,1000,\bord(8))}A)", R"({\bord7}A)", R"({\bord6}A)", 500},
	{"B04", R"({\bord6\t(0,1000,\bord())}A)", R"({\bord2}A)", R"({\bord4}A)", 500},
	{"S03", S03, R"({\an7\pos(80,80)}ABC)", R"({\an7\pos(500,300)}ABC)", 0},
	{"E02", E02, R"({\pos(320,100)}Pos)", R"({\pos(10,10)}Pos)", 1000},
	{"E03", R"({\move(1,2,3)\pos(320,100)}ABC)", R"({\pos(320,100)}ABC)", R"({\pos(10,10)}ABC)", 1000},
	{"E05", R"({\fad(800)\fad(1000,0)}ABC)", R"({\alpha&H7F&}ABC)", R"({\alpha&H00&}ABC)", 500},
	{"E07", E07, R"({\bord8}A{\bord0}B{\bord2}C)", R"({\bord2}ABC)", 500},
	{"E07", R"({\bord6\t(0,1000,\bordabc)}ABC)", R"({\bord3}ABC)", R"({\bord2}ABC)", 500},
	{"E08", R"({\t(0,0,\fs80)}ABC)", R"({\fs60}ABC)", R"({\fs80}ABC)", 1000},
	{"E04", E04, R"({\an7\pos(0,60)}Bad)", R"({\an7\pos(320,100)}Bad)", 1000},
	{"E10", EmptySlots, R"({\pos(80,100)}A)", R"({\pos(1,2)}A)", 1000},
	{"O02", O02, R"({\1a&H20&\2a&H80&\3a&H80&\4a&H80&}A)", R"({\alpha&H80&}A)", 500},
	{"O04", O04, R"({\bord7}A{\bord6}B)", R"({\bord6}A{\bord7}B)", 1000},
	{"O05", O05, R"({\fs20}A{\fs50}B)", R"({\fs50}A{\fs20}B)", 1000},
	{"O12", O12, R"({\fscx200}A)", R"({\fscx150}A)", 1000},
	{"M01", EqualMove, R"({\pos(80,80)}A)", R"({\pos(400,80)}A)", 999},
	{"M01", EqualMove, R"({\pos(80,80)}A)", R"({\pos(400,80)}A)", 1000},
	{"M01", EqualMove, R"({\pos(400,80)}A)", R"({\pos(80,80)}A)", 1001},
};
inline constexpr FrameCase LibassFrames[] = {
	{.id = "H08", .input = R"({\fad(1000,0}A)", .reference = R"({\alpha&H7F&}A)", .negative = "A", .ms = 500},
	{"F01", R"({\fad(1000,0)}A)", R"({\alpha&H7F&}A)", R"({\alpha&H80&}A)", 500},
	{"F01", R"({\fad(1000,0)}A)", R"({\alpha&H00&}A)", R"({\alpha&H01&}A)", 999},
	{"F01", R"({\fad(1000,0)}A)", R"({\alpha&H00&}A)", R"({\alpha&H01&}A)", 1000},
	{"F01", R"({\fad(1000,0)}A)", R"({\alpha&H00&}A)", R"({\alpha&H01&}A)", 1001},
	{"F02", R"({\fade(128,0,200,0,500,1000,1500)}A)", R"({\alpha&H64&}A)", R"({\alpha&H00&}A)", 1250},
	{"F03", R"(A{\fad(1000,0)}B)", "AB", R"(A{\alpha&H7F&}B)", 500},
	{"F04", R"(A{\fad(1000,0)\fs60}B)", R"(A{\fs60\alpha&H7F&}B)", R"(A{\fs60}B)", 500},
	{"F05", R"({\fade(128,0,200,0,500,1000,1500)}A)", R"({\alpha&H00&}A)", R"({\alpha&H01&}A)", 1000},
	{"F05", R"({\fade(128,0,200,0,500,1000,1500)}A)", R"({\alpha&HC7&}A)", R"({\alpha&HC8&}A)", 1499},
	{"F05", R"({\fade(128,0,200,0,500,1000,1500)}A)", R"({\alpha&HC8&}A)", R"({\alpha&HC7&}A)", 1500},
	{"F05", R"({\fade(128,0,200,0,500,1000,1500)}A)", R"({\alpha&HC8&}A)", R"({\alpha&HC7&}A)", 1501},
	{"E01", E01, R"({\an7}Align)", R"({\an5}Align)", 1000},
	{"C04", ConstantRed, R"({\1c&H0000FE&}A)", R"({\1c&H0000FF&}A)", 3},
	{"E14", E14, "A", R"({\fscx150\fscy150}A)", 500},
	{"E15", R"({\fs60\rnd0}A)", R"({\fs40}A)", R"({\fs60}A)", 500},
	{"E16", E16, R"({\pos(3,4)}A)", R"({\pos(1,2)}A)", 500},
	{"R02", R02, R"({\bord5}A)", R"({\bord2}A)", 500},
	{"B02", SplitBorder, R"({\xbord8\ybord6}A)", R"({\bord8}A)", 500},
	{"C01", ColorTween, R"({\1c&H7F7F7F&\1a&H7F&}A)", R"({\1c&H808080&\1a&H7F&}A)", 500},
	{"C02", Accelerated, R"({\c&H3F00BF&\alpha&H3F&}A)", R"({\c&H7F007F&\alpha&H7F&}A)", 500},
	{"L01", ClipTween, R"({\clip(0,0,8,80)}ABC)", "ABC", 0},
	{"L01", ClipTween, R"({\clip(0,0,16,80)}ABC)", "ABC", 500},
	{"L01", ClipTween, R"({\clip(0,0,24,80)}ABC)", "ABC", 1000},
	{"L02", R"({\clip(m 0 0 l 16 0 16 80 0 80)}ABC)", R"({\clip(0,0,16,80)}ABC)", "ABC", 500},
	{"L03", R"({\iclip(m 0 0 l 16 0 16 80 0 80)}ABC)", R"({\iclip(0,0,16,80)}ABC)", "ABC", 500},
};
}
