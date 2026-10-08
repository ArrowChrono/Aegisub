#include "preferences_placeholders.h"

#include <libaegisub/option.h>
#include <libaegisub/option_value.h>

#include <iomanip>
#include <iterator>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace aegisub::gacui {
namespace {
constexpr PreferencesPreviewPage pages[] = {
	{.id = "general", .parent_id = "", .label = "General", .source_guard = ""},
	{.id = "defaultStyles", .parent_id = "general", .label = "Default styles", .source_guard = ""},
	{.id = "discord", .parent_id = "general", .label = "Discord", .source_guard = "defined(WITH_DISCORD_PRESENCE)"},
	{.id = "audio", .parent_id = "", .label = "Audio", .source_guard = ""},
	{.id = "video", .parent_id = "", .label = "Video", .source_guard = ""},
	{.id = "visualTools", .parent_id = "", .label = "Visual Tools", .source_guard = ""},
	{.id = "interface", .parent_id = "", .label = "Interface", .source_guard = ""},
	{.id = "colors", .parent_id = "interface", .label = "Colors", .source_guard = ""},
	{.id = "commandsBar", .parent_id = "interface", .label = "Commands Bar", .source_guard = ""},
	{.id = "hotkeys", .parent_id = "interface", .label = "Hotkeys", .source_guard = ""},
	{.id = "backup", .parent_id = "", .label = "Backup", .source_guard = ""},
	{.id = "automation", .parent_id = "", .label = "Automation", .source_guard = ""},
	{.id = "advanced", .parent_id = "", .label = "Advanced", .source_guard = ""},
	{.id = "advancedAudio", .parent_id = "advanced", .label = "Audio", .source_guard = ""},
	{.id = "advancedVideo", .parent_id = "advanced", .label = "Video", .source_guard = ""},
};
constexpr PreferencesPlaceholderField fields[] = {
	{.page_id = "general", .group = "General", .label = "Check for updates on startup", .option_key = "App/Auto/Check For Updates", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 427},
	{.page_id = "general", .group = "General", .label = "Show main toolbar", .option_key = "App/Show Toolbar", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 428},
	{.page_id = "general", .group = "General", .label = "Save UI state in subtitles files", .option_key = "App/Save UI State", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 429},
	{.page_id = "general", .group = "General", .label = "Toolbar Icon Size", .option_key = "App/Toolbar Icon Size", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 432},
	{.page_id = "general", .group = "General", .label = "Automatically load linked files", .option_key = "App/Auto/Load Linked Files", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 435},
	{.page_id = "general", .group = "General", .label = "Undo Levels", .option_key = "Limits/Undo Levels", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 436},
	{.page_id = "general", .group = "Recently Used Lists", .label = "Files", .option_key = "Limits/MRU", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 439},
	{.page_id = "defaultStyles", .group = "Default style catalogs", .label = "New files", .option_key = "Subtitle Format/ASS/Default Style Catalog", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 547},
	{.page_id = "defaultStyles", .group = "Default style catalogs", .label = "MicroDVD import", .option_key = "Subtitle Format/MicroDVD/Default Style Catalog", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 548},
	{.page_id = "defaultStyles", .group = "Default style catalogs", .label = "SRT import", .option_key = "Subtitle Format/SRT/Default Style Catalog", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 549},
	{.page_id = "defaultStyles", .group = "Default style catalogs", .label = "TTXT import", .option_key = "Subtitle Format/TTXT/Default Style Catalog", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 550},
	{.page_id = "defaultStyles", .group = "Default style catalogs", .label = "Plain text import", .option_key = "Subtitle Format/TXT/Default Style Catalog", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 551},
	{.page_id = "discord", .group = "Connection", .label = "Connect to Discord", .option_key = "Discord/Enabled", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_DISCORD_PRESENCE))", .source_line = 495},
	{.page_id = "discord", .group = "Connection", .label = "Application ID", .option_key = "Discord/Application ID", .kind = PreferencesPlaceholderKind::Text, .source_guard = "(defined(WITH_DISCORD_PRESENCE))", .source_line = 497},
	{.page_id = "discord", .group = "Display", .label = "Application display name", .option_key = "Discord/Application Name", .kind = PreferencesPlaceholderKind::Text, .source_guard = "(defined(WITH_DISCORD_PRESENCE))", .source_line = 499},
	{.page_id = "discord", .group = "Display", .label = "Large image asset key", .option_key = "Discord/Large Image Key", .kind = PreferencesPlaceholderKind::Text, .source_guard = "(defined(WITH_DISCORD_PRESENCE))", .source_line = 500},
	{.page_id = "discord", .group = "Connection", .label = "Connection status (runtime model not connected)", .option_key = "", .kind = PreferencesPlaceholderKind::Structure, .source_guard = "defined(WITH_DISCORD_PRESENCE)", .source_line = 504},
	{.page_id = "audio", .group = "Options", .label = "Use Skia Audio Display (restart required)", .option_key = "Audio/Display/Skia/Enabled", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(AEGISUB_WITH_SKIA_AUDIO_DISPLAY))", .source_line = 566},
	{.page_id = "audio", .group = "Options", .label = "Default mouse wheel to zoom", .option_key = "Audio/Wheel Default to Zoom", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 573},
	{.page_id = "audio", .group = "Options", .label = "Lock scroll on cursor", .option_key = "Audio/Lock Scroll on Cursor", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 574},
	{.page_id = "audio", .group = "Options", .label = "Snap markers by default", .option_key = "Audio/Snap/Enable", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 575},
	{.page_id = "audio", .group = "Options", .label = "Auto-focus on mouse over", .option_key = "Audio/Auto/Focus", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 576},
	{.page_id = "audio", .group = "Options", .label = "Play audio when stepping in video", .option_key = "Audio/Plays When Stepping Video", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 577},
	{.page_id = "audio", .group = "Options", .label = "Left-click-drag moves end marker", .option_key = "Audio/Drag Timing", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 578},
	{.page_id = "audio", .group = "Options", .label = "Default timing length (ms)", .option_key = "Timing/Default Duration", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 579},
	{.page_id = "audio", .group = "Options", .label = "Default lead-in length (ms)", .option_key = "Audio/Lead/IN", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 580},
	{.page_id = "audio", .group = "Options", .label = "Default lead-out length (ms)", .option_key = "Audio/Lead/OUT", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 581},
	{.page_id = "audio", .group = "Options", .label = "Playback length before selection (ms)", .option_key = "Audio/Play/Section/Before", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 582},
	{.page_id = "audio", .group = "Options", .label = "Playback length after selection (ms)", .option_key = "Audio/Play/Section/After", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 587},
	{.page_id = "audio", .group = "Options", .label = "Playback length at selection start (ms)", .option_key = "Audio/Play/Section/Begin", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 592},
	{.page_id = "audio", .group = "Options", .label = "Playback length at selection end (ms)", .option_key = "Audio/Play/Section/End", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 597},
	{.page_id = "audio", .group = "Options", .label = "Marker drag-start sensitivity (px)", .option_key = "Audio/Start Drag Sensitivity", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 603},
	{.page_id = "audio", .group = "Options", .label = "Marker drag dead zone (px)", .option_key = "Audio/Drag Dead Zone", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 604},
	{.page_id = "audio", .group = "Options", .label = "Line boundary thickness (px)", .option_key = "Audio/Line Boundaries Thickness", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 609},
	{.page_id = "audio", .group = "Options", .label = "Maximum snap distance (px)", .option_key = "Audio/Snap/Distance", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 610},
	{.page_id = "audio", .group = "Options", .label = "Show inactive lines", .option_key = "Audio/Inactive Lines Display Mode", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 614},
	{.page_id = "audio", .group = "Options", .label = "Include commented inactive lines", .option_key = "Audio/Display/Draw/Inactive Comments", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 615},
	{.page_id = "audio", .group = "Display Visual Options", .label = "Keyframes in dialogue mode", .option_key = "Audio/Display/Draw/Keyframes in Dialogue Mode", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 618},
	{.page_id = "audio", .group = "Display Visual Options", .label = "Keyframes in karaoke mode", .option_key = "Audio/Display/Draw/Keyframes in Karaoke Mode", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 619},
	{.page_id = "audio", .group = "Display Visual Options", .label = "Cursor time", .option_key = "Audio/Display/Draw/Cursor Time", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 620},
	{.page_id = "audio", .group = "Display Visual Options", .label = "Video position", .option_key = "Audio/Display/Draw/Video Position", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 621},
	{.page_id = "audio", .group = "Display Visual Options", .label = "Seconds boundaries", .option_key = "Audio/Display/Draw/Seconds", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 622},
	{.page_id = "audio", .group = "Display Visual Options", .label = "Waveform Style", .option_key = "Audio/Display/Waveform Style", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 623},
	{.page_id = "audio", .group = "Display Visual Options", .label = "Spectrum Quality", .option_key = "Audio/Renderer/Spectrum/Quality", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 627},
	{.page_id = "audio", .group = "Display Visual Options", .label = "Spectrum Input Format", .option_key = "Audio/Renderer/Spectrum/Input Format", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 631},
	{.page_id = "audio", .group = "Display Visual Options", .label = "Spectrum Computation Mode", .option_key = "Audio/Renderer/Spectrum/Computation Mode", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 635},
	{.page_id = "audio", .group = "Display Visual Options", .label = "Spectrum Mono Mix Method", .option_key = "Audio/Renderer/Spectrum/Mono Mix Mode", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 642},
	{.page_id = "audio", .group = "Display Visual Options", .label = "Spectrum Frequency Mapping", .option_key = "Audio/Renderer/Spectrum/FreqCurve", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 646},
	{.page_id = "audio", .group = "Audio overlay text", .label = "Overlay labels and cursor font — Font Face", .option_key = "Audio/Karaoke/Font Face", .kind = PreferencesPlaceholderKind::FontFace, .source_guard = "", .source_line = 649},
	{.page_id = "audio", .group = "Audio overlay text", .label = "Overlay labels and cursor font — Font Size", .option_key = "Audio/Karaoke/Font Size", .kind = PreferencesPlaceholderKind::FontSize, .source_guard = "", .source_line = 649},
	{.page_id = "video", .group = "Options", .label = "Show keyframes in slider", .option_key = "Video/Slider/Show Keyframes", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 662},
	{.page_id = "video", .group = "Options", .label = "Seek video to line start on selection change", .option_key = "Video/Subtitle Sync", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 663},
	{.page_id = "video", .group = "Options", .label = "Automatically open audio when opening video", .option_key = "Video/Open Audio", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 664},
	{.page_id = "video", .group = "Options", .label = "Scrolling on the video display", .option_key = "Video/Scroll Action", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 675},
	{.page_id = "video", .group = "Options", .label = "Ctrl+Scrolling on the video display", .option_key = "Video/Ctrl Scroll Action", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 676},
	{.page_id = "video", .group = "Options", .label = "Shift+Scrolling on the video display", .option_key = "Video/Shift Scroll Action", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 677},
	{.page_id = "video", .group = "Options", .label = "Default Zoom", .option_key = "Video/Default Zoom", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 685},
	{.page_id = "video", .group = "Options", .label = "Fast jump step in frames", .option_key = "Video/Slider/Fast Jump Step", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 687},
	{.page_id = "video", .group = "Options", .label = "Screenshot save path", .option_key = "Path/Screenshot", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 691},
	{.page_id = "video", .group = "Script Resolution", .label = "Use resolution of first video opened", .option_key = "Subtitle/Default Resolution/Auto", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 694},
	{.page_id = "video", .group = "Script Resolution", .label = "Default width", .option_key = "Subtitle/Default Resolution/Width", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 695},
	{.page_id = "video", .group = "Script Resolution", .label = "Default height", .option_key = "Subtitle/Default Resolution/Height", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 696},
	{.page_id = "video", .group = "Script Resolution", .label = "Match video resolution on open", .option_key = "Video/Script Resolution Mismatch", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 711},
	{.page_id = "visualTools", .group = "Options", .label = "Use Skia video tools (restart required)", .option_key = "Video/Skia Tools/Enabled", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(AEGISUB_WITH_SKIA_VIDEO_TOOLS))", .source_line = 725},
	{.page_id = "visualTools", .group = "Options", .label = "Only show visual tools when mouse is over video", .option_key = "Tool/Visual/Autohide", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 732},
	{.page_id = "visualTools", .group = "Options", .label = "Coordinate font size", .option_key = "Tool/Visual/Coordinate Font Size", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 733},
	{.page_id = "visualTools", .group = "Perspective", .label = "Fit Text", .option_key = "Tool/Visual/Perspective/Fit Text", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 736},
	{.page_id = "visualTools", .group = "Perspective", .label = "Fax + Frz Only", .option_key = "Tool/Visual/Perspective/Fax Frz Only", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 739},
	{.page_id = "visualTools", .group = "Perspective", .label = "Decimal places", .option_key = "Tool/Visual/Perspective/Decimal Places", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 744},
	{.page_id = "visualTools", .group = "Perspective", .label = "Shape tolerance (pixels)", .option_key = "Tool/Visual/Perspective/Shape Tolerance", .kind = PreferencesPlaceholderKind::Decimal, .source_guard = "", .source_line = 752},
	{.page_id = "visualTools", .group = "Nudge", .label = "Rotate step (degrees)", .option_key = "Tool/Visual/Nudge/Rotate Step", .kind = PreferencesPlaceholderKind::Decimal, .source_guard = "", .source_line = 759},
	{.page_id = "visualTools", .group = "Nudge", .label = "Rotate large step (degrees)", .option_key = "Tool/Visual/Nudge/Rotate Step Large", .kind = PreferencesPlaceholderKind::Decimal, .source_guard = "", .source_line = 760},
	{.page_id = "visualTools", .group = "Nudge", .label = "Scale step (percent)", .option_key = "Tool/Visual/Nudge/Scale Step", .kind = PreferencesPlaceholderKind::Decimal, .source_guard = "", .source_line = 761},
	{.page_id = "visualTools", .group = "Nudge", .label = "Scale large step (percent)", .option_key = "Tool/Visual/Nudge/Scale Step Large", .kind = PreferencesPlaceholderKind::Decimal, .source_guard = "", .source_line = 762},
	{.page_id = "visualTools", .group = "Nudge", .label = "Origin step (pixels)", .option_key = "Tool/Visual/Nudge/Origin Step", .kind = PreferencesPlaceholderKind::Decimal, .source_guard = "", .source_line = 763},
	{.page_id = "visualTools", .group = "Nudge", .label = "Origin large step (pixels)", .option_key = "Tool/Visual/Nudge/Origin Step Large", .kind = PreferencesPlaceholderKind::Decimal, .source_guard = "", .source_line = 764},
	{.page_id = "visualTools", .group = "Nudge", .label = "Perspective quad step (pixels)", .option_key = "Tool/Visual/Nudge/Perspective Step", .kind = PreferencesPlaceholderKind::Decimal, .source_guard = "", .source_line = 765},
	{.page_id = "visualTools", .group = "Nudge", .label = "Perspective quad large step (pixels)", .option_key = "Tool/Visual/Nudge/Perspective Step Large", .kind = PreferencesPlaceholderKind::Decimal, .source_guard = "", .source_line = 766},
	{.page_id = "interface", .group = "Edit Box", .label = "Use styled edit box", .option_key = "Subtitle/Use STC", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 782},
	{.page_id = "interface", .group = "Edit Box", .label = "Enable call tips", .option_key = "App/Call Tips", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 783},
	{.page_id = "interface", .group = "Edit Box", .label = "Overwrite in time boxes", .option_key = "Subtitle/Time Edit/Insert Mode", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 785},
	{.page_id = "interface", .group = "Edit Box", .label = "Enable syntax highlighting", .option_key = "Subtitle/Highlight/Syntax", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 787},
	{.page_id = "interface", .group = "Edit Box", .label = "Show color swatches on color tags", .option_key = "Subtitle/Highlight/Color Swatches", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 788},
	{.page_id = "interface", .group = "Edit Box", .label = "Use DirectWrite for styled edit box (experimental)", .option_key = "Subtitle/Edit Box/Use DirectWrite", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC)) && (defined(__WXMSW__))", .source_line = 791},
	{.page_id = "interface", .group = "Edit Box", .label = "Dictionaries path", .option_key = "Path/Dictionary", .kind = PreferencesPlaceholderKind::Directory, .source_guard = "", .source_line = 794},
	{.page_id = "interface", .group = "Edit Box", .label = "Edit box height", .option_key = "Subtitle/Edit Box/Display Height", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 796},
	{.page_id = "interface", .group = "Edit Box", .label = "Margin spin step", .option_key = "Subtitle/Edit Box/Margin Spin Step", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 797},
	{.page_id = "interface", .group = "Character Markers", .label = "Show normal spaces", .option_key = "Subtitle/Edit Box/Character Markers/Show/Space", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 801},
	{.page_id = "interface", .group = "Character Markers", .label = "Show ideographic spaces", .option_key = "Subtitle/Edit Box/Character Markers/Show/Ideographic Space", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 802},
	{.page_id = "interface", .group = "Character Markers", .label = "Show no-break and other Unicode spaces", .option_key = "Subtitle/Edit Box/Character Markers/Show/Unicode Whitespace", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 803},
	{.page_id = "interface", .group = "Character Markers", .label = "Show CR/LF", .option_key = "Subtitle/Edit Box/Character Markers/Show/Line Endings", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 804},
	{.page_id = "interface", .group = "Character Markers", .label = "Show control characters", .option_key = "Subtitle/Edit Box/Character Markers/Show/Control Characters", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 805},
	{.page_id = "interface", .group = "Character Markers", .label = "Show Unicode invisible characters", .option_key = "Subtitle/Edit Box/Character Markers/Show/Invisible Characters", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 806},
	{.page_id = "interface", .group = "Character Error Highlights", .label = "Enable character error highlights", .option_key = "Subtitle/Edit Box/Character Markers/Error/Enabled", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 809},
	{.page_id = "interface", .group = "Character Error Highlights", .label = "Mark normal spaces as errors", .option_key = "Subtitle/Edit Box/Character Markers/Error/Space", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 810},
	{.page_id = "interface", .group = "Character Error Highlights", .label = "Mark ideographic spaces as errors", .option_key = "Subtitle/Edit Box/Character Markers/Error/Ideographic Space", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 811},
	{.page_id = "interface", .group = "Character Error Highlights", .label = "Mark no-break spaces as errors", .option_key = "Subtitle/Edit Box/Character Markers/Error/No-Break Space", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 812},
	{.page_id = "interface", .group = "Character Error Highlights", .label = "Mark other Unicode whitespace as errors", .option_key = "Subtitle/Edit Box/Character Markers/Error/Other Unicode Whitespace", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 813},
	{.page_id = "interface", .group = "Character Error Highlights", .label = "Mark CR/LF as errors", .option_key = "Subtitle/Edit Box/Character Markers/Error/Line Endings", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 814},
	{.page_id = "interface", .group = "Character Error Highlights", .label = "Mark TAB as errors", .option_key = "Subtitle/Edit Box/Character Markers/Error/Tab", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 815},
	{.page_id = "interface", .group = "Character Error Highlights", .label = "Mark other control characters as errors", .option_key = "Subtitle/Edit Box/Character Markers/Error/Other Control Characters", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 816},
	{.page_id = "interface", .group = "Character Error Highlights", .label = "Mark bidi control characters as errors", .option_key = "Subtitle/Edit Box/Character Markers/Error/Bidi Controls", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 817},
	{.page_id = "interface", .group = "Character Error Highlights", .label = "Mark join control characters as errors", .option_key = "Subtitle/Edit Box/Character Markers/Error/Join Controls", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 818},
	{.page_id = "interface", .group = "Character Error Highlights", .label = "Mark other invisible characters as errors", .option_key = "Subtitle/Edit Box/Character Markers/Error/Other Invisible Characters", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 819},
	{.page_id = "interface", .group = "Character Error Highlights", .label = "Join control context policy", .option_key = "Subtitle/Edit Box/Character Markers/Error/Join Control Context Policy", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "(defined(WITH_WXSTC))", .source_line = 825},
	{.page_id = "interface", .group = "Character Error Highlights", .label = "Variation selector context policy", .option_key = "Subtitle/Edit Box/Character Markers/Error/Variation Selector Context Policy", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "(defined(WITH_WXSTC))", .source_line = 826},
	{.page_id = "interface", .group = "Character Counter", .label = "Maximum characters per line", .option_key = "Subtitle/Character Limit", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 853},
	{.page_id = "interface", .group = "Character Counter", .label = "Characters Per Second Warning Threshold", .option_key = "Subtitle/Character Counter/CPS Warning Threshold", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 854},
	{.page_id = "interface", .group = "Character Counter", .label = "Characters Per Second Error Threshold", .option_key = "Subtitle/Character Counter/CPS Error Threshold", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 855},
	{.page_id = "interface", .group = "Character Counter", .label = "Show CPS with one decimal place", .option_key = "Subtitle/Character Counter/Show Decimal CPS", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 858},
	{.page_id = "interface", .group = "Grid", .label = "Use Skia subtitle grid (restart required)", .option_key = "Subtitle/Grid/Skia/Enabled", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(AEGISUB_WITH_SKIA_SUBTITLE_GRID))", .source_line = 862},
	{.page_id = "interface", .group = "Grid", .label = "Use ClearType in Skia subtitle grid", .option_key = "Subtitle/Grid/Skia/ClearType", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(AEGISUB_WITH_SKIA_SUBTITLE_GRID)) && (defined(__WXMSW__))", .source_line = 869},
	{.page_id = "interface", .group = "Grid", .label = "Focus grid on click", .option_key = "Subtitle/Grid/Focus Allow", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 877},
	{.page_id = "interface", .group = "Grid", .label = "Highlight visible subtitles", .option_key = "Subtitle/Grid/Highlight Subtitles in Frame", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 878},
	{.page_id = "interface", .group = "Grid", .label = "Hide overrides symbol", .option_key = "Subtitle/Grid/Hide Overrides Char", .kind = PreferencesPlaceholderKind::Text, .source_guard = "", .source_line = 879},
	{.page_id = "interface", .group = "Grid", .label = "Font — Font Face", .option_key = "Subtitle/Grid/Font Face", .kind = PreferencesPlaceholderKind::FontFace, .source_guard = "", .source_line = 881},
	{.page_id = "interface", .group = "Grid", .label = "Font — Font Size", .option_key = "Subtitle/Grid/Font Size", .kind = PreferencesPlaceholderKind::FontSize, .source_guard = "", .source_line = 881},
	{.page_id = "interface", .group = "Translation Assistant", .label = "Skip over whitespace", .option_key = "Tool/Translation Assistant/Skip Whitespace", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 884},
	{.page_id = "colors", .group = "Audio Display", .label = "Play cursor", .option_key = "Colour/Audio Display/Play Cursor", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 906},
	{.page_id = "colors", .group = "Audio Display", .label = "Line boundary start", .option_key = "Colour/Audio Display/Line boundary Start", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 907},
	{.page_id = "colors", .group = "Audio Display", .label = "Line boundary end", .option_key = "Colour/Audio Display/Line boundary End", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 908},
	{.page_id = "colors", .group = "Audio Display", .label = "Line boundary inactive line", .option_key = "Colour/Audio Display/Line Boundary Inactive Line", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 909},
	{.page_id = "colors", .group = "Audio Display", .label = "Syllable boundaries", .option_key = "Colour/Audio Display/Syllable Boundaries", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 910},
	{.page_id = "colors", .group = "Audio Display", .label = "Seconds boundaries", .option_key = "Colour/Audio Display/Seconds Line", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 911},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Background", .option_key = "Colour/Subtitle/Background", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 914},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Normal", .option_key = "Colour/Subtitle/Syntax/Normal", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 915},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Comments", .option_key = "Colour/Subtitle/Syntax/Comment", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 917},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Drawing commands", .option_key = "Colour/Subtitle/Syntax/Drawing Command", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 918},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Drawing X coordinates", .option_key = "Colour/Subtitle/Syntax/Drawing X", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 919},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Drawing Y coordinates", .option_key = "Colour/Subtitle/Syntax/Drawing Y", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 920},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Underline drawing curve endpoints", .option_key = "Colour/Subtitle/Syntax/Underline/Drawing Endpoint", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_WXSTC))", .source_line = 921},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Brackets", .option_key = "Colour/Subtitle/Syntax/Brackets", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 922},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Slashes and Parentheses", .option_key = "Colour/Subtitle/Syntax/Slashes", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 923},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Tags", .option_key = "Colour/Subtitle/Syntax/Tags", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 924},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Parameters", .option_key = "Colour/Subtitle/Syntax/Parameters", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 925},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Error", .option_key = "Colour/Subtitle/Syntax/Error", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 926},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Error Background", .option_key = "Colour/Subtitle/Syntax/Background/Error", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 927},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Line Break", .option_key = "Colour/Subtitle/Syntax/Line Break", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 928},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Karaoke templates", .option_key = "Colour/Subtitle/Syntax/Karaoke Template", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 929},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Karaoke variables", .option_key = "Colour/Subtitle/Syntax/Karaoke Variable", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 930},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Character marker", .option_key = "Colour/Subtitle/Character Marker", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 931},
	{.page_id = "colors", .group = "Syntax Highlighting", .label = "Character marker error", .option_key = "Colour/Subtitle/Character Marker Error", .kind = PreferencesPlaceholderKind::Color, .source_guard = "(defined(WITH_WXSTC))", .source_line = 932},
	{.page_id = "colors", .group = "Audio Color Schemes", .label = "Spectrum", .option_key = "Colour/Audio Display/Spectrum", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 937},
	{.page_id = "colors", .group = "Audio Color Schemes", .label = "Waveform", .option_key = "Colour/Audio Display/Waveform", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 938},
	{.page_id = "colors", .group = "Subtitle Grid", .label = "Standard foreground", .option_key = "Colour/Subtitle Grid/Standard", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 941},
	{.page_id = "colors", .group = "Subtitle Grid", .label = "Standard background", .option_key = "Colour/Subtitle Grid/Background/Background", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 942},
	{.page_id = "colors", .group = "Subtitle Grid", .label = "Selection foreground", .option_key = "Colour/Subtitle Grid/Selection", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 943},
	{.page_id = "colors", .group = "Subtitle Grid", .label = "Selection background", .option_key = "Colour/Subtitle Grid/Background/Selection", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 944},
	{.page_id = "colors", .group = "Subtitle Grid", .label = "Collision foreground", .option_key = "Colour/Subtitle Grid/Collision", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 945},
	{.page_id = "colors", .group = "Subtitle Grid", .label = "In frame background", .option_key = "Colour/Subtitle Grid/Background/Inframe", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 946},
	{.page_id = "colors", .group = "Subtitle Grid", .label = "Comment background", .option_key = "Colour/Subtitle Grid/Background/Comment", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 947},
	{.page_id = "colors", .group = "Subtitle Grid", .label = "Selected comment background", .option_key = "Colour/Subtitle Grid/Background/Selected Comment", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 948},
	{.page_id = "colors", .group = "Subtitle Grid", .label = "Header background", .option_key = "Colour/Subtitle Grid/Header", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 949},
	{.page_id = "colors", .group = "Subtitle Grid", .label = "Left Column", .option_key = "Colour/Subtitle Grid/Left Column", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 950},
	{.page_id = "colors", .group = "Subtitle Grid", .label = "Active Line Border", .option_key = "Colour/Subtitle Grid/Active Border", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 951},
	{.page_id = "colors", .group = "Subtitle Grid", .label = "Lines", .option_key = "Colour/Subtitle Grid/Lines", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 952},
	{.page_id = "colors", .group = "Subtitle Grid", .label = "CPS Error", .option_key = "Colour/Subtitle Grid/CPS Error", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 953},
	{.page_id = "colors", .group = "Visual Typesetting Tools", .label = "Primary Lines", .option_key = "Colour/Visual Tools/Lines Primary", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 956},
	{.page_id = "colors", .group = "Visual Typesetting Tools", .label = "Secondary Lines", .option_key = "Colour/Visual Tools/Lines Secondary", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 957},
	{.page_id = "colors", .group = "Visual Typesetting Tools", .label = "Primary Highlight", .option_key = "Colour/Visual Tools/Highlight Primary", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 958},
	{.page_id = "colors", .group = "Visual Typesetting Tools", .label = "Secondary Highlight", .option_key = "Colour/Visual Tools/Highlight Secondary", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 959},
	{.page_id = "colors", .group = "Visual Typesetting Tools", .label = "Perspective Invalid Line", .option_key = "Colour/Visual Tools/Perspective Invalid Line", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 960},
	{.page_id = "colors", .group = "Visual Typesetting Tools", .label = "Perspective Invalid Handle", .option_key = "Colour/Visual Tools/Perspective Invalid Handle", .kind = PreferencesPlaceholderKind::Color, .source_guard = "", .source_line = 961},
	{.page_id = "colors", .group = "Visual Typesetting Tools", .label = "Shaded Area", .option_key = "Colour/Visual Tools/Shaded Area Alpha", .kind = PreferencesPlaceholderKind::Decimal, .source_guard = "", .source_line = 962},
	{.page_id = "commandsBar", .group = "Options", .label = "Show command button row", .option_key = "Subtitle/Edit Box/Command Buttons/Enabled", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 893},
	{.page_id = "commandsBar", .group = "Commands Bar", .label = "Display Name | Command | Description (model not connected)", .option_key = "", .kind = PreferencesPlaceholderKind::Structure, .source_guard = "", .source_line = 1400},
	{.page_id = "hotkeys", .group = "Hotkeys", .label = "Search; New; Edit; Delete (model not connected)", .option_key = "", .kind = PreferencesPlaceholderKind::Structure, .source_guard = "", .source_line = 1556},
	{.page_id = "hotkeys", .group = "Hotkeys", .label = "Context / Hotkey | Command | Description (model not connected)", .option_key = "", .kind = PreferencesPlaceholderKind::Structure, .source_guard = "", .source_line = 1570},
	{.page_id = "backup", .group = "Automatic Save", .label = "Enable", .option_key = "App/Auto/Save", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 971},
	{.page_id = "backup", .group = "Automatic Save", .label = "Interval in seconds", .option_key = "App/Auto/Save Every Seconds", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 974},
	{.page_id = "backup", .group = "Automatic Save", .label = "Path", .option_key = "Path/Auto/Save", .kind = PreferencesPlaceholderKind::Directory, .source_guard = "", .source_line = 975},
	{.page_id = "backup", .group = "Automatic Save", .label = "Autosave after every change", .option_key = "App/Auto/Save on Every Change", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 976},
	{.page_id = "backup", .group = "Automatic Backup", .label = "Enable", .option_key = "App/Auto/Backup", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 979},
	{.page_id = "backup", .group = "Automatic Backup", .label = "Path", .option_key = "Path/Auto/Backup", .kind = PreferencesPlaceholderKind::Directory, .source_guard = "", .source_line = 981},
	{.page_id = "backup", .group = "External Changes", .label = "Detect external modifications to open subtitle files", .option_key = "App/Auto/Reload External Changes", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 984},
	{.page_id = "automation", .group = "General", .label = "Base path", .option_key = "Path/Automation/Base", .kind = PreferencesPlaceholderKind::Text, .source_guard = "", .source_line = 1000},
	{.page_id = "automation", .group = "General", .label = "Include path", .option_key = "Path/Automation/Include", .kind = PreferencesPlaceholderKind::Text, .source_guard = "", .source_line = 1001},
	{.page_id = "automation", .group = "General", .label = "Auto-load path", .option_key = "Path/Automation/Autoload", .kind = PreferencesPlaceholderKind::Text, .source_guard = "", .source_line = 1002},
	{.page_id = "automation", .group = "General", .label = "Trace level", .option_key = "Automation/Trace Level", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 1006},
	{.page_id = "automation", .group = "General", .label = "Autoreload on Export", .option_key = "Automation/Autoreload Mode", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 1010},
	{.page_id = "automation", .group = "Live Debug", .label = "Listen port (0 = auto)", .option_key = "Automation/Debug/Listen Port", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 1013},
	{.page_id = "automation", .group = "Live Debug", .label = "Require attach token", .option_key = "Automation/Debug/Require Token", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 1014},
	{.page_id = "automation", .group = "Live Debug", .label = "Attach token (blank = auto-generate)", .option_key = "Automation/Debug/Token", .kind = PreferencesPlaceholderKind::Text, .source_guard = "", .source_line = 1015},
	{.page_id = "automation", .group = "Lua Workspace", .label = "Enable LuaLS", .option_key = "Automation/Lua Workspace/Enable LuaLS", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 1019},
	{.page_id = "automation", .group = "Lua Workspace", .label = "LuaLS directory", .option_key = "Automation/Lua Workspace/LuaLS Directory", .kind = PreferencesPlaceholderKind::Directory, .source_guard = "", .source_line = 1021},
	{.page_id = "automation", .group = "Lua Workspace", .label = "Wrap editor lines to window width", .option_key = "Automation/Lua Workspace/Editor/Wrap", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "", .source_line = 1022},
	{.page_id = "automation", .group = "Lua Workspace", .label = "Font — Font Face", .option_key = "Automation/Lua Workspace/Editor/Font Face", .kind = PreferencesPlaceholderKind::FontFace, .source_guard = "", .source_line = 1024},
	{.page_id = "automation", .group = "Lua Workspace", .label = "Font — Font Size", .option_key = "Automation/Lua Workspace/Editor/Font Size", .kind = PreferencesPlaceholderKind::FontSize, .source_guard = "", .source_line = 1024},
	{.page_id = "advanced", .group = "General", .label = "Changing these settings might result in bugs and/or crashes. Do not touch these unless you know what you are doing.", .option_key = "", .kind = PreferencesPlaceholderKind::Notice, .source_guard = "", .source_line = 1032},
	{.page_id = "advancedAudio", .group = "Expert", .label = "Audio provider", .option_key = "Audio/Provider", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 1051},
	{.page_id = "advancedAudio", .group = "Expert", .label = "Audio player", .option_key = "Audio/Player", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 1054},
	{.page_id = "advancedAudio", .group = "Cache", .label = "Cache type", .option_key = "Audio/Cache/Type", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 1059},
	{.page_id = "advancedAudio", .group = "Cache", .label = "Path", .option_key = "Audio/Cache/HD/Location", .kind = PreferencesPlaceholderKind::Directory, .source_guard = "", .source_line = 1060},
	{.page_id = "advancedAudio", .group = "Spectrum Cache", .label = "Cache memory max (MB)", .option_key = "Audio/Renderer/Spectrum/Memory Max", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 1063},
	{.page_id = "advancedAudio", .group = "Avisynth", .label = "Avisynth down-mixer", .option_key = "Audio/Downmixer", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "(defined(WITH_AVISYNTH))", .source_line = 1069},
	{.page_id = "advancedAudio", .group = "Avisynth", .label = "Force sample rate", .option_key = "Provider/Audio/AVS/Sample Rate", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "(defined(WITH_AVISYNTH))", .source_line = 1070},
	{.page_id = "advancedAudio", .group = "FFmpegSource", .label = "Audio indexing error handling mode", .option_key = "Provider/Audio/FFmpegSource/Decode Error Handling", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "(defined(WITH_FFMS2))", .source_line = 1078},
	{.page_id = "advancedAudio", .group = "FFmpegSource", .label = "Always index all audio tracks", .option_key = "Provider/FFmpegSource/Index All Tracks", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_FFMS2))", .source_line = 1080},
	{.page_id = "advancedAudio", .group = "FFmpegSource", .label = "Downmix to 16bit mono audio", .option_key = "Provider/Audio/FFmpegSource/Downmix", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_FFMS2))", .source_line = 1081},
	{.page_id = "advancedAudio", .group = "LsmasNative", .label = "Downmix to 16bit mono audio", .option_key = "Provider/Audio/LsmasNative/Downmix", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_LSMASNATIVE))", .source_line = 1086},
	{.page_id = "advancedAudio", .group = "Portaudio", .label = "Portaudio device", .option_key = "Player/Audio/PortAudio/Device Name", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "(defined(WITH_PORTAUDIO))", .source_line = 1091},
	{.page_id = "advancedAudio", .group = "OSS", .label = "OSS Device", .option_key = "Player/Audio/OSS/Device", .kind = PreferencesPlaceholderKind::Directory, .source_guard = "(defined(WITH_OSS))", .source_line = 1096},
	{.page_id = "advancedAudio", .group = "DirectSound / XAudio2", .label = "Buffer latency", .option_key = "Player/Audio/DirectSound/Buffer Latency", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "(defined(WITH_DIRECTSOUND) || defined(WITH_XAUDIO2))", .source_line = 1107},
	{.page_id = "advancedAudio", .group = "DirectSound / XAudio2", .label = "Buffer length", .option_key = "Player/Audio/DirectSound/Buffer Length", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "(defined(WITH_DIRECTSOUND) || defined(WITH_XAUDIO2))", .source_line = 1108},
	{.page_id = "advancedVideo", .group = "Expert", .label = "Video provider", .option_key = "Video/Provider", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 1122},
	{.page_id = "advancedVideo", .group = "Expert", .label = "Video renderer", .option_key = "Video/Renderer/Backend", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 1128},
	{.page_id = "advancedVideo", .group = "Expert", .label = "Subtitles provider", .option_key = "Subtitle/Provider", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "", .source_line = 1131},
	{.page_id = "advancedVideo", .group = "Video", .label = "Frame cache memory max (MB)", .option_key = "Provider/Video/Cache/Size", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "", .source_line = 1134},
	{.page_id = "advancedVideo", .group = "Avisynth", .label = "Allow pre-2.56a Avisynth", .option_key = "Provider/Avisynth/Allow Ancient", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_AVISYNTH))", .source_line = 1138},
	{.page_id = "advancedVideo", .group = "Avisynth", .label = "Avisynth runtime library path", .option_key = "Provider/Avisynth/Runtime Path", .kind = PreferencesPlaceholderKind::File, .source_guard = "(defined(WITH_AVISYNTH))", .source_line = 1139},
	{.page_id = "advancedVideo", .group = "Avisynth", .label = "Avisynth memory limit", .option_key = "Provider/Avisynth/Memory Max", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "(defined(WITH_AVISYNTH))", .source_line = 1148},
	{.page_id = "advancedVideo", .group = "FFmpegSource", .label = "Debug log verbosity", .option_key = "Provider/FFmpegSource/Log Level", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "(defined(WITH_FFMS2))", .source_line = 1156},
	{.page_id = "advancedVideo", .group = "FFmpegSource", .label = "Decoding threads", .option_key = "Provider/Video/FFmpegSource/Decoding Threads", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "(defined(WITH_FFMS2))", .source_line = 1158},
	{.page_id = "advancedVideo", .group = "FFmpegSource", .label = "Enable unsafe seeking", .option_key = "Provider/Video/FFmpegSource/Unsafe Seeking", .kind = PreferencesPlaceholderKind::Boolean, .source_guard = "(defined(WITH_FFMS2))", .source_line = 1159},
	{.page_id = "advancedVideo", .group = "LsmasNative", .label = "Decoding threads", .option_key = "Provider/Video/LsmasNative/Decoding Threads", .kind = PreferencesPlaceholderKind::Integer, .source_guard = "(defined(WITH_LSMASNATIVE))", .source_line = 1164},
	{.page_id = "advancedVideo", .group = "SceneChange", .label = "SceneChange backend", .option_key = "Provider/SceneChange/Backend", .kind = PreferencesPlaceholderKind::Choice, .source_guard = "(defined(WITH_SCENECHANGE))", .source_line = 1171},
};
std::string FormatColor(agi::Color const& color) {
	return color.GetHexFormatted() + " / A:" + std::to_string(color.a);
}
std::string FormatDouble(double value) {
	std::ostringstream out;
	out.imbue(std::locale::classic());
	out << std::setprecision(std::numeric_limits<double>::max_digits10) << value;
	return out.str();
}
void ValidateType(PreferencesPlaceholderField const& field, agi::OptionType type) {
	bool matches = false;
	switch (field.kind) {
		case PreferencesPlaceholderKind::Boolean: matches = type == agi::OptionType::Bool; break;
		case PreferencesPlaceholderKind::Integer:
		case PreferencesPlaceholderKind::FontSize: matches = type == agi::OptionType::Int; break;
		case PreferencesPlaceholderKind::Decimal: matches = type == agi::OptionType::Double; break;
		case PreferencesPlaceholderKind::Color: matches = type == agi::OptionType::Color; break;
		case PreferencesPlaceholderKind::Choice: matches = type == agi::OptionType::String || type == agi::OptionType::Int; break;
		case PreferencesPlaceholderKind::Text:
		case PreferencesPlaceholderKind::Directory:
		case PreferencesPlaceholderKind::File:
		case PreferencesPlaceholderKind::FontFace: matches = type == agi::OptionType::String; break;
		case PreferencesPlaceholderKind::Structure:
		case PreferencesPlaceholderKind::Notice: break;
	}
	if (!matches)
		throw std::logic_error("Unexpected preferences option type: " + std::string(field.option_key));
}
std::string FormatValue(agi::OptionValue const& value) {
	switch (value.GetType()) {
		case agi::OptionType::Bool: return value.GetBool() ? "true" : "false";
		case agi::OptionType::Int: return std::to_string(value.GetInt());
		case agi::OptionType::Double: return FormatDouble(value.GetDouble());
		case agi::OptionType::String: return value.GetString();
		case agi::OptionType::Color: return FormatColor(value.GetColor());
		default: throw std::logic_error("Unexpected preferences scalar option type: " + value.GetName());
	}
}
}
std::span<PreferencesPreviewPage const> PreferencesPreviewPages() { return pages; }
std::span<PreferencesPlaceholderField const> PreferencesPlaceholderFields() { return fields; }
std::vector<PreferencesPlaceholderSnapshot> ReadPreferencesPlaceholderSnapshot(agi::Options& options) {
	std::vector<PreferencesPlaceholderSnapshot> snapshot;
	snapshot.reserve(std::size(fields));
	for (std::size_t index = 0; index < std::size(fields); ++index) {
		auto const& field = fields[index];
		if (field.kind == PreferencesPlaceholderKind::Notice) {
			snapshot.push_back({.field_index = index, .status = PreferencesPlaceholderStatus::Available, .value = field.label});
			continue;
		}
		if (field.kind == PreferencesPlaceholderKind::Structure) {
			snapshot.push_back({.field_index = index, .status = PreferencesPlaceholderStatus::ModelUnavailable, .value = "Unavailable — model not connected"});
			continue;
		}
		agi::OptionValue const *value = nullptr;
		try {
			value = options.Get(field.option_key);
		}
		catch (agi::InternalError const& error) {
			if (error.GetMessage() != "Option value not found: " + std::string(field.option_key))
				throw;
			snapshot.push_back({.field_index = index, .status = PreferencesPlaceholderStatus::Missing, .value = "Unavailable — option missing"});
			continue;
		}
		ValidateType(field, value->GetType());
		snapshot.push_back({.field_index = index, .status = PreferencesPlaceholderStatus::Available, .value = FormatValue(*value)});
	}
	return snapshot;
}
}
