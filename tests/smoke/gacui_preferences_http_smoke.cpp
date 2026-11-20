#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"
#include "gacui_grid_content_observation.h"
#include "AegisubColorSwatch.h"
#include "AegisubIntegerSpinner.h"
#include "AegisubPreferences.h"
#include "AegisubSubtitleGridRow.h"
#include "ui/gacui/dummy_video_dialog.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/audio_window.h"
#include "ui/gacui/audio_waveform.h"
#include "ui/gacui/audio_seconds_markers.h"
#include "include/aegisub/audio_player.h"
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
#include "ui/gacui/audio_skia_view.h"
#include "skia/audio/skia_audio_presenter.h"
#endif
#include "ui/gacui/video_jump_dialog.h"
#include "ui/gacui/video_slider_keyframes.h"
#include "app_runtime.h"
#include "font_family_catalog_cache.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style.h"
#include "ass_attachment.h"
#include "options.h"
#include "audio_provider_factory.h"
#include "video_provider_manager.h"
#include "include/aegisub/video_provider.h"
#include "video_frame.h"
#include "include/aegisub/audio_player.h"
#include "perf_trace.h"
#include "provider_index_cache.h"
#include "ffmpegsource_common.h"
#include "ui/gacui/single_choice_dialog.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/workspace_window.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/preferences_dialog.h"
#include "ui/gacui/translation_assistant_dialog.h"
#include "ui/gacui/automation_manager_dialog.h"
#include "ui/gacui/keyboard_shortcuts.h"
#include "ui/gacui/style_manager_dialog.h"
#include "ui/gacui/style_editor_dialog.h"
#include "ui/gacui/color_picker_dialog.h"
#include "ui/gacui/font_picker_dialog.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/preferences_placeholders.h"
#include "ui/gacui/numeric_spinner.h"
#include "ui/gacui/native_bitmaps.h"
#include "libresrc/bitmap.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/localization.h"
#include "ui/gacui/ui_services.h"
#include <libaegisub/fs.h>
#include <libaegisub/audio/provider.h>
#include <libaegisub/access.h>
#include <libaegisub/path.h>
#include <libaegisub/exception.h>
#include <libaegisub/color.h>
#include <libaegisub/cajun/writer.h>
#include <libaegisub/json.h>
#include <libaegisub/option_value.h>
#include <libaegisub/hotkey.h>
#include <libaegisub/scope_exit.h>
#include <map>
#include <array>
#include <initializer_list>
#include <set>
#include <string_view>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <exception>
#include <iomanip>
#include <limits>
#include <wincodec.h>
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
using namespace aegisub::gacui::smoke;
std::string Narrow(WString const& text) {
	auto bytes = wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
std::string Json(std::string const& text) {
	std::string result = "\"";
	for (unsigned char byte : text) {
		if (byte == '\\' || byte == '"')
			result += '\\';
		if (byte == '\n')
			result += "\\n";
		else if (byte == '\r')
			result += "\\r";
		else if (byte == '\t')
			result += "\\t";
		else
			result += static_cast<char>(byte);
	}
	return result + '"';
}
#if defined(WITH_DIRECTSOUND) || defined(WITH_XAUDIO2)
constexpr bool audio_buffer_available = true;
#else
constexpr bool audio_buffer_available = false;
#endif
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
constexpr bool spectrum_cache_available = true;
#else
constexpr bool spectrum_cache_available = false;
#endif
#ifdef WITH_FFMS2
constexpr bool ffms_available = true;
#else
constexpr bool ffms_available = false;
#endif
#ifdef WITH_LSMASNATIVE
constexpr bool lsmas_available = true;
#else
constexpr bool lsmas_available = false;
#endif
#ifdef WITH_SCENECHANGE
constexpr bool scene_available = true;
#else
constexpr bool scene_available = false;
#endif
std::string FixtureFailureText(std::exception_ptr const& failure) {
	try {
		std::rethrow_exception(failure);
	}
	catch (vl::Error const& exception) {
		return Narrow(WString(exception.Description()));
	}
	catch (vl::Exception const& exception) {
		return Narrow(exception.Message());
	}
	catch (agi::Exception const& exception) {
		return exception.GetMessage();
	}
	catch (...) {
		return FailureText(failure);
	}
}
#ifdef WITH_FFMS2
std::string ObserveFFMSIndex(agi::fs::path const& path) {
	auto const cache = aegisub::provider_index_cache::BuildFilename(path, "?local/ffms2cache/", ".ffindex");
	std::array<char, 4096> error_buffer{};
	FFMS_ErrorInfo error_info{};
	error_info.Buffer = error_buffer.data();
	error_info.BufferSize = static_cast<int>(error_buffer.size());
	auto const cache_utf8 = agi::fs::PathToString(cache);
	auto const path_utf8 = agi::fs::PathToString(path);
	std::unique_ptr<FFMS_Index, decltype(ffms::DestroyIndex)> index(ffms::ReadIndex(cache_utf8.c_str(), &error_info), ffms::DestroyIndex);
	Require(index != nullptr, "Real FFMS audio open must produce a readable index");
	Require(ffms::IndexBelongsToFile(index.get(), path_utf8.c_str(), &error_info) == 0, "Observed FFMS index must belong to the opened media");
	std::unique_ptr<FFMS_Indexer, decltype(ffms::CancelIndexing)> indexer(ffms::CreateIndexer(path_utf8.c_str(), &error_info), ffms::CancelIndexing);
	Require(indexer != nullptr, "Real FFMS media track inventory unavailable");
	auto const library_path = std::filesystem::path(ffms::GetLoadedLibrary());
	auto module = GetModuleHandleW(library_path.c_str());
	Require(module != nullptr, "Already loaded FFMS module unavailable for read-only diagnostics");
	auto get_log_level = reinterpret_cast<decltype(&FFMS_GetLogLevel)>(GetProcAddress(module, "FFMS_GetLogLevel"));
	Require(get_log_level != nullptr, "Already loaded FFMS module must expose its real log level getter");
	std::ostringstream result;
	result << R"({"cache_file":)" << Json(cache_utf8) << R"(,"error_handling":)" << static_cast<int>(ffms::GetErrorHandling(index.get()))
		   << R"(,"log_level":)" << get_log_level() << R"(,"tracks":[)";
	auto const count = ffms::GetNumTracksI(indexer.get());
	Require(count > 0 && count <= 64, "Representative FFMS track inventory must be bounded and nonempty");
	for (int track = 0; track < count; ++track) {
		if (track)
			result << ',';
		auto *indexed = ffms::GetTrackFromIndex(index.get(), track);
		Require(indexed != nullptr, "Real FFMS index track unavailable");
		result << R"({"index":)" << track << R"(,"type":)" << ffms::GetTrackTypeI(indexer.get(), track)
			   << R"(,"frames":)" << ffms::GetNumFrames(indexed) << '}';
	}
	result << "]}";
	return result.str();
}
#endif
generated::ColorSwatchButton* FindSwatch(GuiControl* control) {
	return dynamic_cast<generated::ColorSwatchButton*>(control->GetParent());
}

std::string ControlValue(GuiControl *control) {
	if (auto* swatch = FindSwatch(control)) {
		auto const color = swatch->GetSwatchColor();
		return agi::Color(color.r, color.g, color.b).GetHexFormatted();
	}
	if (auto *choice = dynamic_cast<GuiComboBoxListControl *>(control))
		return std::to_string(choice->GetSelectedIndex());
	if (auto *check = dynamic_cast<GuiSelectableButton *>(control))
		return check->GetSelected() ? "true" : "false";
	return Narrow(control->GetText());
}
class ObservedDialogs final : public FakeDialogService {
	GuiWindow *CreateOpenFileDialog(Ptr<IFileDialogViewModel> model, WString const& initial) override {
		file_model = model;
		file_name = nullptr;
		file_accept = nullptr;
		file = FakeDialogService::CreateOpenFileDialog(model, initial);
		if (std::filesystem::exists("backup-mode.txt")) {
			auto *dialog = file;
			file->WindowReadyToClose.AttachLambda([this, dialog](auto *, auto&) {
				if (!std::filesystem::exists("notification-close-boundary.txt"))
					return;
				std::filesystem::remove("notification-close-boundary.txt");
				auto *owner = GetApplication()->GetWindowFromNative(dialog->GetNativeWindow()->GetParent());
				Require(owner && !owner->GetEnabled() && owner->GetBlockedByModalWindow() && dialog->GetOpening() && dialog->GetEnabled() && !dialog->GetBlockedByModalWindow(),
						"Notification close-boundary fixture must run before SDK modal restoration");
				auto temporary = std::make_unique<GuiWindow>(theme::ThemeName::Window);
				auto retained = CreateNotificationSink(*temporary, notification_lifetime);
				temporary.reset();
				auto const before = message_generation;
				retained->ShowError("Disposed owner", "This must not open a message box");
				Require(message_generation == before, "Destroyed notification owner must not show with a still-live token");
				++disposed_notification_attempts;
				CreateNotificationSink(*owner, notification_lifetime)->ShowError("Close boundary", "Original close-boundary error retained");
				auto hidden = std::make_unique<GuiWindow>(theme::ThemeName::Window);
				Require(hidden->GetNativeWindow() && !hidden->GetOpening() && !hidden->GetDisposedFlag()->IsDisposed(),
						"Deferred destruction fixture requires a real native-alive hidden owner");
				auto pending = CreateNotificationSink(*hidden, notification_lifetime);
				auto const pending_before = message_generation;
				pending->ShowError("Hidden deferred owner", "This deferred message must never open");
				Require(message_generation == pending_before, "Hidden owner notification must actually wait for readiness");
				++hidden_deferred_started;
				hidden->WindowDestroying.AttachLambda([this](auto *, auto&) { ++hidden_deferred_destroying; });
				GetCurrentController()->WindowService()->DestroyNativeWindow(hidden->GetNativeWindow());
				hidden.reset();
				GetApplication()->InvokeInMainThread(nullptr, [this, pending_before] {
					Require(hidden_deferred_destroying == 1 && message_generation == pending_before,
							"Destroyed hidden owner must cancel its pending notification before the completion probe");
					++hidden_deferred_completed;
				});
			});
		}

		file->WindowClosed.AttachLambda([this](auto *, auto&) { file = nullptr; file_name = nullptr; file_accept = nullptr; });
		return file;
	}
	GuiWindow *CreateSaveFileDialog(Ptr<IFileDialogViewModel> model, WString const& initial) override {
		file_model = model;
		file_name = nullptr;
		file_accept = nullptr;
		file = FakeDialogService::CreateSaveFileDialog(model, initial);
		file->WindowClosed.AttachLambda([this](auto *, auto&) { file = nullptr; file_name = nullptr; file_accept = nullptr; });
		return file;
	}
	GuiWindow *CreateMessageBoxDialog(Ptr<IMessageBoxDialogViewModel> model) override {
		++message_generation;
		message = FakeDialogService::CreateMessageBoxDialog(model);
		yes = nullptr;
		no = nullptr;
		ok = nullptr;
		message_cancel = nullptr;
		message_text.clear();
		std::vector<GuiGraphicsComposition *> pending{message->GetBoundsComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *control = node->GetAssociatedControl(); control && control->GetText().Length() > 0)
				message_text += Narrow(control->GetText()) + "\n";
			if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl())) {
				if (button->GetText() == L"Yes")
					yes = button;
				if (button->GetText() == L"No")
					no = button;
				if (button->GetText() == L"OK")
					ok = button;
				if (button->GetText() == L"Cancel")
					message_cancel = button;
			}
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		message->WindowClosed.AttachLambda([this](auto *, auto&) { message = nullptr; yes = nullptr; no = nullptr; ok = nullptr; message_cancel = nullptr; });
		return message;
	}

	public:
	GuiWindow *message = nullptr;
	GuiWindow *file = nullptr;
	GuiSinglelineTextBox *file_name = nullptr;
	GuiButton *file_accept = nullptr;
	int file_accept_before = 0, file_accept_after = 0;
	Ptr<IFileDialogViewModel> file_model;
	bool file_active = false, file_accepted = false;
	agi::ui::Lifetime notification_lifetime = agi::ui::MakeLifetime();
	int file_returned = 0;
	int disposed_notification_attempts = 0;
	int open_transition_attempts = 0;
	int hidden_deferred_started = 0, hidden_deferred_destroying = 0, hidden_deferred_completed = 0;
	std::vector<std::string> file_names, file_full_paths;
	bool ShowFileDialog(INativeWindow *window, collections::List<WString>& selections, vint& filter_index, FileDialogTypes type,
						WString const& title, WString const& initial_name, WString const& initial_directory,
						WString const& extension, WString const& wildcard, FileDialogOptions options) override {
		file_active = true;
		auto finish = agi::make_scope_exit([this] { file_active = false; });
		file_accepted = FakeDialogService::ShowFileDialog(window, selections, filter_index, type, title, initial_name, initial_directory, extension, wildcard, options);
		file_names.clear();
		file_full_paths.clear();
		for (auto const& name : selections) {
			file_names.push_back(std::filesystem::path(name.Buffer()).filename().string());
			file_full_paths.push_back(Narrow(name));
		}
		++file_returned;
		return file_accepted;
	}
	GuiButton *yes = nullptr, *no = nullptr, *ok = nullptr, *message_cancel = nullptr;
	std::string message_text;
	int message_generation = 0;
};
class PreferencesDialogsPlugin : public Object, public IGuiPlugin {
	public:
	inline static PreferencesDialogsPlugin *instance = nullptr;
	ObservedDialogs dialogs;
	GUI_PLUGIN_NAME(Custom_PreferencesDialogsPlugin) { GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin); }
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(PreferencesDialogsPlugin)
class GatedFontCatalogSource final : public IFontFamilyCatalogSource {
	FontFamilyCatalogSourcePtr source = CreatePlatformFontFamilyCatalogSource();
	std::mutex mutex;
	std::condition_variable changed;
	bool held = true;

	public:
	std::atomic<bool> waiting{false};
	std::atomic<int> build_count{0}, completed{0};
	FontFamilyCatalogSourceInfo const& Info() const noexcept override { return source->Info(); }
	void Release() {
		std::scoped_lock lock(mutex);
		held = false;
		changed.notify_all();
	}
	void Hold() {
		std::scoped_lock lock(mutex);
		held = true;
	}
	FontFamilyCatalog Build() override {
		++build_count;
		waiting = true;
		auto finish_wait = agi::make_scope_exit([this] { waiting = false; });
		std::unique_lock lock(mutex);
		auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
		while (held) {
			if (font_family_catalog_cache::IsShutdownRequested())
				throw std::runtime_error("Font catalog gate cancelled by shutdown");
			if (std::chrono::steady_clock::now() >= deadline)
				throw std::runtime_error("Font catalog gate timed out");
			changed.wait_for(lock, std::chrono::milliseconds(20));
		}
		waiting = false;
		lock.unlock();
		auto catalog = source->Build();
		++completed;
		return catalog;
	}
};
class ColorsSilentPlayer final : public AudioPlayer {
	std::mutex mutex;
	bool playing = false;
	std::int64_t current = 0, end = 0;

	public:
	explicit ColorsSilentPlayer(agi::AudioProvider *source) : AudioPlayer(source) {}
	void Play(std::int64_t, std::int64_t) override { throw std::runtime_error("Colors sink requires a cancellable playback start"); }
	void PlayWithCancellation(std::int64_t first, std::int64_t count, std::stop_token const& stop) override {
		if (first < 0 || count <= 0 || first > provider->GetNumSamples() || count > provider->GetNumSamples() - first)
			throw std::runtime_error("Colors sink received an invalid provider sample range");
		std::scoped_lock lock(mutex);
		if (stop.stop_requested())
			return;
		current = first;
		end = first + count;
		playing = true;
	}
	void Stop() override {
		std::scoped_lock lock(mutex);
		playing = false;
	}
	bool IsPlaying() override {
		std::scoped_lock lock(mutex);
		return playing;
	}
	std::int64_t GetCurrentPosition() override {
		std::scoped_lock lock(mutex);
		return current;
	}
	std::int64_t GetEndPosition() override {
		std::scoped_lock lock(mutex);
		return end;
	}
	void SetEndPosition(std::int64_t value) override {
		std::scoped_lock lock(mutex);
		end = value;
	}
	void SetVolume(double) override {}
};
constexpr std::array editor_theme_keys{
	"Background", "Normal", "Comment", "Drawing Command", "Drawing X", "Drawing Y", "Brackets", "Slashes",
	"Tags", "Parameters", "Error", "Background/Error", "Line Break", "Karaoke Template", "Karaoke Variable"};
using EditorThemePalette = std::array<agi::Color, 15>;
EditorThemePalette const editor_theme_legacy{
	agi::Color(255, 255, 255), agi::Color(0, 0, 0), agi::Color(0, 0, 0), agi::Color(0, 0, 0), agi::Color(40, 130, 200),
	agi::Color(40, 130, 70), agi::Color(20, 50, 255), agi::Color(255, 0, 200), agi::Color(90, 90, 90), agi::Color(40, 90, 40),
	agi::Color(200, 0, 0), agi::Color(255, 200, 200), agi::Color(160, 160, 160), agi::Color(128, 0, 192), agi::Color(128, 0, 192)};
EditorThemePalette const editor_theme_dark{
	agi::Color(30, 30, 30), agi::Color(220, 220, 220), agi::Color(106, 153, 85), agi::Color(220, 220, 170), agi::Color(181, 206, 168),
	agi::Color(156, 220, 254), agi::Color(255, 210, 111), agi::Color(212, 212, 212), agi::Color(86, 156, 214), agi::Color(206, 145, 120),
	agi::Color(255, 108, 108), agi::Color(100, 35, 35), agi::Color(197, 134, 192), agi::Color(78, 201, 176), agi::Color(220, 220, 170)};
EditorThemePalette const editor_theme_partial{
	agi::Color(255, 255, 255), agi::Color(17, 34, 51, 68), agi::Color(0, 0, 0), agi::Color(0, 0, 0), agi::Color(12, 34, 56, 78),
	agi::Color(40, 130, 70), agi::Color(20, 50, 255), agi::Color(255, 0, 200), agi::Color(90, 90, 90), agi::Color(40, 90, 40),
	agi::Color(200, 0, 0), agi::Color(90, 80, 70, 60), agi::Color(160, 160, 160), agi::Color(128, 0, 192), agi::Color(65, 43, 21, 9)};
constexpr std::array editor_theme_previews{124, 125, 126, 127, 128, 129, 131, 132, 133, 134, 135, 136, 137, 138, 139};

std::string EditorThemeKey(std::size_t index) {
	return index == 0 ? "Colour/Subtitle/Background" : std::string("Colour/Subtitle/Syntax/") + editor_theme_keys[index];
}

json::UnknownElement EditorThemeConfig() {
	std::ifstream stream("profile/user/config.json", std::ios::binary);
	Require(stream.good(), "Editor theme self-check cannot read its owned configuration");
	return agi::json_util::parse(stream);
}

std::string EditorThemeConfigBytes() {
	std::ifstream stream("profile/user/config.json", std::ios::binary);
	Require(stream.good(), "Editor theme self-check cannot read its complete owned configuration bytes");
	std::ostringstream bytes;
	bytes << stream.rdbuf();
	Require(!stream.bad(), "Editor theme self-check configuration read failed");
	return bytes.str();
}

template <typename T>
std::string EditorThemeCanonical(T const& tree) {
	std::ostringstream stream;
	agi::JsonWriter::Write(tree, stream);
	return stream.str();
}

template <typename T>
json::UnknownElement EditorThemeClone(T const& tree) {
	std::istringstream stream(EditorThemeCanonical(tree));
	return agi::json_util::parse(stream);
}

template <typename T>
void EditorThemeArtifact(char const *name, T const& tree) {
	std::ofstream stream(name, std::ios::binary);
	Require(stream.good(), "Editor theme self-check cannot write its artifact");
	agi::JsonWriter::Write(tree, stream);
	Require(stream.good(), "Editor theme self-check artifact write failed");
}

json::UnknownElement ExpectedRestoredEditorTheme(json::UnknownElement const& baseline) {
	std::istringstream stream(EditorThemeCanonical(baseline));
	auto tree = agi::json_util::parse(stream);
	auto& subtitle = static_cast<json::Object&>(static_cast<json::Object&>(tree)["Colour"])["Subtitle"];
	static_cast<json::Object&>(subtitle)["Background"] = editor_theme_dark[0].GetRgbFormatted();
	auto& syntax = static_cast<json::Object&>(static_cast<json::Object&>(subtitle)["Syntax"]);
	for (std::size_t index = 1; index < editor_theme_keys.size(); ++index) {
		if (index == 11)
			static_cast<json::Object&>(syntax["Background"])["Error"] = editor_theme_dark[index].GetRgbFormatted();
		else
			syntax[editor_theme_keys[index]] = editor_theme_dark[index].GetRgbFormatted();
	}
	return tree;
}

class Fixture final : public INativeControllerListener {
	std::string error, last_observation, last_layout;
	bool const backend_locale_mode = std::filesystem::exists("backend-locale-mode.txt");
	bool const layout_matrix_mode = std::filesystem::exists("layout-matrix-mode.txt");
	bool const editor_colors_mode = std::filesystem::exists("editor-colors-mode.txt");
	bool const endpoint_underline_mode = std::filesystem::exists("endpoint-underline-mode.txt");
	bool endpoint_accepted = false;
	int editor_colors_step = 0, editor_colors_cycle = 0, editor_colors_closed = 0, editor_colors_closed_queued = 0;
	std::chrono::steady_clock::time_point editor_colors_deadline;
	std::uint64_t editor_colors_rendered = 0, editor_colors_render_boundary = 0, editor_colors_owner_rendered = 0, editor_colors_owner_render_boundary = 0;
	GuiWindow *editor_colors_window = nullptr;
	std::function<void()> editor_colors_owner_check;
	PreferencesOptions editor_colors_baseline;
	json::UnknownElement editor_colors_config;
	std::string editor_colors_phase, editor_colors_palette, editor_colors_config_bytes;
	json::Array editor_colors_cases, editor_colors_snapshots;
	std::string editor_colors_live_baseline;
	std::size_t editor_colors_preview_index = 0;
	bool editor_colors_preview_scrolling = false;
	bool editor_colors_advancing = false;
	json::Array editor_colors_preview_observations;
	std::string editor_colors_last_entry;
	int editor_colors_command_dispatches = 0;

	Locale backend_locale_saved = Locale::UserDefault();
	int backend_locale_sequence = 0;
	std::string backend_locale_chord;
	std::string requested_ui_language, startup_ui_language;
	double preferences_ui_font_scale = 1;
	std::map<GuiControl *, vint> preference_original_font_sizes;
	std::map<GuiControl *, Size> preference_footer_text_minima;
	MainQueue queue{[this](auto const& failure) { error = FixtureFailureText(failure); }};
	AppRuntime runtime;
	std::shared_ptr<GatedFontCatalogSource> font_catalog_source;
	std::mutex resolution_gate_mutex;
	std::condition_variable resolution_gate_changed;
	std::atomic<bool> resolution_gate_entered{false};
	std::atomic<bool> resolution_gate_released{false};
	std::atomic<int> resolution_factory_calls{0};
	std::atomic<bool> resolution_factory_exists{false};
	std::atomic<bool> resolution_factory_ready{false};
	agi::ui::UiActivationScope activation;
	SubtitleDocument document;
	SubtitleLoader loader;
	struct OwnerKeyObserver final : INativeWindowListener {
		int sequence = 0;
		std::string chord;
		std::function<void(NativeWindowKeyInfo const&)> on_key_down;
		void KeyDown(NativeWindowKeyInfo const& info) override {
			chord = KeyChord(info);
			++sequence;
			if (on_key_down)
				on_key_down(info);
		}
	} owner_keys;
	struct NativeCaptureObserver final : INativeWindowListener {
		std::function<void(NativeWindowKeyInfo const&)> key_up;
		void KeyUp(NativeWindowKeyInfo const& info) override {
			if (key_up)
				key_up(info);
		}
	} owner_capture, preferences_capture, translation_capture;
	INativeWindow *owner_capture_native = nullptr, *preferences_capture_native = nullptr, *translation_capture_native = nullptr;
	int capture_native_key_ups = 0, capture_native_triggers = 0, capture_width = 0, capture_height = 0;
	float capture_dpi_x = 0, capture_dpi_y = 0;
	std::string capture_title;
	std::atomic<std::uint64_t> audio_source_creations{0}, audio_player_creations{0};
	int fast_jump_key_sequence = 0, fast_jump_before_frame = -1, fast_jump_after_frame = -1;
	int fast_jump_before_phase = 0, fast_jump_after_phase = 0;
	bool fast_jump_handled = false;
	std::string fast_jump_chord;
	int audio_viewport_key_sequence = 0;
	std::string audio_viewport_key_chord;
	std::int64_t audio_viewport_before_start = 0, audio_viewport_before_end = 0;
	std::int64_t audio_viewport_after_start = 0, audio_viewport_after_end = 0, audio_viewport_key_current = 0;
	std::uint64_t audio_viewport_key_playback_id = 0;

	struct ObservedFastJumpKeys final : GuiShortcutKeyManager {
		IGuiShortcutKeyManager *next = nullptr;
		std::function<void(NativeWindowKeyInfo const&, bool, bool)> observe;
		bool Execute(NativeWindowKeyInfo const& info) override {
			observe(info, true, false);
			bool const handled = next && next->Execute(info);
			observe(info, false, handled);
			return handled;
		}
	};
	void CaptureRenderer(GuiWindow& host) {
		auto const next = captures + 1;
		auto const path = "preferences-" + std::to_string(next) + ".bmp";
		CaptureWindow(host, path);
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
		if (&host == &owner && (std::filesystem::exists("audio-display-mode.txt") || std::filesystem::exists("audio-parameters-mode.txt")) && workspace->Audio().SkiaView()) {
			auto pixels = workspace->Audio().SkiaView()->CaptureRgba();
			std::ofstream raw("audio-display-" + std::to_string(next) + ".rgba", std::ios::binary);
			raw.write(reinterpret_cast<char const *>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
		}
#endif
		if (&host == &owner && std::filesystem::exists("video-renderer-mode.txt") && workspace->Video().Snapshot().loaded) {
			for (bool raw_frame : {true, false}) {
				auto frame = workspace->Video().CaptureFrameRgba(raw_frame);
				std::ofstream pixels("video-" + std::string(raw_frame ? "raw-" : "subtitles-") + std::to_string(next) + ".rgba", std::ios::binary);
				pixels.write(reinterpret_cast<char const *>(frame.rgba.data()), static_cast<std::streamsize>(frame.rgba.size()));
				pixels.close();
				Require(static_cast<bool>(pixels), "Could not persist actual renderer frame pixels");
			}
		}
		auto *native = host.GetNativeWindow();
		auto *target = elements_windows_d2d::GetWindowsDirect2DObjectProvider()->GetNativeWindowDirect2DRenderTarget(native);
		Require(target, "The captured window has no Direct2D render target");
		target->GetDpi(&capture_dpi_x, &capture_dpi_y);
		auto const size = native->GetClientSize();
		capture_width = static_cast<int>(size.x.value);
		capture_height = static_cast<int>(size.y.value);
		capture_title = Narrow(host.GetText());
		captures = next;
	}
	void AttachNativeCapture(GuiWindow& host, NativeCaptureObserver& observer, INativeWindow *& native) {
		auto *current = host.GetNativeWindow();
		if (native == current || !current)
			return;
		Require(!native, "Previous native capture window was not detached");
		native = current;
		observer.key_up = [this, &host](NativeWindowKeyInfo const& info) {
			++capture_native_key_ups;
			if (backend_locale_mode && preferences && &host == preferences->GetWindow() && info.ctrl && info.shift && !info.osSuper &&
				(info.code == VKEY::KEY_F11 || info.code == VKEY::KEY_F12)) {
				auto const locale = info.alt ? (info.code == VKEY::KEY_F11 ? Locale{L"fr-FR"} : backend_locale_saved)
											 : Locale{info.code == VKEY::KEY_F11 ? L"en-US" : L"zh-CN"};
				GetApplication()->SetLocale(locale);
				backend_locale_chord = KeyChord(info);
				++backend_locale_sequence;
			}
			if (backend_locale_mode && preferences && &host == preferences->GetWindow() && info.code == VKEY::KEY_F9 && !info.ctrl && !info.alt && !info.shift && !info.osSuper) {
				auto *caption = preferences->GetControl("backendLocale:previewLabel017");
				Require(GetApplication()->GetTooltipOwner() == caption, "Backend locale capture requires the real hovered caption tooltip owner");
				auto *popup = dynamic_cast<GuiWindow *>(caption->GetTooltipControl()->GetRelatedControlHost());
				Require(popup && popup != &host && popup->GetNativeWindow() && popup->GetNativeWindow()->IsVisible(), "Backend locale tooltip requires its visible native popup host");
				++capture_native_triggers;
				CaptureRenderer(*popup);
			}
			if (&host == &owner && std::filesystem::exists("audio-display-mode.txt") && info.ctrl && info.shift && !info.alt &&
				(info.code == VKEY::KEY_F4 || info.code == VKEY::KEY_F5 || info.code == VKEY::KEY_F6 || info.code == VKEY::KEY_F7)) {
				auto const& view = workspace->Audio().Waveform().Snapshot();
				auto const& state = workspace->Audio().Snapshot();
				audio_viewport_after_start = view.viewport_start_ms;
				audio_viewport_after_end = view.viewport_end_ms;
				audio_viewport_key_current = state.current_sample;
				audio_viewport_key_playback_id = state.playback_id;
				audio_viewport_key_chord = KeyChord(info);
				++audio_viewport_key_sequence;
			}

			if (info.code == VKEY::KEY_F10 && !info.ctrl && !info.alt && !info.shift && !info.osSuper) {
				++capture_native_triggers;
				CaptureRenderer(host);
			}
		};
		Require(current->InstallListener(&observer), "Could not attach native renderer capture observer");
		host.WindowReadyToClose.AttachLambda([&observer, &native, current](auto *, auto&) {
			if (native == current) {
				Require(current->UninstallListener(&observer), "Could not detach native renderer capture observer");
				native = nullptr;
				observer.key_up = {};
			}
		});
	}
	bool owner_keys_installed = false;
	GuiWindow owner{theme::ThemeName::Window};
	std::unique_ptr<WorkspaceWindow> workspace;
	EditorWindow *editor = nullptr;
	std::shared_ptr<agi::hotkey::Hotkey> hotkeys;
	PreferencesDialog *preferences = nullptr;
	GuiButton *preferences_toolbar = nullptr;
	int preferences_toolbar_before = 0, preferences_toolbar_clicked = 0;
	std::array<int, 29> toolbar_before{}, toolbar_clicked{};
	int toolbar_blank_down = 0, toolbar_blank_up = 0, toolbar_blank_before = 0, toolbar_blank_clicked = 0;
	std::uint64_t toolbar_blank_sequence = 0, toolbar_blank_events_dropped = 0;
	std::vector<std::string> toolbar_blank_events;
	std::uint64_t toolbar_waveform_down = 0;
	std::string toolbar_waveform_observation = "null";
	int preferences_open_before = 0, preferences_open_clicked = 0;
	std::map<std::string, GuiButton *> commands;
	std::map<std::string, generated::NumericSpinner *> parameter_spinners;
	std::map<std::string, GuiControl *> parameter_controls;
	std::map<std::string, int> parameter_key_ups;
	bool running = false, observed_preferences = false;
	int sequence = 0, applied = 0, captures = 0, stable_layout_frames = 0;
	int history_key_ups = 0, font_key_ups = 0, grid_font_key_ups = 0;
	int content_events = 0, active_events = 0, selected_events = 0, text_selection_events = 0;
	int srt_expected_errors = 0;
	std::string audio_opening_guard = "null", video_opening_guard = "null", audio_unloaded_guard = "null";
	int default_config_fences = 0;
	int body_navigation_keys = 0, grid_navigation_keys = 0;
	FontPickerDialog *observed_picker = nullptr;
	GuiWindow *observed_message = nullptr;
	int observed_message_generation = 0;
	DummyVideoDialog *observed_dummy = nullptr;
	VideoJumpDialog *observed_jump = nullptr;
	std::vector<agi::signal::Connection> document_connections;
	int preference_chars = 0, backup_browse_before = 0, backup_browse_returned = 0;
	std::mutex provider_observation_mutex;
	agi::AudioProviderMemoryStats provider_observation;
	VideoProviderMemoryStats video_observation;
	std::int64_t provider_observation_samples = 0;
	std::string ffms_observation = "null";
	void Target(std::ostream& output, char const *name, GuiWindow& host, GuiGraphicsComposition *composition) {
		auto bounds = composition->GetGlobalBounds();
		output << Json(name) << R"(:{"window_title":)" << Json(Narrow(host.GetText())) << R"(,"center":[)" << (bounds.x1 + bounds.x2) / 2 << ',' << (bounds.y1 + bounds.y2) / 2
			   << R"(],"bounds":{"x1":)" << bounds.x1 << R"(,"y1":)" << bounds.y1 << R"(,"x2":)" << bounds.x2 << R"(,"y2":)" << bounds.y2 << "}}";
	}
	void Target(std::ostream& output, char const *name, GuiWindow& host, GuiControl *control) {
		Target(output, name, host, control->GetBoundsComposition());
	}
	bool Geometry(std::ostream& output, GuiGraphicsComposition *composition) {
		auto bounds = composition->GetGlobalBounds();
		output << R"({"visible":)" << composition->GetEventuallyVisible() << R"(,"bounds":{"x1":)" << bounds.x1 << R"(,"y1":)" << bounds.y1 << R"(,"x2":)" << bounds.x2 << R"(,"y2":)" << bounds.y2 << "}}";
		return !composition->GetEventuallyVisible() || (bounds.Width() > 0 && bounds.Height() > 0);
	}
	bool ListLayoutMatrix(std::ostream& output, GuiListView *list) {
		auto const *target = preferences->SelectedPage() == 8 ? "commandButtonList" : "hotkeyList";
		output << R"({"target":)" << Json(target) << R"(,"geometry":)";
		bool positive = Geometry(output, list->GetBoundsComposition());
		output << R"(,"viewport":)";
		positive = Geometry(output, list->GetContainerComposition()) && positive;
		auto *scroll = list->GetHorizontalScroll();
		Require(scroll, "Preferences details list must expose its actual horizontal scroll control");
		output << R"(,"horizontal":{"total":)" << scroll->GetTotalSize() << R"(,"page":)" << scroll->GetPageSize() << R"(,"position":)" << scroll->GetPosition()
			   << R"(,"enabled":)" << scroll->GetEnabled() << R"(},"headers":[)";
		std::set<GuiListViewColumnHeader *> seen;
		GuiStackComposition *header_strip = nullptr;
		std::vector<GuiGraphicsComposition *> pending{list->GetBoundsComposition()};
		bool comma = false;
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			for (vint index = node->Children().Count(); index > 0; --index)
				pending.push_back(node->Children()[index - 1]);
			auto *header = dynamic_cast<GuiListViewColumnHeader *>(node->GetAssociatedControl());
			if (!header || !seen.insert(header).second)
				continue;
			auto *strip = dynamic_cast<GuiStackComposition *>(header->GetBoundsComposition()->GetParent()->GetParent());
			Require(strip && (!header_strip || header_strip == strip), "Preferences list headers must share their actual header strip");
			header_strip = strip;
			if (comma)
				output << ',';
			comma = true;
			output << R"({"title":)" << Json(Narrow(header->GetText())) << R"(,"geometry":)";
			positive = Geometry(output, header->GetBoundsComposition()) && positive;
			output << '}';
		}
		output << R"(],"header_strip":)";
		if (header_strip)
			positive = Geometry(output, header_strip) && positive;
		else
			output << "null";
		output << '}';
		return positive;
	}

	void ScalePreferencesUiFont() {
		if (!layout_matrix_mode || preferences_ui_font_scale == 1)
			return;
		std::vector<std::pair<GuiControl *, FontProperties>> originals;
		std::vector<GuiControl *> pending{preferences->GetWindow()};
		while (!pending.empty()) {
			auto *control = pending.back();
			pending.pop_back();
			originals.emplace_back(control, control->GetDisplayFont());
			for (vint i = 0; i < control->GetChildrenCount(); ++i)
				pending.push_back(control->GetChild(i));
		}
		for (auto const& [control, original] : originals) {
			preference_original_font_sizes.emplace(control, original.size);
			auto scaled = original;
			scaled.size = static_cast<vint>(std::ceil(original.size * preferences_ui_font_scale));
			control->SetFont(scaled);
		}
	}
	bool PreferencesUiFontSnapshot(std::ostream& output) {
		bool ready = true;
		output << R"(,"ui_font":{"scale":)" << preferences_ui_font_scale << R"(,"overridden_controls":)" << preference_original_font_sizes.size() << R"(,"samples":[)";
		bool comma = false;
		for (auto const *name : {"window", "pages", "validation", "restore", "accept", "cancel", "apply", "help", "mruLimitLabel"}) {
			auto *control = std::string_view{name} == "window" ? preferences->GetWindow() : preferences->GetControl(name);
			Require(control, "UI font sampling requires the actual owned control");
			if (comma)
				output << ',';
			comma = true;
			auto const original = preference_original_font_sizes.find(control);
			Require(preferences_ui_font_scale == 1 || original != preference_original_font_sizes.end(), "UI font sample was not in the original two-pass control tree");
			output << R"({"name":)" << Json(name) << R"(,"size":)" << control->GetDisplayFont().size << R"(,"original_size":)"
				   << (original == preference_original_font_sizes.end() ? control->GetDisplayFont().size : original->second) << '}';
		}
		output << R"(],"footer_text":[)";
		comma = false;
		for (auto const *name : {"restore", "accept", "cancel", "apply", "help"}) {
			auto *control = preferences->GetControl(name);
			std::vector<GuiGraphicsComposition *> pending{control->GetBoundsComposition()};
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				for (auto *child : node->Children())
					pending.push_back(child);
				auto label = node->GetOwnedElement().Cast<elements::GuiSolidLabelElement>();
				if (!label || label->GetText() != control->GetText())
					continue;
				Require(label->GetRenderer(), "Footer text requires its actual renderer");
				auto measured = preference_footer_text_minima.find(control);
				Size minimum;
				if (measured == preference_footer_text_minima.end()) {
					auto natural = elements::GuiSolidLabelElement::Create();
					natural->SetFont(label->GetFont());
					natural->SetText(label->GetText());
					auto *renderer = natural->GetRenderer();
					renderer->SetRenderTarget(elements::GetGuiGraphicsResourceManager()->GetRenderTarget(preferences->GetWindow()->GetNativeWindow()));
					minimum = renderer->GetMinSize();
					renderer->SetRenderTarget(nullptr);
					if (minimum.x > 0 && minimum.y > 0)
						preference_footer_text_minima.emplace(control, minimum);
				}
				else
					minimum = measured->second;
				ready = ready && minimum.x > 0 && minimum.y > 0;
				if (comma)
					output << ',';
				comma = true;
				auto const bounds = node->GetGlobalBounds();
				output << R"({"name":)" << Json(name) << R"(,"text":)" << Json(Narrow(label->GetText())) << R"(,"font_size":)" << label->GetFont().size
					   << R"(,"minimum":{"width":)" << minimum.x << R"(,"height":)" << minimum.y << R"(},"bounds":{"width":)" << bounds.Width() << R"(,"height":)" << bounds.Height() << "}}";
			}
		}
		output << "]}";
		return ready;
	}

	bool LayoutMatrix(std::ostream& output, GuiScrollContainer *page) {
		bool positive = true;
		output << R"(,"matrix":{"content":)";
		positive = Geometry(output, page->GetContainerComposition()) && positive;
		positive = PreferencesUiFontSnapshot(output) && positive;
		auto const window_minimum = preferences->GetWindow()->GetBoundsComposition()->GetCachedMinSize();
		auto *validation = preferences->GetControl("validation");
		auto const validation_minimum = validation->GetBoundsComposition()->GetCachedMinSize();
		output << R"(,"window_minimum":{"width":)" << window_minimum.x << R"(,"height":)" << window_minimum.y << R"(},"validation":{"visible":)" << validation->GetVisible()
			   << R"(,"text":)" << Json(Narrow(validation->GetText())) << R"(,"cached_minimum":{"width":)" << validation_minimum.x << R"(,"height":)" << validation_minimum.y << R"(},"geometry":)";
		positive = Geometry(output, validation->GetBoundsComposition()) && positive;
		output << R"(,"text_renderers":[)";
		std::vector<GuiGraphicsComposition *> validation_nodes{validation->GetBoundsComposition()};
		bool renderer_comma = false;
		while (!validation_nodes.empty()) {
			auto *node = validation_nodes.back();
			validation_nodes.pop_back();
			for (auto *child : node->Children())
				validation_nodes.push_back(child);
			auto label = node->GetOwnedElement().Cast<elements::GuiSolidLabelElement>();
			if (!label)
				continue;
			if (renderer_comma)
				output << ',';
			renderer_comma = true;
			output << R"({"text":)" << Json(Narrow(label->GetText())) << R"(,"font_size":)" << label->GetFont().size
				   << R"(,"wrap":)" << label->GetWrapLine() << R"(,"wrap_height":)" << label->GetWrapLineHeightCalculation() << R"(,"minimum":)";
			if (auto *renderer = label->GetRenderer()) {
				auto const minimum = renderer->GetMinSize();
				output << R"({"width":)" << minimum.x << R"(,"height":)" << minimum.y << '}';
			}
			else
				output << "null";
			output << '}';
		}
		output << "]}";
		for (auto const& [name, scroll] : {std::pair{"horizontal", page->GetHorizontalScroll()}, std::pair{"vertical", page->GetVerticalScroll()}}) {
			Require(scroll, "Preferences scroll page must expose its actual scroll controls");
			output << ',' << Json(name) << R"(:{"total":)" << scroll->GetTotalSize() << R"(,"page":)" << scroll->GetPageSize() << R"(,"position":)" << scroll->GetPosition()
				   << R"(,"enabled":)" << scroll->GetEnabled() << '}';
		}
		output << R"(,"groups":[)";
		std::set<GuiControl *> seen;
		std::vector<GuiGraphicsComposition *> pending{page->GetContainerComposition()};
		bool comma = false;
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			for (vint index = node->Children().Count(); index > 0; --index)
				pending.push_back(node->Children()[index - 1]);
			auto *group = node->GetAssociatedControl();
			if (!group || group->GetControlThemeName() != theme::ThemeName::GroupBox || !seen.insert(group).second)
				continue;
			if (comma)
				output << ',';
			comma = true;
			output << R"({"title":)" << Json(Narrow(group->GetText())) << R"(,"geometry":)";
			positive = Geometry(output, group->GetBoundsComposition()) && positive;
			auto *container = group->GetContainerComposition();
			auto const parent_bounds = container->GetGlobalBounds();
			output << R"(,"container":)";
			positive = Geometry(output, container) && positive;
			std::vector<eazy_layout::GuiEasyLayoutComposition *> contents;
			for (auto *child : container->Children())
				if (auto *content = dynamic_cast<eazy_layout::GuiEasyLayoutComposition *>(child))
					contents.push_back(content);
			output << R"(,"content_count":)" << contents.size() << R"(,"contents":[)";
			for (std::size_t index = 0; index < contents.size(); ++index) {
				if (index)
					output << ',';
				auto const bounds = contents[index]->GetGlobalBounds();
				output << R"({"geometry":)";
				positive = Geometry(output, contents[index]) && positive;
				output << R"(,"insets":[)" << bounds.x1 - parent_bounds.x1 << ',' << bounds.y1 - parent_bounds.y1 << ',' << parent_bounds.x2 - bounds.x2 << ',' << parent_bounds.y2 - bounds.y2 << "]}";
			}
			output << "]}";
		}
		output << R"(],"list":)";
		if (preferences->SelectedPage() == 8 || preferences->SelectedPage() == 9) {
			auto const *name = preferences->SelectedPage() == 8 ? "commandButtonList" : "hotkeyList";
			auto *list = dynamic_cast<GuiListView *>(preferences->GetControl(name));
			Require(list, "Preferences matrix page must expose its actual details list");
			positive = ListLayoutMatrix(output, list) && positive;
		}
		else
			output << "null";
		output << '}';
		return positive;
	}
	void PayloadInsets(std::ostream& output, std::initializer_list<char const *> names) {
		output << R"(,"payload_insets":{)";
		bool comma = false;
		for (auto name : names) {
			auto *composition = preferences->GetControl(name)->GetBoundsComposition();
			if (!composition->GetEventuallyVisible())
				continue;
			auto *parent = composition->GetParent();
			Require(parent, "Visible preference payload must have a layout parent");
			auto const bounds = composition->GetGlobalBounds();
			auto const parent_bounds = parent->GetGlobalBounds();
			if (comma)
				output << ',';
			comma = true;
			output << Json(name) << ":[" << bounds.x1 - parent_bounds.x1 << ',' << bounds.y1 - parent_bounds.y1 << ',' << parent_bounds.x2 - bounds.x2 << ',' << parent_bounds.y2 - bounds.y2 << ']';
		}
		output << '}';
	}
	void ToolbarBlankState(std::ostream& output, GuiButton *button) {
		auto const media = workspace->MediaCommands().QueryCommand("audio/open/blank");
		auto const& audio = workspace->Audio().Snapshot();
		output << R"("enabled":)" << button->GetEnabled() << R"(,"visually_enabled":)" << button->GetVisuallyEnabled()
			   << R"(,"owner_enabled":)" << owner.GetEnabled() << R"(,"commands_ready":)" << !editor->CommandsBlocked()
			   << R"(,"media_exists":)" << media.exists << R"(,"media_enabled":)" << media.enabled
			   << R"(,"down_count":)" << toolbar_blank_down << R"(,"up_count":)" << toolbar_blank_up
			   << R"(,"before_clicked":)" << toolbar_blank_before << R"(,"clicked":)" << toolbar_blank_clicked
			   << R"(,"open_revision":)" << audio.open_revision << R"(,"source_generation":)" << audio.source_generation
			   << R"(,"source_path":)" << Json(agi::fs::PathToString(audio.path)) << R"(,"loaded":)" << audio.loaded << R"(,"opening":)" << audio.opening;
	}
	void ObserveToolbarBlank(char const *phase, GuiButton *button, GuiEventArgs const& args, GuiMouseEventArgs const *mouse = nullptr) {
		auto *composition = button->GetBoundsComposition();
		auto const bounds = composition->GetGlobalBounds();
		std::ostringstream event;
		event << std::boolalpha << R"({"sequence":)" << ++toolbar_blank_sequence << R"(,"phase":)" << Json(phase)
			  << R"(,"origin":)" << Json(mouse ? "composition-mouse" : "control-notify")
			  << R"(,"observer_phase":)" << Json(mouse ? "after-button-handler" : "before-fixture-action") << ',';
		ToolbarBlankState(event, button);
		event << R"(,"event_source_direct":)";
		if (args.eventSource)
			event << (args.eventSource == composition);
		else
			event << "null";
		event << R"(,"composition_source_direct":)";
		if (args.compositionSource)
			event << (args.compositionSource == composition);
		else
			event << "null";
		event << R"(,"handled":)" << args.handled << R"(,"bounds":{"x1":)" << bounds.x1 << R"(,"y1":)" << bounds.y1
			  << R"(,"x2":)" << bounds.x2 << R"(,"y2":)" << bounds.y2 << R"(},"position":)";
		if (mouse)
			event << R"({"space":"button-local","x":)" << mouse->x << R"(,"y":)" << mouse->y << '}';
		else
			event << "null";
		event << '}';
		if (toolbar_blank_events.size() == 64) {
			toolbar_blank_events.erase(toolbar_blank_events.begin());
			++toolbar_blank_events_dropped;
		}
		toolbar_blank_events.push_back(event.str());
	}
	void ObserveToolbarWaveform(GuiMouseEventArgs const& args) {
		// Preserve the post-handler snapshot before querying layout.
		auto const& wave = workspace->Audio().Waveform().Snapshot();
		auto const start = wave.viewport_start_ms, end = wave.viewport_end_ms, duration = wave.duration_ms;
		auto const width = wave.width, height = wave.height;
		auto const dragging = wave.dragging;
		auto const contexts = wave.context_ranges;
		auto const keyframes = wave.keyframes;
		auto const video_position = wave.video_position_ms;
		auto const& audio = workspace->Audio().Snapshot();
		auto const source_generation = audio.source_generation;
		auto const source_path = audio.path;
		auto const rate = audio.sample_rate;
		auto const samples = audio.total_samples;
		auto *composition = workspace->Audio().Waveform().GetComposition();
		auto const bounds = composition->GetGlobalBounds();
		auto const logical_client = owner.GetClientSize();
		auto const native_client = owner.GetNativeWindow()->GetClientSize();
		std::ostringstream observation;
		observation << std::boolalpha << R"({"down_count":)" << ++toolbar_waveform_down << R"(,"sequence":)" << toolbar_waveform_down
					<< R"(,"observer_phase":"after-waveform-handler","x":)" << args.x << R"(,"y":)" << args.y
					<< R"(,"left":)" << args.left << R"(,"ctrl":)" << args.ctrl << R"(,"shift":)" << args.shift << R"(,"alt":)" << args.alt
					<< R"(,"event_source_direct":)";
		if (args.eventSource)
			observation << (args.eventSource == composition);
		else
			observation << "null";
		observation << R"(,"composition_source_direct":)";
		if (args.compositionSource)
			observation << (args.compositionSource == composition);
		else
			observation << "null";
		observation << R"(,"handled":)" << args.handled << R"(,"start":)" << start << R"(,"end":)" << end
					<< R"(,"width":)" << width << R"(,"height":)" << height << R"(,"duration":)" << duration << R"(,"dragging":)" << dragging
					<< R"(,"contexts":[)";
		for (std::size_t i = 0; i < contexts.size(); ++i) {
			if (i)
				observation << ',';
			auto const& context = contexts[i];
			observation << '[' << context.range.first << ',' << context.range.second << ',' << context.selected << ']';
		}
		observation << R"(],"keyframes":[)";
		for (std::size_t i = 0; i < keyframes.size(); ++i) {
			if (i)
				observation << ',';
			observation << keyframes[i];
		}
		observation << R"(],"video_position":)";
		if (video_position)
			observation << *video_position;
		else
			observation << "null";
		observation << R"(,"source_generation":)" << source_generation << R"(,"source_path":)" << Json(agi::fs::PathToString(source_path))
					<< R"(,"rate":)" << rate << R"(,"samples":)" << samples << R"(,"bounds":{"x1":)" << bounds.x1 << R"(,"y1":)" << bounds.y1
					<< R"(,"x2":)" << bounds.x2 << R"(,"y2":)" << bounds.y2 << R"(},"logical_client":[)" << logical_client.x << ',' << logical_client.y
					<< R"(],"native_client":[)" << native_client.x.value << ',' << native_client.y.value << "]}";
		toolbar_waveform_observation = observation.str();
	}
	std::map<std::string, GuiToolstripButton *> AudioSecondsMenuControls() {
		std::map<std::string, GuiToolstripButton *> controls;
		for (auto const& [name, command] : std::array<std::pair<char const *, char const *>, 4>{{{"secondsZoomIn", "gacui/audio/zoom-in"}, {"secondsZoomOut", "gacui/audio/zoom-out"}, {"secondsPlay", "audio/play/selection"}, {"secondsStop", "audio/stop"}}}) {
			auto *item = workspace->MediaCommands().GetMenuItem(command);
			Require(item, "Seconds menu command must have its real native item");
			controls.emplace(name, item);
		}
		auto *audition = controls.at("secondsPlay")->GetRelatedControlHost();
		std::vector<GuiGraphicsComposition *> pending{workspace->MediaCommands().GetMenuButton(true)->GetToolstripSubMenu()->GetContainerComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *button = dynamic_cast<GuiToolstripButton *>(node->GetAssociatedControl()); button && button->GetToolstripSubMenu() == audition)
				controls.emplace("secondsAudition", button);
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		Require(controls.contains("secondsAudition"), "Seconds selection playback must expose its actual Audition popup owner");
		return controls;
	}
	void VideoToolbarSnapshot(std::ostream& output) {
		auto digest = [](INativeImageFrame *frame) {
			auto *bitmap = windows::GetWICBitmap(frame);
			Require(bitmap, "Toolbar image has no independently readable WIC pixels");
			Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
			Require(SUCCEEDED(windows::GetWICImagingFactory()->CreateFormatConverter(&converter)) &&
						SUCCEEDED(converter->Initialize(bitmap, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)),
					"Could not convert toolbar native pixels");
			UINT width = 0, height = 0;
			Require(SUCCEEDED(converter->GetSize(&width, &height)) && width && height, "Toolbar native bitmap dimensions are empty");
			std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 4);
			Require(SUCCEEDED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.size()), pixels.data())), "Could not read toolbar native pixels");
			std::uint64_t hash = 14695981039346656037ULL;
			for (auto value : pixels) {
				hash ^= value;
				hash *= 1099511628211ULL;
			}
			return hash;
		};
		auto const& panel = workspace->Video().DebugPanelView();
		GuiScrollContainer *rail = nullptr;
		for (auto *control = static_cast<GuiControl *>(panel.visual_tools[0]); control; control = control->GetParent()) {
			if ((rail = dynamic_cast<GuiScrollContainer *>(control))) break;
		}
		auto const logical_size = std::max<std::int64_t>(0, OPT_GET("App/Toolbar Icon Size")->GetInt());
		auto const device_size = std::max<std::int64_t>(1, static_cast<std::int64_t>(logical_size * static_cast<double>(::GetDpiForSystem()) / 96.0));
		constexpr int widths[]{16, 24, 32, 48, 64};
		std::size_t slot = 4;
		for (std::size_t i = 0; i < 5; ++i)
			if (widths[i] >= device_size) {
				slot = i;
				break;
			}
		static std::map<unsigned char const *, std::uint64_t> expected_digests;
		auto expected_digest = [&](NativeBitmapFrames const& bitmap) {
			if (auto entry = expected_digests.find(bitmap.data[slot]); entry != expected_digests.end()) return entry->second;
			auto expected = GetCurrentController()->ImageService()->CreateImageFromMemory(const_cast<unsigned char *>(bitmap.data[slot]), static_cast<vint>(bitmap.length[slot]));
			Require(expected && expected->GetFrameCount() == 1, "Video toolbar independent resource decode failed");
			auto const hash = digest(expected->GetFrame(0));
			expected_digests.emplace(bitmap.data[slot], hash);
			return hash;
		};
		output << R"(,"video_toolbar":{"detached":)" << workspace->IsVideoDetached() << R"(,"loaded":)" << workspace->Video().Snapshot().loaded
			   << R"(,"drawn":)" << workspace->Video().IsCurrentFrameDrawn() << R"(,"tool":)" << static_cast<int>(workspace->Video().GetVisualTool())
			   << R"(,"measure_mode":)" << static_cast<int>(workspace->Video().GetMeasureMode()) << R"(,"scroll":)";
		if (rail) {
			auto position = rail->GetViewPosition();
			auto size = rail->GetViewSize();
			auto full = rail->GetContainerComposition()->GetCachedBounds().GetSize();
			output << R"({"position":[)" << position.x << ',' << position.y << R"(],"view_size":[)" << size.x << ',' << size.y
				   << R"(],"full_size":[)" << full.x << ',' << full.y << R"(],"viewport":)";
			Geometry(output, rail->GetControlTemplateObject()->GetContainerComposition());
			output << R"(,"content":)";
			Geometry(output, rail->GetContainerComposition());
			auto *host = rail->GetRelatedControlHost();
			auto *native = host->GetNativeWindow();
			auto const origin = host->GetBoundsComposition()->GetGlobalBounds();
			auto const bounds = rail->GetControlTemplateObject()->GetContainerComposition()->GetGlobalBounds();
			auto const first = native->Convert(Point(bounds.x1 - origin.x1, bounds.y1 - origin.y1));
			auto const last = native->Convert(Point(bounds.x2 - origin.x1, bounds.y2 - origin.y1));
			auto const client = native->GetClientSize();
			output << R"(,"native_host":)" << Json(std::to_string(reinterpret_cast<std::uintptr_t>(native)))
				   << R"(,"native_bounds":{"x1":)" << first.x.value << R"(,"y1":)" << first.y.value << R"(,"x2":)" << last.x.value << R"(,"y2":)" << last.y.value
				   << R"(},"native_client":{"x1":0,"y1":0,"x2":)" << client.x.value << R"(,"y2":)" << client.y.value << "}}";
		}
		else {
			output << "null";
		}
		output << R"(,"display":)";
		Geometry(output, panel.display->GetBoundsComposition());
		Require(panel.image_scroll, "Video toolbar fixture has no actual video image viewport");
		auto const image_position = panel.image_scroll->GetViewPosition();
		auto const image_size = panel.image_scroll->GetViewSize();
		output << R"(,"image_scroll":{"position":[)" << image_position.x << ',' << image_position.y << R"(],"view_size":[)" << image_size.x << ',' << image_size.y
			   << R"(]},"zoom":)" << workspace->Video().GetZoom();
		output << R"(,"groups":[)";
		bool first_group = true;
		auto group = [&](char const *name, auto const& images, auto const& buttons, auto const& resources) {
			if (!first_group) output << ',';
			first_group = false;
			output << R"({"name":)" << Json(name) << R"(,"icons":[)";
			for (std::size_t i = 0; i < images.size(); ++i) {
				if (i) output << ',';
				auto *image = images[i];
				auto *button = buttons[i];
				Require(image && image->GetImage() && button, "Actual mounted video toolbar icon is missing");
				GuiGraphicsComposition *image_node = nullptr;
				std::vector<GuiGraphicsComposition *> pending{button->GetBoundsComposition()};
				while (!pending.empty()) {
					auto *node = pending.back();
					pending.pop_back();
					if (node->GetOwnedElement().Obj() == image) image_node = node;
					for (auto *child : node->Children()) pending.push_back(child);
				}
				Require(image_node, "Video toolbar image is not owned by its actual button");
				auto frame = image->GetImage()->GetFrame(image->GetFrameIndex());
				auto pixels = frame->GetSize();
				bool in_rail = false;
				for (auto *control = static_cast<GuiControl *>(button); control; control = control->GetParent())
					if (control == rail) in_rail = true;
				auto const button_bounds = button->GetBoundsComposition()->GetGlobalBounds();
				auto const viewport = rail ? rail->GetControlTemplateObject()->GetContainerComposition()->GetGlobalBounds() : Rect();
				bool const viewport_contained = rail && button_bounds.x1 >= viewport.x1 && button_bounds.y1 >= viewport.y1 && button_bounds.x2 <= viewport.x2 && button_bounds.y2 <= viewport.y2;
				output << R"({"index":)" << i << R"(,"in_shared_rail":)" << in_rail << R"(,"viewport_contained":)" << viewport_contained
					   << R"(,"native_digest":)" << Json(std::to_string(digest(frame))) << R"(,"expected_resource_digest":)" << Json(std::to_string(expected_digest(resources[i])))
					   << R"(,"pixels":[)" << pixels.x << ',' << pixels.y << R"(],"geometry":)";
				Geometry(output, button->GetBoundsComposition());
				output << R"(,"image":)";
				Geometry(output, image_node);
				auto *host = button->GetRelatedControlHost();
				Require(host && host->GetNativeWindow(), "Mounted video toolbar has no actual native host");
				auto *native = host->GetNativeWindow();
				auto const origin = host->GetBoundsComposition()->GetGlobalBounds();
				auto const bounds = button->GetBoundsComposition()->GetGlobalBounds();
				auto const native_first = native->Convert(Point(bounds.x1 - origin.x1, bounds.y1 - origin.y1));
				auto const native_last = native->Convert(Point(bounds.x2 - origin.x1, bounds.y2 - origin.y1));
				auto const client = native->GetClientSize();
				output << R"(,"host_is_video_window":)" << (host == &workspace->Video().GetWindow())
					   << R"(,"native_host":)" << Json(std::to_string(reinterpret_cast<std::uintptr_t>(native)))
					   << R"(,"native_bounds":{"x1":)" << native_first.x.value << R"(,"y1":)" << native_first.y.value << R"(,"x2":)" << native_last.x.value << R"(,"y2":)" << native_last.y.value
					   << R"(},"native_client":{"x1":0,"y1":0,"x2":)" << client.x.value << R"(,"y2":)" << client.y.value << '}';
				output << R"(,"button_ancestors":[)";
				bool first_button_ancestor = true;
				for (auto *node = button->GetBoundsComposition()->GetParent(); node; node = node->GetParent()) {
					if (!first_button_ancestor) output << ',';
					first_button_ancestor = false;
					Geometry(output, node);
				}
				output << R"(],"ancestors":[)";
				bool first = true;
				for (auto *node = image_node->GetParent(); node; node = node->GetParent()) {
					if (!first) output << ',';
					first = false;
					Geometry(output, node);
				}
				output << "]}";
			}
			output << "]}";
		};
		group("video", panel.images, std::array<GuiControl *, 5>{panel.play, panel.play_line, panel.stop, panel.autoscroll, panel.secondary_subtitles},
			  std::array{AEGISUB_NATIVE_BITMAP(button_play), AEGISUB_NATIVE_BITMAP(button_playline), AEGISUB_NATIVE_BITMAP(button_pause), AEGISUB_NATIVE_BITMAP(toggle_video_autoscroll), AEGISUB_NATIVE_BITMAP(toggle_video_secondary_subtitles)});
		auto const *line = document.ActiveLine();
		auto const tool = workspace->Video().GetVisualTool();
		auto const& video_state = workspace->Video().Snapshot();
		auto const& timecodes = video_state.summary.timecodes;
		bool const controller_mode = tool != VideoVisualTool::None && tool != VideoVisualTool::Measure && tool != VideoVisualTool::MotionTrack;
		auto const frame = std::max(0, video_state.displayed_frame);
		bool const active_visible = line && !line->Comment && timecodes.IsLoaded() &&
									frame >= timecodes.FrameAtTime(line->Start, agi::vfr::START) && frame <= timecodes.FrameAtTime(line->End, agi::vfr::END);
		bool const has_move = controller_mode && active_visible && line->Text.get().find("\\move(") != std::string::npos;
		group("visual", panel.visual_images, std::array<GuiControl *, 12>{panel.visual_tools[0], panel.visual_tools[1], panel.visual_tools[2], panel.visual_tools[3], panel.visual_tools[4], panel.visual_tools[5], panel.visual_move, panel.visual_normalize[0], panel.visual_normalize[1], panel.visual_tools[6], panel.visual_tools[7], panel.visual_tools[8]},
			  std::array{AEGISUB_NATIVE_BITMAP(visual_standard), AEGISUB_NATIVE_BITMAP(visual_move), AEGISUB_NATIVE_BITMAP(visual_clip), AEGISUB_NATIVE_BITMAP(visual_rotatez), AEGISUB_NATIVE_BITMAP(visual_rotatexy), AEGISUB_NATIVE_BITMAP(visual_scale), has_move ? AEGISUB_NATIVE_BITMAP(visual_move_conv_pos) : AEGISUB_NATIVE_BITMAP(visual_move_conv_move), AEGISUB_NATIVE_BITMAP(visual_scale_x_100), AEGISUB_NATIVE_BITMAP(visual_scale_y_100), AEGISUB_NATIVE_BITMAP(visual_shear), AEGISUB_NATIVE_BITMAP(visual_vector_clip), AEGISUB_NATIVE_BITMAP(visual_measure)});
		group("geometry", std::array{panel.geometry_linking_image}, std::array{panel.geometry_linking}, std::array{AEGISUB_NATIVE_BITMAP(toggle_audio_link)});
		group("motion", std::array{panel.motion_track_image}, std::array{panel.motion_track}, std::array{AEGISUB_NATIVE_BITMAP(motion_track_button)});
		group("vector", panel.visual_vector_images, panel.visual_vector_modes,
			  std::array{AEGISUB_NATIVE_BITMAP(visual_vector_clip_drag), AEGISUB_NATIVE_BITMAP(visual_vector_clip_line), AEGISUB_NATIVE_BITMAP(visual_vector_clip_bicubic), AEGISUB_NATIVE_BITMAP(visual_vector_clip_convert), AEGISUB_NATIVE_BITMAP(visual_vector_clip_insert), AEGISUB_NATIVE_BITMAP(visual_vector_clip_remove), AEGISUB_NATIVE_BITMAP(visual_vector_clip_freehand), AEGISUB_NATIVE_BITMAP(visual_vector_clip_freehand_smooth), AEGISUB_NATIVE_BITMAP(visual_vector_clip_move)});
		group("measure", panel.visual_measure_images, std::array<GuiControl *, 9>{panel.visual_measure_modes[0], panel.visual_measure_modes[1], panel.visual_measure_actions[0], panel.visual_measure_actions[1], panel.visual_measure_actions[2], panel.visual_measure_actions[3], panel.visual_measure_actions[4], panel.visual_measure_actions[5], panel.visual_measure_actions[6]},
			  std::array{AEGISUB_NATIVE_BITMAP(visual_vector_clip_line), AEGISUB_NATIVE_BITMAP(visual_vector_clip_drag), AEGISUB_NATIVE_BITMAP(delete_button), AEGISUB_NATIVE_BITMAP(undo_button), AEGISUB_NATIVE_BITMAP(visual_scale), AEGISUB_NATIVE_BITMAP(visual_rotatexy), AEGISUB_NATIVE_BITMAP(visual_rotatez), AEGISUB_NATIVE_BITMAP(button_audio_commit), AEGISUB_NATIVE_BITMAP(delete_button)});
		output << "]}";
	}
	void ToolbarSnapshot(std::ostream& output) {
		static const std::array expected_bitmaps{
			AEGISUB_NATIVE_BITMAP(new_toolbutton), AEGISUB_NATIVE_BITMAP(open_toolbutton), AEGISUB_NATIVE_BITMAP(save_toolbutton),
			AEGISUB_NATIVE_BITMAP(jumpto_button), AEGISUB_NATIVE_BITMAP(zoom_in_button), AEGISUB_NATIVE_BITMAP(zoom_out_button),
			AEGISUB_NATIVE_BITMAP(video_to_substart), AEGISUB_NATIVE_BITMAP(video_to_subend), AEGISUB_NATIVE_BITMAP(substart_to_video),
			AEGISUB_NATIVE_BITMAP(subend_to_video), AEGISUB_NATIVE_BITMAP(select_visible_button), AEGISUB_NATIVE_BITMAP(snap_subs_to_scene),
			AEGISUB_NATIVE_BITMAP(shift_to_frame), AEGISUB_NATIVE_BITMAP(button_align), AEGISUB_NATIVE_BITMAP(style_toolbutton),
			AEGISUB_NATIVE_BITMAP(properties_toolbutton), AEGISUB_NATIVE_BITMAP(attach_button), AEGISUB_NATIVE_BITMAP(font_collector_button),
			AEGISUB_NATIVE_BITMAP(automation_toolbutton), AEGISUB_NATIVE_BITMAP(assdraw), AEGISUB_NATIVE_BITMAP(shift_times_toolbutton),
			AEGISUB_NATIVE_BITMAP(styling_toolbutton), AEGISUB_NATIVE_BITMAP(translation_toolbutton), AEGISUB_NATIVE_BITMAP(resample_toolbutton),
			AEGISUB_NATIVE_BITMAP(timing_processor_toolbutton), AEGISUB_NATIVE_BITMAP(kara_timing_copier), AEGISUB_NATIVE_BITMAP(spellcheck_toolbutton),
			AEGISUB_NATIVE_BITMAP(options_button), AEGISUB_NATIVE_BITMAP(toggle_tag_hiding)};
		static std::map<unsigned char const *, std::uint64_t> expected_digests;
		static std::map<INativeImage *, std::uint64_t> observed_digests;
		auto digest = [](INativeImageFrame *frame) {
			auto *bitmap = windows::GetWICBitmap(frame);
			Require(bitmap, "Toolbar image has no independently readable WIC pixels");
			Microsoft::WRL::ComPtr<IWICFormatConverter> converter;
			Require(SUCCEEDED(windows::GetWICImagingFactory()->CreateFormatConverter(&converter)) &&
						SUCCEEDED(converter->Initialize(bitmap, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)),
					"Could not convert toolbar native pixels");
			UINT width = 0, height = 0;
			Require(SUCCEEDED(converter->GetSize(&width, &height)) && width && height, "Toolbar native bitmap dimensions are empty");
			std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 4);
			Require(SUCCEEDED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.size()), pixels.data())), "Could not read toolbar native pixels");
			std::uint64_t hash = 14695981039346656037ULL;
			for (auto value : pixels) {
				hash ^= value;
				hash *= 1099511628211ULL;
			}
			return hash;
		};
		auto const logical_size = std::max<std::int64_t>(0, OPT_GET("App/Toolbar Icon Size")->GetInt());
		auto const device_size = std::max<std::int64_t>(1, static_cast<std::int64_t>(logical_size * static_cast<double>(::GetDpiForSystem()) / 96.0));
		std::size_t slot = 4;
		constexpr int widths[]{16, 24, 32, 48, 64};
		for (std::size_t i = 0; i < 5; ++i)
			if (widths[i] >= device_size) {
				slot = i;
				break;
			}
		auto const& buttons = editor->GetMainToolbarButtons();
		Require(buttons.size() == 29, "Toolbar observation requires all actual mounted buttons");
		GuiFlowComposition *flow = nullptr;
		for (auto *node = buttons.front().second->GetBoundsComposition()->GetParent(); node && !flow; node = node->GetParent())
			flow = dynamic_cast<GuiFlowComposition *>(node);
		Require(flow, "Actual toolbar has no Flow composition");
		GuiTableComposition *table = nullptr;
		for (auto *node = flow->GetParent(); node && !table; node = node->GetParent())
			table = dynamic_cast<GuiTableComposition *>(node);
		Require(table, "Actual toolbar has no workspace table");
		auto row = table->GetRowOption(1);
		output << R"(,"toolbar":{"show":)" << OPT_GET("App/Show Toolbar")->GetBool()
			   << R"(,"size":)" << OPT_GET("App/Toolbar Icon Size")->GetInt()
			   << R"(,"system_dpi":)" << ::GetDpiForSystem() << R"(,"flow":)";
		Geometry(output, flow);
		output << R"(,"row_type":)" << static_cast<int>(row.composeType) << R"(,"row_absolute":)" << row.absolute << R"(,"cell":)";
		Geometry(output, table->GetSitedCell(1, 0));
		output << R"(,"work_cell":)";
		Geometry(output, table->GetSitedCell(2, 0));
		output << R"(,"items":[)";
		for (vint i = 0; i < flow->Children().Count(); ++i) {
			if (i)
				output << ',';
			auto *item = flow->Children()[i];
			bool button_item = false;
			for (auto const& entry : buttons)
				button_item = button_item || entry.second->GetBoundsComposition()->GetParent() == item;
			output << R"({"button":)" << button_item << R"(,"geometry":)";
			Geometry(output, item);
			output << '}';
		}
		output << R"(],"buttons":[)";
		auto *root = owner.GetBoundsComposition();
		auto const root_bounds = root->GetGlobalBounds();
		for (std::size_t i = 0; i < buttons.size(); ++i) {
			if (i)
				output << ',';
			auto const& [command, button] = buttons[i];
			auto *bounds = button->GetBoundsComposition();
			auto rect = bounds->GetGlobalBounds();
			auto *hit = root->FindVisibleComposition(Point((rect.x1 + rect.x2) / 2 - root_bounds.x1, (rect.y1 + rect.y2) / 2 - root_bounds.y1), true);
			bool hit_button = false;
			for (auto *node = hit; node; node = node->GetParent())
				hit_button = hit_button || node == bounds;
			elements::GuiImageFrameElement *image = nullptr;
			GuiGraphicsComposition *image_node = nullptr;
			std::vector<GuiGraphicsComposition *> pending{bounds};
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				if (auto *element = dynamic_cast<elements::GuiImageFrameElement *>(node->GetOwnedElement().Obj())) {
					Require(!image, "Toolbar button contains more than one actual image frame");
					image = element;
					image_node = node;
				}
				for (auto *child : node->Children())
					pending.push_back(child);
			}
			Require(image && image->GetImage(), "Toolbar button has no decoded native image");
			auto frame = image->GetFrameIndex();
			auto pixels = image->GetImage()->GetFrame(frame)->GetSize();
			auto resource = expected_bitmaps[i].data[slot];
			if (!expected_digests.contains(resource)) {
				auto expected = GetCurrentController()->ImageService()->CreateImageFromMemory(const_cast<unsigned char *>(resource), static_cast<vint>(expected_bitmaps[i].length[slot]));
				Require(expected && expected->GetFrameCount() == 1, "Toolbar resource oracle failed to decode");
				expected_digests[resource] = digest(expected->GetFrame(0));
			}
			auto native = image->GetImage();
			if (!observed_digests.contains(native.Obj()))
				observed_digests[native.Obj()] = digest(native->GetFrame(frame));
			output << R"({"command":)" << Json(command) << R"(,"enabled":)" << button->GetEnabled()
				   << R"(,"hit":)" << hit_button << R"(,"before":)" << toolbar_before[i] << R"(,"clicked":)" << toolbar_clicked[i]
				   << R"(,"frame":)" << frame << R"(,"pixels":[)" << pixels.x << ',' << pixels.y
				   << R"(],"native_digest":)" << Json(std::to_string(observed_digests.at(native.Obj()))) << R"(,"expected_resource_digest":)" << Json(std::to_string(expected_digests.at(resource))) << R"(,"geometry":)";
			Geometry(output, bounds);
			output << R"(,"image":)";
			Geometry(output, image_node);
			output << '}';
		}
		auto *focus = owner.GetGraphicsHost()->GetFocusedComposition();
		std::string focus_role = focus ? "other" : "none";
		for (auto *node = focus; node; node = node->GetParent()) {
			for (std::size_t i = 0; i < buttons.size(); ++i)
				if (node == buttons[i].second->GetBoundsComposition())
					focus_role = "toolbar" + std::to_string(i);
			for (auto const& [role, control] : std::array<std::pair<char const *, GuiControl *>, 8>{{{"body", editor->GetTextEditor()}, {"start", editor->GetStartEditor()}, {"end", editor->GetEndEditor()}, {"actor", editor->GetActorEditor()}, {"effect", editor->GetEffectEditor()}, {"layer", editor->GetLayerEditor()}, {"margin", editor->GetMarginEditor(0)}, {"grid", editor->GetGrid()}}})
				if (node == control->GetBoundsComposition())
					focus_role = role;
		}
		output << R"(],"focus":{"role":)" << Json(focus_role) << R"(,"visible":)" << (focus && focus->GetEventuallyVisible()) << R"(},"ui":)";
		if (preferences && preferences->GetWindow()->GetOpening()) {
			auto *control = preferences->GetControl("toolbarIconSize");
			generated::NumericSpinner *spinner = nullptr;
			for (auto *parent = control; parent && !spinner; parent = parent->GetParent())
				spinner = dynamic_cast<generated::NumericSpinner *>(parent);
			Require(spinner && spinner->GetTextEditor() == control, "Toolbar icon size must resolve its actual native spinner editor");
			output << R"({"valid":)" << spinner->GetValid() << R"(,"minimum":)" << spinner->GetMinimum() << R"(,"maximum":)" << spinner->GetMaximum()
				   << R"(,"up":)" << spinner->GetIncreaseButton()->GetEnabled() << R"(,"down":)" << spinner->GetDecreaseButton()->GetEnabled() << '}';
		}
		else
			output << "null";
		output << '}';
	}
	std::string PreviewName(std::size_t index) {
		auto const key = std::string_view(PreferencesPlaceholderFields()[index].option_key);
		if (key == "Subtitle/Highlight/Syntax")
			return "syntaxHighlighting";
		if (key == "Subtitle/Highlight/Color Swatches")
			return "colorSwatches";
		if (key == "Colour/Subtitle/Syntax/Underline/Drawing Endpoint")
			return "drawingEndpointUnderline";
		auto const control_index = index < 63 ? index : index + 1;
		auto const field = control_index < 115 ? control_index : control_index < 163 ? control_index + 2
																 : control_index + 3;
		switch (field) {
			case 1: return "showToolbar";
			case 2: return "saveUiState";
			case 3: return "toolbarIconSize";
			case 4: return "linkedFilePolicy";
			case 5: return "undoLevels";
			case 6: return "mruLimit";
			case 79: return "callTips";
			case 80: return "timeEditOverwrite";
			case 85: return "editorPreferredHeight";
			case 86: return "marginSpinStep";
			case 106: return "characterLimit";
			case 107: return "cpsWarningThreshold";
			case 108: return "cpsErrorThreshold";
			case 109: return "showDecimalCps";
			case 112: return "gridFocusOnClick";
			case 113: return "gridFrameHighlight";
			case 114: return "gridOverrideReplacement";
			case 117: return "translationSkipWhitespace";
			case 7: return "defaultStyleNewFiles";
			case 8: return "defaultStyleMicroDvd";
			case 9: return "defaultStyleSrt";
			case 10: return "defaultStyleTtxt";
			case 11: return "defaultStylePlainText";
			case 12: return "discordEnabled";
			case 13: return "discordApplicationId";
			case 14: return "discordApplicationName";
			case 15: return "discordLargeImageKey";
			case 17: return "audioSkiaEnabled";
			case 18: return "wheelZoom";
			case 19: return "audioLockScrollOnCursor";
			case 20: return "snapMarkers";
			case 21: return "audioFocus";
			case 22: return "audioWhenVideoStepping";
			case 23: return "dragTiming";
			case 24: return "audioDefaultDuration";
			case 25: return "audioLeadIn";
			case 26: return "audioLeadOut";
			case 27: return "audioPlayBefore";
			case 28: return "audioPlayAfter";
			case 29: return "audioPlayBegin";
			case 30: return "audioPlayEnd";
			case 31: return "dragSensitivitySpinner";
			case 32: return "dragDeadZoneSpinner";
			case 33: return "audioLineBoundariesThickness";
			case 34: return "snapDistanceSpinner";
			case 35: return "audioInactiveLinesDisplayMode";
			case 36: return "audioInactiveComments";
			case 37: return "audioDialogueKeyframes";
			case 39: return "audioCursorTime";
			case 40: return "videoPosition";
			case 41: return "audioSeconds";
			case 42: return "audioWaveformStyle";
			case 43: return "spectrumQuality";
			case 44: return "spectrumInputFormat";
			case 45: return "spectrumComputationMode";
			case 46: return "spectrumMonoMixMode";
			case 47: return "spectrumFreqCurve";
			case 48: return "audioOverlayFontFace";
			case 49: return "audioOverlayFontSize";
			case 50: return "videoSliderKeyframes";
			case 51: return "subtitleSync";
			case 52: return "videoOpenAudio";
			case 53: return "videoWheelAction";
			case 54: return "videoCtrlScroll";
			case 55: return "videoShiftScroll";
			case 56: return "defaultZoom";
			case 57: return "fastJumpStepSpinner";
			case 58: return "screenshotPath";
			case 59: return "scriptResolutionAuto";
			case 60: return "scriptResolutionWidthSpinner";
			case 61: return "scriptResolutionHeightSpinner";
			case 62: return "scriptResolutionMismatch";
			case 142: return "audioSpectrumScheme";
			case 143: return "audioWaveformScheme";
			case 164: return "commandButtonsEnabled";
			case 168: return "autosaveEnabled";
			case 169: return "autosaveIntervalSpinner";
			case 170: return "autosavePath";
			case 171: return "autosaveOnEveryChange";
			case 172: return "backupEnabled";
			case 173: return "backupPath";
			case 174: return "reloadExternalChanges";
			case 175: return "automationBasePath";
			case 176: return "automationIncludePath";
			case 177: return "automationAutoloadPath";
			case 178: return "automationTraceLevel";
			case 179: return "automationAutoreloadMode";
			case 180: return "debugListenPortSpinner";
			case 181: return "debugRequireToken";
			case 182: return "debugToken";
			case 189: return "audioProvider";
			case 190: return "audioPlayer";
			case 191: return "audioCacheType";
			case 192: return "audioCachePath";
			case 193: return "spectrumCacheMemorySpinner";
			case 196: return "ffmsAudioErrorHandling";
			case 197: return "ffmsAudioIndexAllTracks";
			case 198: return "ffmsAudioDownmix";
			case 199: return "lsmasAudioDownmix";
			case 202: return "audioBufferLatency";
			case 203: return "audioBufferLength";
			case 204: return "videoProvider";
			case 205: return "videoRenderer";
			case 206: return "subtitleProvider";
			case 207: return "videoCacheMemory";
			case 211: return "ffmsLogLevel";
			case 212: return "ffmsVideoThreads";
			case 213: return "ffmsUnsafeSeeking";
			case 214: return "lsmasThreads";
			case 215: return "sceneChangeBackend";
			default: break;
		}
		auto number = std::to_string(field);
		return "previewValue" + std::string(3 - number.size(), '0') + number;
	}
	GuiScrollContainer *ActivePage() {
		auto const& page = PreferencesPreviewPages()[preferences->SelectedPage()];
		return static_cast<GuiScrollContainer *>(preferences->GetControl(std::string{"page:"} + page.id));
	}
	void CaptureKey(GuiWindow& host) {
		host.GetBoundsComposition()->GetEventReceiver()->keyUp.AttachLambda([this, &host](auto *, GuiKeyEventArgs& args) {
			if (font_catalog_source && args.ctrl && args.shift && !args.alt && !args.osSuper) {
				if (args.code == VKEY::KEY_F8) {
					args.handled = true;
					font_catalog_source->Release();
				}
				else if (args.code == VKEY::KEY_F9) {
					args.handled = true;
					auto *picker = preferences ? preferences->GetFontPickerDialog() : nullptr;
					Require(!picker || !picker->IsOpen(), "Cannot rehold font catalog while picker is open");
					Require(font_family_catalog_cache::GetReadySnapshot() && font_catalog_source->build_count == font_catalog_source->completed,
							"Cannot rehold font catalog before the prior build is ready");
					font_catalog_source->Hold();
					font_family_catalog_cache::Invalidate();
				}
			}
			if (std::filesystem::exists("external-changes-mode.txt") && args.code == VKEY::KEY_F11 && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
				args.handled = true;
				OPT_SET("App/Auto/Reload External Changes")->SetBool(true);
			}
			if (&host == &owner && std::filesystem::exists("toolbar-mode.txt") && args.code == VKEY::KEY_F12 && args.ctrl && args.shift && !args.alt && !args.osSuper) {
				args.handled = true;
				OPT_SET("App/Show Toolbar")->SetBool(!OPT_GET("App/Show Toolbar")->GetBool());
			}
			if (!std::filesystem::exists("commands-bar-mode.txt") && !std::filesystem::exists("character-counter-mode.txt") && !std::filesystem::exists("script-resolution-mode.txt") && !(&host == &owner && std::filesystem::exists("fast-jump-mode.txt")) && args.code == VKEY::KEY_F10 && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
				args.handled = true;
				CaptureRenderer(host);
			}
		});
	}
	void Observe() {
		Require(error.empty(), error.c_str());
		preferences = editor->GetPreferencesDialog();
		if (preferences && !observed_preferences) {
			observed_preferences = true;
			preference_original_font_sizes.clear();
			preference_footer_text_minima.clear();
			ScalePreferencesUiFont();
			CaptureKey(*preferences->GetWindow());
			if (std::filesystem::exists("backup-mode.txt")) {
				static_cast<GuiButton *>(preferences->GetControl("chooseBackupPath"))->BeforeClicked.AttachLambda([this](auto *, auto&) {
					++backup_browse_before;
					std::ofstream("backup-browse-events.jsonl", std::ios::app) << R"({"phase":"before","sequence":)" << backup_browse_before
																			   << R"(,"enabled":)" << (preferences->GetControl("chooseBackupPath")->GetEnabled() ? "true" : "false")
																			   << R"(,"path":)" << Json(Narrow(preferences->GetControl("backupPath")->GetText())) << "}\n";
				});
				static_cast<GuiButton *>(preferences->GetControl("chooseBackupPath"))->Clicked.AttachLambda([this](auto *, auto&) {
					++backup_browse_returned;
					std::ofstream("backup-browse-events.jsonl", std::ios::app) << R"({"phase":"returned","sequence":)" << backup_browse_returned << "}\n";
				});
			}
			preferences->GetWindow()->GetBoundsComposition()->GetEventReceiver()->previewCharInput.AttachLambda([this](auto *, GuiCharEventArgs&) { ++preference_chars; });
			for (auto name : {"apply", "accept"})
				static_cast<GuiButton *>(preferences->GetControl(name))->BeforeClicked.AttachLambda([this](auto *, auto&) { ++applied; });
			for (auto name : {"findHistory", "fontSize", "gridFontSize"}) {
				auto *counter = name == std::string_view{"findHistory"} ? &history_key_ups : name == std::string_view{"fontSize"} ? &font_key_ups
																																  : &grid_font_key_ups;
				preferences->GetControl(name)->GetFocusableComposition()->GetEventReceiver()->keyUp.AttachLambda([counter](auto *, GuiKeyEventArgs& args) {
					if ((args.code == VKEY::KEY_UP || args.code == VKEY::KEY_DOWN) && !args.ctrl && !args.alt && !args.shift && !args.osSuper)
						++*counter;
				});
			}
		}
		bool open = preferences && preferences->GetWindow()->GetOpening();
		if (open)
			preferences->GetWindow()->ForceCalculateSizeImmediately();
		if (open && (std::filesystem::exists("commands-bar-mode.txt") || std::filesystem::exists("character-counter-mode.txt") || std::filesystem::exists("script-resolution-mode.txt")))
			AttachNativeCapture(*preferences->GetWindow(), preferences_capture, preferences_capture_native);
		auto *translation = editor->GetTranslationAssistant();
		bool const translation_open = translation && translation->GetWindow()->GetOpening();
		if (translation_open && std::filesystem::exists("translation-preferences-mode.txt"))
			AttachNativeCapture(*translation->GetWindow(), translation_capture, translation_capture_native);
		auto& observed = PreferencesDialogsPlugin::instance->dialogs;
		bool file_open = observed.file && observed.file->GetOpening();
		if (observed.message && observed.message_generation != observed_message_generation) {
			observed_message = observed.message;
			observed_message_generation = observed.message_generation;
			CaptureKey(*observed.message);
		}
		if (!observed.message)
			observed_message = nullptr;
		auto *manager = editor->GetStyleManagerDialog();
		bool manager_open = manager && manager->GetWindow()->GetOpening();
		auto *style_editor = manager ? manager->GetStyleEditor() : nullptr;
		bool style_editor_open = style_editor && style_editor->GetWindow()->GetOpening();
		auto *style_color = style_editor ? style_editor->GetColorDialog() : nullptr;
		bool style_color_open = style_color && style_color->IsOpen();
		auto options = ReadPreferencesOptions();
		auto const counter_bounds = editor->GetCharCountLabel()->GetBoundsComposition()->GetGlobalBounds();
		auto counter_background = editor->GetCharCountLabel()->GetBoundsComposition()->GetOwnedElement().Cast<elements::GuiSolidBackgroundElement>();
		Require(counter_background, "Actual character counter background element unavailable");
		auto const counter_color = counter_background->GetColor();
		auto const counter_error = OPT_GET("Colour/Subtitle/Syntax/Background/Error")->GetColor();
		std::vector<std::string> parsed_file_names;
		if (file_open && observed.file_name)
			for (auto const& name : observed.file_model->ParseDisplayString(observed.file_name->GetText()))
				parsed_file_names.push_back(Narrow(name));
		auto file_filter = file_open ? observed.file_model->GetSelectedFilter() : Ptr<IFileDialogFilter>{};
		auto file_folder = file_open ? observed.file_model->GetSelectedFolder() : Ptr<IFileDialogFolder>{};
		std::ostringstream output;
		output << std::setprecision(std::numeric_limits<double>::max_digits10) << std::boolalpha << R"({"open":)" << open << R"(,"applied":)" << applied << R"(,"generation":)" << (preferences ? preferences->ShowGeneration() : 0) << R"(,"captureDone":)" << captures
			   << R"(,"preference_chars":)" << preference_chars << R"(,"discord_available":)" <<
#ifdef WITH_DISCORD_PRESENCE
			true
#else
			false
#endif
			   << R"(,"dictionary_available":)" <<
#ifdef WITH_HUNSPELL
			true
#else
			false
#endif
			   << R"(,"accelerated_fft":)" <<
#if defined(WITH_PFFFT) || defined(WITH_FFTW3)
			true
#else
			false
#endif
			   << R"(,"spectrum_cache_available":)" << spectrum_cache_available << R"(,"spectrum_cache_memory":)" << options.spectrum_cache_memory
			   << R"(,"skia_audio_active":)" << workspace->Audio().UsesSkiaAudio()
			   << R"(,"confirm":)" << static_cast<bool>(PreferencesDialogsPlugin::instance->dialogs.message) << R"(,"hotkey":)" << Json(hotkeys->GetHotkey("Default", "app/options")) << R"(,"owner_enabled":)" << owner.GetEnabled() << R"(,"loaded":)" << document.HasDocument()
			   << R"(,"hidden_deferred_started":)" << observed.hidden_deferred_started
			   << R"(,"hidden_deferred_destroying":)" << observed.hidden_deferred_destroying
			   << R"(,"hidden_deferred_completed":)" << observed.hidden_deferred_completed
			   << R"(,"open_transition_attempts":)" << observed.open_transition_attempts
			   << R"(,"disposed_notification_attempts":)" << observed.disposed_notification_attempts
			   << R"(,"notification_owner_is_file":)" << (observed.message && observed.file && observed.message->GetNativeWindow()->GetParent() == observed.file->GetNativeWindow())
			   << R"(,"notification_owner_is_main":)" << (observed.message && observed.message->GetNativeWindow()->GetParent() == owner.GetNativeWindow())
			   << R"(,"owner_blocked":)" << owner.GetBlockedByModalWindow()
			   << R"(,"file_enabled":)" << (file_open && observed.file->GetEnabled())
			   << R"(,"file_blocked":)" << (file_open && observed.file->GetBlockedByModalWindow())
			   << R"(,"file_text":)" << Json(file_open && observed.file_name ? Narrow(observed.file_name->GetText()) : "") << R"(,"file_open":)" << file_open << R"(,"file_active":)" << observed.file_active << R"(,"file_accepted":)" << observed.file_accepted << R"(,"file_returned":)" << observed.file_returned << R"(,"file_loading":)" << (file_open && observed.file_model->GetIsLoadingFiles()) << R"(,"loading":)" << loader.IsLoading() << R"(,"cancel_load_enabled":)" << editor->GetButton(EditorAction::CancelLoad)->GetEnabled() << R"(,"srt_expected_errors":)" << srt_expected_errors
			   << R"(,"modified":)" << document.IsModified() << R"(,"can_undo":)" << document.CanUndo() << R"(,"can_redo":)" << document.CanRedo()
			   << R"(,"draft":)" << editor->HasDraft() << R"(,"counter":)" << Json(Narrow(editor->GetCharCountLabel()->GetText()))
			   << R"(,"counter_bounds":[)" << counter_bounds.x1 << ',' << counter_bounds.y1 << ',' << counter_bounds.x2 << ',' << counter_bounds.y2
			   << R"(],"counter_background":[)" << static_cast<int>(counter_color.r) << ',' << static_cast<int>(counter_color.g) << ',' << static_cast<int>(counter_color.b) << ',' << static_cast<int>(counter_color.a)
			   << R"(],"counter_error_color":[)" << static_cast<int>(counter_error.r) << ',' << static_cast<int>(counter_error.g) << ',' << static_cast<int>(counter_error.b) << ']'
			   << R"(,"editor_font_face":)" << Json(Narrow(editor->GetTextEditor()->GetDisplayFont().fontFamily)) << R"(,"editor_font_size":)" << editor->GetTextEditor()->GetDisplayFont().size
			   << R"(,"sentinel":)" << OPT_GET("Audio/Lead/IN")->GetInt() << R"(,"options":{"flags":[)";
		for (std::size_t index = 0; index < options.flags.size(); ++index) {
			if (index)
				output << ',';
			output << options.flags[index];
		}
		output << R"(],"default_style_catalogs":[)";
		for (std::size_t index = 0; index < options.default_style_catalogs.size(); ++index) {
			if (index)
				output << ',';
			output << Json(options.default_style_catalogs[index]);
		}
		output << R"(],"media_flags":[)";
		for (std::size_t index = 0; index < options.media_flags.size(); ++index) {
			if (index)
				output << ',';
			output << options.media_flags[index];
		}
		output << R"(],"media_values":[)";
		for (std::size_t index = 0; index < options.media_values.size(); ++index) {
			if (index)
				output << ',';
			output << options.media_values[index];
		}
		output << R"(],"audio_playback_lengths":[)";
		for (std::size_t i = 0; i < options.audio_playback_lengths.size(); ++i) {
			if (i)
				output << ',';
			output << options.audio_playback_lengths[i];
		}
		output << R"(],"character_limit":)" << options.character_limit << R"(,"cps_warning_threshold":)" << options.cps_warning_threshold
			   << R"(,"cps_error_threshold":)" << options.cps_error_threshold << R"(,"show_decimal_cps":)" << options.show_decimal_cps;
		output << R"(,"audio_when_video_stepping":)" << options.audio_when_video_stepping;
		output << R"(,"audio_skia_enabled":)" << options.audio_skia_enabled;
		output << R"(,"video_slider_keyframes":)" << options.video_slider_keyframes;
		output << R"(,"audio_overlay_font_face":)" << Json(options.audio_overlay_font_face) << R"(,"audio_overlay_font_size":)" << options.audio_overlay_font_size;
		auto const seconds_enabled = OPT_GET("Audio/Display/Draw/Seconds")->GetBool();
		auto const seconds_rgb = OPT_GET("Colour/Audio Display/Seconds Line")->GetColor();
		output << R"(,"audio_seconds":)" << seconds_enabled << R"(,"audio_seconds_color":[)"
			   << static_cast<int>(seconds_rgb.r) << ',' << static_cast<int>(seconds_rgb.g) << ',' << static_cast<int>(seconds_rgb.b) << ']';
		output << R"(,"audio_parameters_values":[)" << options.audio_default_duration << ',' << options.audio_lead_in << ',' << options.audio_lead_out << ',' << options.audio_dialogue_keyframes << ',' << options.audio_waveform_style << ',' << options.spectrum_quality << ',' << options.spectrum_input_format << ',' << options.spectrum_computation_mode << ',' << options.spectrum_mono_mix_mode << ',' << options.spectrum_freq_curve << ']';
		output << R"(,"discord":{"enabled":)" << options.discord_enabled << R"(,"application_id":)" << Json(options.discord_application_id)
			   << R"(,"application_name":)" << Json(options.discord_application_name) << R"(,"large_image_key":)" << Json(options.discord_large_image_key)
			   << R"(,"status":)" << Json(workspace->GetDiscordStatus()) << '}';
		output << R"(,"advanced_media":{"audio_provider":)" << Json(options.audio_provider)
			   << R"(,"audio_player":)" << Json(options.audio_player) << R"(,"video_provider":)" << Json(options.video_provider)
			   << R"(,"latency":)" << options.audio_buffer_latency << R"(,"length":)" << options.audio_buffer_length
			   << R"(,"buffer_available":)" << audio_buffer_available << '}';
		output << R"(,"advanced_provider":{)"
			   << R"("audio_cache_type":)" << options.audio_cache_type
			   << R"(,"audio_cache_path":)" << Json(options.audio_cache_path)
			   << R"(,"ffms_audio_error_handling":)" << Json(options.ffms_audio_error_handling)
			   << R"(,"ffms_audio_index_all_tracks":)" << options.ffms_audio_index_all_tracks
			   << R"(,"ffms_audio_downmix":)" << options.ffms_audio_downmix
			   << R"(,"lsmas_audio_downmix":)" << options.lsmas_audio_downmix
			   << R"(,"video_cache_memory":)" << options.video_cache_memory
			   << R"(,"ffms_log_level":)" << Json(options.ffms_log_level)
			   << R"(,"ffms_video_threads":)" << options.ffms_video_threads
			   << R"(,"ffms_unsafe_seeking":)" << options.ffms_unsafe_seeking
			   << R"(,"lsmas_threads":)" << options.lsmas_threads
			   << R"(,"scenechange_backend":)" << Json(options.scenechange_backend)
			   << R"(,"ffms_available":)" << ffms_available << R"(,"lsmas_available":)" << lsmas_available << R"(,"scene_available":)" << scene_available << '}';

		output << R"(,"screenshot_path":)" << Json(options.screenshot_path)
			   << R"(,"reload_external_changes":)" << options.reload_external_changes << R"(,"autosave_on_every_change":)" << options.autosave_on_every_change << R"(,"autosave_enabled":)" << options.autosave_enabled << R"(,"autosave_interval":)" << options.autosave_interval << R"(,"autosave_path":)" << Json(options.autosave_path)
			   << R"(,"backup_enabled":)" << options.backup_enabled << R"(,"backup_path":)" << Json(options.backup_path);
		output << R"(,"grid_colors":[)";
		for (std::size_t index = 0; index < options.grid_colors.size(); ++index) {
			if (index)
				output << ',';
			auto color = options.grid_colors[index];
			output << '[' << static_cast<int>(color.r) << ',' << static_cast<int>(color.g) << ',' << static_cast<int>(color.b) << ']';
		}
		output << ']';
		auto sentinel_color = OPT_GET("Colour/Subtitle/Syntax/Normal")->GetColor();
		output << R"(,"visual_coordinate_font_size":)" << options.visual_coordinate_font_size;
		output << R"(,"visual_nudge_steps":[)";
		for (std::size_t index = 0; index < options.visual_nudge_steps.size(); ++index) {
			if (index)
				output << ',';
			output << options.visual_nudge_steps[index];
		}
		output << ']';
		output << R"(,"visual_perspective":{"fit_text":)" << options.visual_perspective_fit_text
			   << R"(,"best_fit":)" << options.visual_perspective_best_fit
			   << R"(,"fax_frz_only":)" << options.visual_perspective_fax_frz_only
			   << R"(,"decimal_places":)" << options.visual_perspective_decimal_places
			   << R"(,"shape_tolerance":)" << options.visual_perspective_shape_tolerance
			   << R"(,"nudge_steps":[)" << options.visual_perspective_nudge_steps[0] << ',' << options.visual_perspective_nudge_steps[1] << "]}";
		output << R"(,"visual_appearance":{"autohide":)" << options.visual_autohide << R"(,"shaded_alpha":)" << options.visual_shaded_alpha << R"(,"colors":[)";
		for (std::size_t index = 0; index < options.visual_colors.size(); ++index) {
			if (index)
				output << ',';
			auto const& color = options.visual_colors[index];
			output << '[' << static_cast<int>(color.r) << ',' << static_cast<int>(color.g) << ',' << static_cast<int>(color.b) << ']';
		}
		output << "]}";
		output << R"(,"font_face":)" << Json(options.font_face) << R"(,"font_size":)" << options.font_size << R"(,"editor_preferred_height":)" << options.editor_preferred_height << R"(,"margin_spin_step":)" << options.margin_spin_step << R"(,"fast_jump_step":)" << options.fast_jump_step
			   << R"(,"script_resolution_auto":)" << options.script_resolution_auto << R"(,"script_resolution_width":)" << options.script_resolution_width
			   << R"(,"script_resolution_height":)" << options.script_resolution_height << R"(,"script_resolution_mismatch":)" << options.script_resolution_mismatch << R"(,"grid_font_face":)" << Json(options.grid_font_face) << R"(,"grid_font_size":)" << options.grid_font_size << R"(,"grid_override_replacement":)" << Json(options.grid_override_replacement) << R"(,"grid_focus_on_click":)" << options.grid_focus_on_click << R"(,"grid_frame_highlight":)" << options.grid_frame_highlight << R"(,"grid_inframe_background":[)" << static_cast<int>(options.grid_colors[5].r) << ',' << static_cast<int>(options.grid_colors[5].g) << ',' << static_cast<int>(options.grid_colors[5].b) << ']' << R"(,"translation_skip_whitespace":)" << options.translation_skip_whitespace << R"(,"time_edit_overwrite":)" << options.time_edit_overwrite << R"(,"linked_file_policy":)" << options.linked_file_policy << R"(,"video_open_audio":)" << options.video_open_audio << R"(,"find_history":)" << options.find_history
			   << R"(},"message_generation":)" << observed.message_generation << R"(,"notification_text":)" << Json(observed.message_text) << R"(,"unported":{"bool":)" << OPT_GET("Audio/Display/Draw/Keyframes in Karaoke Mode")->GetBool() << R"(,"int":)" << OPT_GET("Audio/Lead/IN")->GetInt()
			   << R"(,"double":)" << OPT_GET("Tool/Timing Post Processor/Adjacent Bias")->GetDouble() << R"(,"string":)" << Json(OPT_GET("Player/Audio/OSS/Device")->GetString())
			   << R"(,"color":[)" << static_cast<int>(sentinel_color.r) << ',' << static_cast<int>(sentinel_color.g) << ',' << static_cast<int>(sentinel_color.b) << ',' << static_cast<int>(sentinel_color.a) << R"(]},"events":[)";
		bool comma = false;
		if (document.HasDocument())
			for (auto const& line : document.ReadOnlyFile()->Events) {
				if (comma)
					output << ',';
				comma = true;
				output << Json(line.GetEntryData());
			}
		output << R"(],"event_times":[)";
		comma = false;
		if (document.HasDocument())
			for (auto const& line : document.ReadOnlyFile()->Events) {
				if (comma)
					output << ',';
				comma = true;
				output << '[' << line.Start.GetMillisecond() << ',' << line.End.GetMillisecond() << ']';
			}
		output << R"(],"styles":[)";
		comma = false;
		if (document.HasDocument())
			for (auto const& style : document.ReadOnlyFile()->Styles) {
				if (comma)
					output << ',';
				comma = true;
				output << Json(style.GetEntryData());
			}
		output << R"(],"attachments":[)";
		comma = false;
		if (document.HasDocument())
			for (auto const& attachment : document.ReadOnlyFile()->Attachments) {
				if (comma)
					output << ',';
				comma = true;
				output << Json(attachment.GetEntryData());
			}
		output << R"(],"can_save":)" << document.CanSave() << R"(,"save_charset":)" << Json(OPT_GET("App/Save Charset")->GetString());
		output << R"(,"fast_jump_commands":{"next_enabled":)" << workspace->MediaCommands().QueryCommand("video/frame/next/large").enabled
			   << R"(,"prev_enabled":)" << workspace->MediaCommands().QueryCommand("video/frame/prev/large").enabled << '}';
		output << R"(,"fast_jump_native":{"sequence":)" << fast_jump_key_sequence << R"(,"chord":)" << Json(fast_jump_chord)
			   << R"(,"before_frame":)" << fast_jump_before_frame << R"(,"after_frame":)" << fast_jump_after_frame
			   << R"(,"before_phase":)" << fast_jump_before_phase << R"(,"after_phase":)" << fast_jump_after_phase
			   << R"(,"handled":)" << fast_jump_handled << R"(,"source":"native-shortcut-manager-forward"})";
		output << R"(,"translation_fields":{"open":)" << translation_open
			   << R"(,"block":)" << (translation ? translation->CurrentBlock() : 0)
			   << R"(,"original":)" << Json(translation_open ? Narrow(translation->GetOriginal()->GetText()) : "")
			   << R"(,"draft":)" << Json(translation_open ? Narrow(translation->GetTranslation()->GetText()) : "")
			   << R"(,"line_number":)" << Json(translation_open ? Narrow(translation->GetControl("lineNumber")->GetText()) : "")
			   << R"(,"instance_id":)" << reinterpret_cast<std::uintptr_t>(translation) << '}';
		output << R"(,"default_config_fences":)" << default_config_fences << R"(,"color_options":{"x":)" << OPT_GET("Tool/Colour Picker/Last/X")->GetInt() << R"(,"y":)" << OPT_GET("Tool/Colour Picker/Last/Y")->GetInt() << R"(,"recent":[)";
		auto const& recent_colors = OPT_GET("Tool/Colour Picker/Recent Colours")->GetListColor();
		for (std::size_t i = 0; i < recent_colors.size(); ++i) {
			if (i)
				output << ',';
			output << Json(recent_colors[i].GetRgbFormatted());
		}
		output << "]}";
		output << R"(,"style_manager":{"open":)" << manager_open << R"(,"prompt":)" << static_cast<bool>(manager && manager->GetPromptWindow()) << R"(,"editor":)" << style_editor_open << R"(,"color":)" << style_color_open << R"(,"catalog":)" << Json(manager_open ? Narrow(manager->GetCatalogControl()->GetText()) : "") << R"(,"storage":[)";
		if (manager_open)
			for (vint i = 0; i < manager->GetStorageList()->GetItems().Count(); ++i) {
				if (i)
					output << ',';
				output << Json(Narrow(manager->GetStorageList()->GetItems()[i]->GetText()));
			}
		output << R"(],"current":[)";
		if (manager_open)
			for (vint i = 0; i < manager->GetCurrentList()->GetItems().Count(); ++i) {
				if (i)
					output << ',';
				output << Json(Narrow(manager->GetCurrentList()->GetItems()[i]->GetText()));
			}
		output << R"(],"editor_fields":{)";
		if (style_editor_open) {
			bool field_comma = false;
			for (auto name : {"name", "family", "fontsize", "margin0", "margin1", "margin2"}) {
				if (field_comma)
					output << ',';
				field_comma = true;
				output << Json(name) << ':' << Json(Narrow(style_editor->GetControl(name)->GetText()));
			}
		}
		output << "}}";

		output << R"(,"file_accept_enabled":)" << (file_open && observed.file_accept && observed.file_accept->GetEnabled())
			   << R"(,"file_accept_visually_enabled":)" << (file_open && observed.file_accept && observed.file_accept->GetVisuallyEnabled())
			   << R"(,"file_accept_before":)" << observed.file_accept_before << R"(,"file_accept_after":)" << observed.file_accept_after
			   << R"(,"file_filter":)" << Json(file_filter ? Narrow(file_filter->GetFilter()) : "")
			   << R"(,"file_default_extension":)" << Json(file_open ? Narrow(observed.file_model->GetDefaultExtension()) : "")
			   << R"(,"file_folder":)" << Json(file_folder ? Narrow(file_folder->GetFullPath()) : "") << R"(,"file_parsed_names":[)";
		for (std::size_t i = 0; i < parsed_file_names.size(); ++i) {
			if (i)
				output << ',';
			output << Json(parsed_file_names[i]);
		}
		output << R"(],"process_directory":)" << Json(agi::fs::PathToString(std::filesystem::current_path()))
			   << R"(,"drive_relative_probe":)" << Json(agi::fs::PathToString(std::filesystem::absolute(std::filesystem::current_path().root_name() / L"root-fixture.mkv")))
			   << R"(,"file_full_paths":[)";
		for (std::size_t i = 0; i < observed.file_full_paths.size(); ++i) {
			if (i)
				output << ',';
			output << Json(observed.file_full_paths[i]);
		}
		output << R"(],"file_names":[)";
		for (std::size_t i = 0; i < observed.file_names.size(); ++i) {
			if (i)
				output << ',';
			output << Json(observed.file_names[i]);
		}
		auto begin = editor->GetTextEditor()->GetCaretBegin(), end = editor->GetTextEditor()->GetCaretEnd();
		auto selection = document.TextSelection();
		output << R"(],"editor":{"status":)" << Json(Narrow(editor->GetStatusLabel()->GetText())) << R"(},"owner_fields":{"start":)" << Json(Narrow(editor->GetStartEditor()->GetText()))
			   << R"(,"end":)" << Json(Narrow(editor->GetEndEditor()->GetText()))
			   << R"(,"actor":)" << Json(Narrow(editor->GetActorEditor()->GetText()))
			   << R"(,"effect":)" << Json(Narrow(editor->GetEffectEditor()->GetText()))
			   << R"(,"layer":)" << Json(Narrow(editor->GetLayerEditor()->GetText()))
			   << R"(,"margin":)" << Json(Narrow(editor->GetMarginEditor(0)->GetText()))
			   << R"(,"body":)" << Json(Narrow(editor->GetTextEditor()->GetText())) << R"(},"body_caret":[)" << begin.row << ',' << begin.column << ',' << end.row << ',' << end.column
			   << R"(],"selection":[)" << selection.insertion_point << ',' << selection.selection_start << ',' << selection.selection_end << R"(],"revision":)" << document.Revision() << R"(,"committed_revision":)" << document.CommittedRevision() << R"(,"active":)" << document.ActiveRow() << R"(,"anchor":)" << document.AnchorRow();

		auto *grid = editor->GetGrid();
		auto snapshot = grid->DebugSnapshot();
		auto *scroll = grid->GetVerticalScroll();
		auto *columns = dynamic_cast<list::IColumnItemView *>(grid->GetItemProvider()->RequestView(list::IColumnItemView::Identifier));
		Require(columns, "Actual grid column view unavailable");
		output << R"(,"source":)" << Json(document.Path().filename().string()) << R"(,"source_events":[)" << content_events << ',' << active_events << ',' << selected_events << ',' << text_selection_events
			   << R"(],"grid":{"face":)" << Json(Narrow(grid->GetDisplayFont().fontFamily)) << R"(,"size":)" << grid->GetDisplayFont().size
			   << R"(,"first":)" << snapshot.first_visible_row << R"(,"total":)" << scroll->GetTotalSize() << R"(,"override_mode":)" << OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() << R"(,"page":)" << scroll->GetPageSize() << R"(,"position":)" << scroll->GetPosition() << R"(,"columns":[)";
		for (std::size_t index = 0; index < snapshot.column_widths.size(); ++index) {
			if (index)
				output << ',';
			output << snapshot.column_widths[index];
		}
		output << R"(],"column_minimums":[)";
		for (std::size_t index = 0; index < snapshot.column_minimums.size(); ++index) {
			if (index)
				output << ',';
			output << snapshot.column_minimums[index];
		}
		output << R"(],"manual_columns":[)";
		for (std::size_t index = 0; index < snapshot.manual_columns.size(); ++index) {
			if (index)
				output << ',';
			output << snapshot.manual_columns[index];
		}
		output << R"(],"metadata_scanned_rows":)" << snapshot.metadata_scanned_rows
			   << R"(,"metadata_updated_rows":)" << snapshot.metadata_updated_rows
			   << R"(,"column_text_measurements":)" << snapshot.column_text_measurements
			   << R"(,"column_layout_publications":)" << snapshot.column_layout_publications;
		output << R"(,"selected":[)";
		for (std::size_t index = 0; index < snapshot.selected_rows.size(); ++index) {
			if (index)
				output << ',';
			output << snapshot.selected_rows[index];
		}
		output << R"(],"ids":[)";
		for (std::size_t index = 0; index < snapshot.visible_line_ids.size(); ++index) {
			if (index)
				output << ',';
			output << snapshot.visible_line_ids[index];
		}
		output << ']';
		auto *column_arranger = dynamic_cast<list::ListViewColumnItemArranger *>(grid->GetArranger());
		Require(column_arranger && std::cmp_equal(column_arranger->GetColumnButtons().Count(), snapshot.displayed_columns.size()), "Actual grid header count differs from the visible column map");
		output << R"(,"header_titles":[)";
		for (vl::vint index = 0; index < column_arranger->GetColumnButtons().Count(); ++index) {
			if (index)
				output << ',';
			output << Json(Narrow(column_arranger->GetColumnButtons()[index]->GetText()));
		}
		output << ']';
		auto header_bounds = column_arranger->GetColumnButtons()[0]->GetBoundsComposition()->GetGlobalBounds();
		auto viewport_bounds = grid->GetContainerComposition()->GetGlobalBounds();
		output << R"(,"viewport_bounds":[)" << viewport_bounds.x1 << ',' << viewport_bounds.y1 << ',' << viewport_bounds.x2 << ',' << viewport_bounds.y2 << ']';
		output << R"(,"header_bounds":[)" << header_bounds.x1 << ',' << header_bounds.y1 << ',' << header_bounds.x2 << ',' << header_bounds.y2
			   << R"(],"header_sample":[)" << header_bounds.x2 - 5 << ',' << header_bounds.y1 + 5 << R"(],"rows":[)";
		bool row_comma = false;
		for (int row : snapshot.visible_row_indices) {
			if (auto *style = grid->GetArranger()->GetVisibleStyle(row)) {
				if (row_comma)
					output << ',';
				row_comma = true;

				std::vector<GuiGraphicsComposition *> pending{style};
				struct LabelGeometry {
					Rect text;
					Rect cell;
					elements::GuiSolidLabelElement *label = nullptr;
				};
				auto const& displayed = snapshot.displayed_columns;
				std::vector<LabelGeometry> labels(displayed.size());
				std::vector<Rect> vertical_lines;
				while (!pending.empty()) {
					auto *node = pending.back();
					pending.pop_back();
					if (!aegisub::gacui::smoke::IsSubtitleGridContentComposition(node))
						continue;
					if (dynamic_cast<GuiCellComposition *>(node->GetParent()) && node->GetOwnedElement().Cast<elements::GuiSolidBackgroundElement>() && node->GetGlobalBounds().Width() == 1)
						vertical_lines.push_back(node->GetGlobalBounds());
					if (auto label = node->GetOwnedElement().Cast<elements::GuiSolidLabelElement>()) {
						// The primary label is nested inside the outer detail-table cell.
						GuiCellComposition *cell = nullptr;
						for (auto *parent = node->GetParent(); parent != style; parent = parent->GetParent()) {
							auto *candidate = dynamic_cast<GuiCellComposition *>(parent);
							if (candidate && candidate->GetTableParent() && candidate->GetTableParent()->GetParent() == style) {
								cell = candidate;
								break;
							}
						}
						Require(cell && cell->GetColumn() >= 0 && std::cmp_less(cell->GetColumn(), labels.size()),
								"Actual grid label has no visible detail-table column");
						auto& entry = labels[cell->GetColumn()];
						Require(!entry.label, "Actual grid column contains more than one label");
						entry = {.text = node->GetGlobalBounds(), .cell = cell->GetGlobalBounds(), .label = label.Obj()};
					}
					for (auto *child : node->Children())
						pending.push_back(child);
				}

				auto *button = dynamic_cast<GuiSelectableButton *>(style->GetRelatedControl());
				auto *background = dynamic_cast<generated::SubtitleGridRowBackground *>(button->GetControlTemplateObject());
				Require(background && background->Children().Count() == 5, "Actual frame-highlight row template unavailable");
				auto *overlay = background->Children()[2];
				auto tint = overlay->GetOwnedElement().Cast<elements::GuiSolidBackgroundElement>();
				auto *native_theme = dynamic_cast<templates::GuiSelectableButtonTemplate *>(background->Children()[0]->Children()[0]);
				Require(tint && native_theme, "Actual tint layer or original native theme missing");
				auto tint_color = tint->GetColor();
				auto row_bounds = style->GetGlobalBounds();
				auto const& font = style->GetFont();
				Require(std::ranges::all_of(labels, &LabelGeometry::label), "Actual grid labels differ from the visible column map");
				auto label_for = [&](aegisub::grid::SubtitleGridColumn column) -> LabelGeometry const * {
					auto position = std::ranges::find(displayed, column);
					return position == displayed.end() ? nullptr : &labels[position - displayed.begin()];
				};
				auto const *text = label_for(aegisub::grid::SubtitleGridColumn::Text);
				Require(text, "The mandatory Text column is missing from the realized row");
				auto const *layer = label_for(aegisub::grid::SubtitleGridColumn::Layer);
				auto const *cps = label_for(aegisub::grid::SubtitleGridColumn::Cps);
				auto const foreground = text->label->GetColor();
				bool const in_frame = background->GetVisibleAtCurrentFrame() && !style->GetSelected() && !background->GetComment();
				auto rect_json = [&](char const *name, Rect bounds) {
					output << ",\"" << name << "\":[" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << ']';
				};
				output << R"({"row":)" << row << R"(,"height":)" << style->GetCachedBounds().Height() << R"(,"face":)" << Json(Narrow(font.fontFamily))
					   << R"(,"size":)" << font.size << R"(,"bold":)" << font.bold << R"(,"native_id":)" << reinterpret_cast<std::uintptr_t>(style) << R"(,"selected":)" << style->GetSelected() << R"(,"text":)" << Json(Narrow(text->label->GetText())) << R"(,"comment":)" << background->GetComment() << R"(,"overlay":)" << in_frame
					   << R"(,"theme_selected":)" << native_theme->GetSelected() << R"(,"theme_focused":)" << native_theme->GetFocused() << R"(,"background_focused":)" << background->GetFocused() << R"(,"theme_state":)" << static_cast<int>(native_theme->GetState()) << R"(,"background_state":)" << static_cast<int>(background->GetState())
					   << R"(,"tint":[)" << static_cast<int>(tint_color.r) << ',' << static_cast<int>(tint_color.g) << ',' << static_cast<int>(tint_color.b) << ',' << static_cast<int>(tint_color.a)
					   << R"(],"foreground":[)" << static_cast<int>(foreground.r) << ',' << static_cast<int>(foreground.g) << ',' << static_cast<int>(foreground.b) << ',' << static_cast<int>(foreground.a)
					   << R"(],"sample":)";
				if (layer)
					output << '[' << layer->cell.x1 + 3 << ',' << (row_bounds.y1 + row_bounds.y2) / 2 << ']';
				else
					output << "null";
				rect_json("bounds", row_bounds);
				rect_json("text_bounds", text->text);
				rect_json("left_bounds", background->Children()[1]->Children()[0]->GetGlobalBounds());
				rect_json("border_bounds", background->Children()[4]->GetGlobalBounds());
				if (cps) {
					rect_json("cps_bounds", cps->cell);
					output << R"(,"cps_text":)" << Json(Narrow(cps->label->GetText()));
				} else {
					output << R"(,"cps_bounds":null,"cps_text":null)";
				}
				output << R"(,"vertical_lines":[)";
				for (std::size_t i = 0; i < vertical_lines.size(); ++i) {
					if (i)
						output << ',';
					auto bounds = vertical_lines[i];
					output << '[' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << ']';
				}
				output << "]}";
			}
		}
		output << R"(],"document_ids":[)";
		for (int row = 0; row < document.RowCount(); ++row) {
			if (row)
				output << ',';
			output << document.QueryRows(row, 1).rows.front().line_id;
		}
		output << "]}";
		output << R"(,"script_info":{"play_res_x":)" << (document.ReadOnlyFile() ? document.ReadOnlyFile()->GetScriptInfoAsInt("PlayResX") : 0) << R"(,"play_res_y":)" << (document.ReadOnlyFile() ? document.ReadOnlyFile()->GetScriptInfoAsInt("PlayResY") : 0) << '}';
		output << R"(,"script_info_entries":[)";
		comma = false;
		if (auto const *file = document.ReadOnlyFile()) {
			for (auto const& info : file->Info) {
				if (comma)
					output << ',';
				comma = true;
				output << Json(info.GetEntryData());
			}
		}
		output << ']';
		output << R"(,"project_references":{)";
		if (auto const *file = document.ReadOnlyFile()) {
			auto const& properties = file->Properties;
			output << R"("audio":)" << Json(properties.audio_file) << R"(,"video":)" << Json(properties.video_file)
				   << R"(,"timecodes":)" << Json(properties.timecodes_file) << R"(,"keyframes":)" << Json(properties.keyframes_file)
				   << R"(,"secondary_subtitles":)" << Json(properties.secondary_subtitles_file) << R"(,"automation_scripts":)" << Json(properties.automation_scripts);
		}
		output << '}';
		auto *picker = preferences ? preferences->GetFontPickerDialog() : nullptr;
		if (std::filesystem::exists("autosave-mode.txt") && (!picker || !picker->GetWindow()->GetOpening()))
			picker = editor->GetFontPickerDialog();
		bool picker_open = picker && picker->GetWindow()->GetOpening();
		if (font_catalog_source && !picker_open)
			observed_picker = nullptr;
		if (picker_open && picker != observed_picker) {
			observed_picker = picker;
			CaptureKey(*picker->GetWindow());
		}
		output << R"(,"picker":{"open":)" << picker_open << R"(,"face":)" << Json(picker_open ? Narrow(picker->GetFaceEditor()->GetText()) : "") << R"(,"size":)" << Json(picker_open ? Narrow(picker->GetSizeEditor()->GetText()) : "");
		if (font_catalog_source) {
			output << R"(,"session_open":)" << (picker && picker->IsOpen())
				   << R"(,"information":)" << Json(picker_open ? Narrow(picker->GetInformationControl()->GetText()) : "")
				   << R"(,"status":)" << Json(picker_open ? Narrow(picker->GetStatusControl()->GetText()) : "")
				   << R"(,"family_count":)" << (picker_open ? picker->GetFamilyList()->GetItemProvider()->Count() : 0)
				   << R"(,"face_caret_begin":)" << (picker_open ? picker->GetFaceEditor()->GetCaretBegin().column : 0)
				   << R"(,"face_caret_end":)" << (picker_open ? picker->GetFaceEditor()->GetCaretEnd().column : 0)
				   << R"(,"bold":)" << (picker_open && picker->GetBoldControl()->GetSelected())
				   << R"(,"italic":)" << (picker_open && picker->GetItalicControl()->GetSelected())
				   << R"(,"underline":)" << (picker_open && picker->GetUnderlineControl()->GetSelected())
				   << R"(,"accept_enabled":)" << (picker_open && picker->GetButton(FontPickerAction::Accept)->GetEnabled())
				   << R"(,"size_up_enabled":)" << (picker_open && picker->GetSizeStepButton(true)->GetEnabled())
				   << R"(,"size_down_enabled":)" << (picker_open && picker->GetSizeStepButton(false)->GetEnabled())
				   << R"(,"face_focused":)" << (picker_open && picker->GetWindow()->GetGraphicsHost()->GetFocusedComposition() == picker->GetFaceEditor()->GetFocusableComposition())
				   << R"(,"family_popup_open":)" << (picker_open && picker->GetFamilyCombo()->GetSubMenuOpening());
			output << R"(,"family_labels":[)";
			if (picker_open) {
				auto& items = picker->GetFamilyList()->GetItems();
				for (vint index = 0; index < items.Count(); ++index) {
					if (index)
						output << ',';
					output << Json(Narrow(items.Get(index)->GetText()));
				}
			}
			output << ']';
		}
		output << '}';
		if (font_catalog_source) {
			auto catalog = font_family_catalog_cache::GetReadySnapshot();
			output << R"(,"font_catalog":{"ready":)" << static_cast<bool>(catalog)
				   << R"(,"generation":)" << font_family_catalog_cache::GetGeneration()
				   << R"(,"gate_waiting":)" << font_catalog_source->waiting.load()
				   << R"(,"build_count":)" << font_catalog_source->build_count.load()
				   << R"(,"completed":)" << font_catalog_source->completed.load()
				   << R"(,"has_arial":)" << (catalog && catalog->Resolve("Arial").family.has_value())
				   << R"(,"has_courier_new":)" << (catalog && catalog->Resolve("Courier New").family.has_value()) << '}';
		}

		auto *focused = owner.GetGraphicsHost()->GetFocusedComposition();
		output << R"(,"focus":{"host_id":)" << reinterpret_cast<std::uintptr_t>(focused) << R"(,"body":)" << editor->GetTextEditor()->GetFocused() << R"(,"grid":)" << grid->GetFocused()
			   << R"(,"parameter":)" << (parameter_spinners.contains("parameter") && parameter_spinners.at("parameter")->GetTextEditor()->GetFocused())
			   << R"(,"audio":)" << (focused == workspace->Audio().Waveform().GetComposition()) << R"(,"video":)" << (focused == workspace->Video().GetDisplayComposition()) << R"(,"host_body":)" << (focused == editor->GetTextEditor()->GetFocusableComposition()) << R"(,"host_grid":)" << (focused == grid->GetFocusableComposition())
			   << R"(,"body_navigation_keys":)" << body_navigation_keys << R"(,"grid_navigation_keys":)" << grid_navigation_keys << '}';

		auto const& video_state = workspace->Video().Snapshot();
		if (std::filesystem::exists("video-renderer-mode.txt")) {
			auto const surface = workspace->Video().DebugSurfaceSnapshot();
			output << R"(,"video_renderer":{"configured":)" << Json(OPT_GET("Video/Renderer/Backend")->GetString())
				   << R"(,"actual":)" << Json(surface.renderer_backend) << R"(,"failed":)" << surface.failed
				   << R"(,"width":)" << surface.width << R"(,"height":)" << surface.height
				   << R"(,"upload_revision":)" << surface.upload_revision << R"(,"drawn_revision":)" << surface.drawn_revision
				   << R"(,"frame":)" << surface.drawn_frame_number << R"(,"subtitle_provider":)" << Json(OPT_GET("Subtitle/Provider")->GetString()) << '}';
		}
		auto *dummy = workspace->Video().GetDummyDialog();
		auto *jump = workspace->Video().GetJumpDialog();
		bool dummy_open = dummy && dummy->GetWindow()->GetOpening();
		bool jump_open = jump && jump->GetWindow()->GetOpening();
		if (dummy_open && observed_dummy != dummy) {
			observed_dummy = dummy;
			CaptureKey(*dummy->GetWindow());
		}
		if (jump_open && observed_jump != jump) {
			observed_jump = jump;
			CaptureKey(*jump->GetWindow());
		}
		auto owner_bounds = owner.GetBoundsComposition()->GetGlobalBounds();
		auto native_client = owner.GetNativeWindow()->GetClientSize();
		output << R"(,"native_client_size":[)" << native_client.x.value << ',' << native_client.y.value << ']';
		auto logical_client = owner.GetClientSize();
		output << R"(,"logical_client_size":[)" << logical_client.x << ',' << logical_client.y << ']';
		output << R"(,"capture_size":[)" << owner_bounds.Width() << ',' << owner_bounds.Height() << R"(],"video":{"loaded":)" << video_state.loaded << R"(,"opening":)" << video_state.opening
			   << R"(,"requested":)" << video_state.requested_frame << R"(,"frame":)" << video_state.displayed_frame << R"(,"pending":)" << video_state.frame_pending << R"(,"drawn":)" << workspace->Video().IsCurrentFrameDrawn()
			   << R"(,"width":)" << video_state.width << R"(,"height":)" << video_state.height
			   << R"(,"source_generation":)" << video_state.source_generation << R"(,"frame_revision":)" << video_state.frame_revision
			   << R"(,"subtitles_ready":)" << video_state.subtitles_ready << R"(,"subtitles_pending":)" << video_state.subtitles_pending
			   << R"(,"subtitles_provider":)" << Json(video_state.subtitles_provider) << R"(,"subtitle_renderer_revision":)" << video_state.subtitle_renderer_revision
			   << R"(,"subtitles_error":)" << Json(video_state.subtitles_error)
			   << R"(,"last_open_status":)" << static_cast<int>(video_state.last_open.status) << R"(,"last_open_error":)" << Json(video_state.last_open.error) << R"(,"last_open_warning":)" << Json(video_state.last_open.warning)
			   << R"(,"provider":)" << Json(video_state.selected_provider) << R"(,"frames":)" << video_state.frame_count << R"(,"timecodes":)" << Json(video_state.timecodes_file.filename().string())
			   << R"(,"vfr":)" << video_state.summary.timecodes.IsVFR() << R"(,"phase":)" << static_cast<int>(workspace->Playback().Snapshot().phase)
			   << R"(,"dummy_open":)" << dummy_open << R"(,"jump_open":)" << jump_open
			   << R"(,"scene_available":)" << video_state.scenechange_available << R"(,"scene_pending":)" << video_state.scenechange_pending
			   << R"(,"scene_outcome":)" << static_cast<int>(video_state.scenechange_outcome) << R"(,"scene_error":)" << Json(video_state.scenechange_error)
			   << R"(,"keyframe_revision":)" << video_state.keyframe_revision << R"(,"keyframes_path":)" << Json(agi::fs::PathToString(video_state.keyframes_file));
		if (std::filesystem::exists("advanced-provider-mode.txt") || std::filesystem::exists("video-slider-keyframes-mode.txt")) {
			Require(video_state.summary.keyframes.size() <= 256, "Representative generated keyframe inventory must remain bounded");
			output << R"(,"keyframes":[)";
			bool first_keyframe = true;
			for (auto frame : video_state.summary.keyframes) {
				if (!first_keyframe)
					output << ',';
				first_keyframe = false;
				output << frame;
			}
			output << ']';
		}
		output << '}';

		if (std::filesystem::exists("video-slider-keyframes-mode.txt")) {
			auto const& painted = workspace->Video().DebugSliderKeyframesSnapshot();
			auto rect = [&output](Rect const& bounds) { output << R"({"x1":)" << bounds.x1 << R"(,"y1":)" << bounds.y1 << R"(,"x2":)" << bounds.x2 << R"(,"y2":)" << bounds.y2 << '}'; };
			output << R"(,"video_slider":{"revision":)" << painted.content_revision << R"(,"drawn":)" << painted.drawn_revision
				   << R"(,"paints":)" << painted.paint_count << R"(,"visible":)" << painted.visible
				   << R"(,"source_generation":)" << painted.source_generation << R"(,"keyframe_revision":)" << painted.keyframe_revision
				   << R"(,"frames":)" << painted.frame_count << R"(,"painted_position":)" << painted.painted_position << R"(,"handle_ratio":)" << painted.handle_ratio << R"(,"bounds":)";
			rect(painted.bounds);
			output << R"(,"handle":)";
			rect(painted.handle);
			output << R"(,"scale_x":)" << painted.scale_x << R"(,"scale_y":)" << painted.scale_y
				   << R"(,"pixel_top":)" << painted.pixel_top << R"(,"pixel_bottom":)" << painted.pixel_bottom << R"(,"pixels":[)";
			for (std::size_t i = 0; i < painted.marker_pixels.size(); ++i) {
				if (i)
					output << ',';
				output << painted.marker_pixels[i];
			}
			auto *slider = workspace->Video().GetSeekBar();
			output << R"(],"position":)" << slider->GetPosition() << R"(,"maximum":)" << slider->GetMaxPosition()
				   << R"(,"control_visible":)" << slider->GetBoundsComposition()->GetEventuallyVisible()
				   << R"(,"control_enabled":)" << slider->GetEnabled()
				   << R"(,"focused":)" << (owner.GetGraphicsHost()->GetFocusedComposition() == slider->GetFocusableComposition())
				   << R"(,"accepted_frames":)" << workspace->Video().DebugAcceptedFrameCount() << '}';
		}

		if (std::filesystem::exists("external-changes-mode.txt")) {
			auto const& audio_state = workspace->Audio().Snapshot();
			output << R"(,"external_media":{"audio_loaded":)" << audio_state.loaded << R"(,"audio_opening":)" << audio_state.opening
				   << R"(,"audio_generation":)" << audio_state.source_generation << R"(,"audio_provider":)" << Json(audio_state.selected_provider)
				   << R"(,"audio_path":)" << Json(agi::fs::PathToString(audio_state.path)) << R"(,"audio_samples":)" << audio_state.total_samples
				   << R"(,"video_generation":)" << video_state.source_generation << R"(,"video_path":)" << Json(agi::fs::PathToString(video_state.path))
				   << R"(,"timecodes_path":)" << Json(agi::fs::PathToString(video_state.timecodes_file))
				   << R"(,"keyframes_path":)" << Json(agi::fs::PathToString(video_state.keyframes_file)) << '}';
		}
		output << R"(,"dummy_fields":{)";
		if (dummy_open) {
			output << R"("accept_enabled":)" << dummy->GetControl("accept")->GetEnabled();
			for (auto name : {"width", "height", "fps", "frames"})
				output << ',' << Json(name) << ':' << Json(Narrow(dummy->GetControl(name)->GetText()));
		}
		output << R"(},"jump_field":)" << Json(jump_open ? Narrow(jump->GetFrameInput()->GetText()) : "");
		output << R"(,"jump_time":)" << Json(jump_open ? Narrow(jump->GetTimeInput()->GetText()) : "");
		output << R"(,"time_fields":{"start":)" << Json(Narrow(editor->GetStartEditor()->GetText()))
			   << R"(,"end":)" << Json(Narrow(editor->GetEndEditor()->GetText()))
			   << R"(,"duration":)" << Json(Narrow(editor->GetDurationEditor()->GetText())) << '}';
		output << R"(,"time_mode":)" << static_cast<int>(editor->GetTimeDisplayMode());
		output << R"(,"parameters":{)";
		bool parameter_comma = false;
		for (auto const& [name, spinner] : parameter_spinners) {
			if (parameter_comma)
				output << ',';
			parameter_comma = true;
			output << Json(name) << R"(:{"text":)" << Json(Narrow(spinner->GetText())) << R"(,"valid":)" << spinner->GetValid()
				   << R"(,"configuration_valid":)" << spinner->ConfigurationValid() << R"(,"places":)" << spinner->GetDecimalPlaces()
				   << R"(,"minimum":)" << spinner->GetMinimum() << R"(,"maximum":)" << spinner->GetMaximum()
				   << R"(,"up":)" << spinner->GetIncreaseButton()->GetEnabled() << R"(,"down":)" << spinner->GetDecreaseButton()->GetEnabled()
				   << R"(,"key_ups":)" << parameter_key_ups[name] << R"(,"default":)" << spinner->GetDefaultValue() << R"(,"step":)" << spinner->GetStepValue()
				   << R"(,"empty_default":)";
			auto empty = spinner->GetEmptyDefaultValue();
			if (empty)
				output << empty.Value();
			else
				output << "null";
			output << '}';
		}
		if (std::filesystem::exists("hotkey-foreign-context.txt")) {
			std::filesystem::remove("hotkey-foreign-context.txt");
			auto map = hotkeys->GetHotkeyMap();
			map.emplace("foreign/preserved", agi::hotkey::Combo("Later foreign context", "foreign/preserved", "Ctrl-F24"));
			hotkeys->SetHotkeyMap(std::move(map));
		}
		output << R"(},"capture_native":{"owner_attached":)" << static_cast<bool>(owner_capture_native) << R"(,"preferences_attached":)" << static_cast<bool>(preferences_capture_native)
			   << R"(,"key_ups":)" << capture_native_key_ups << R"(,"triggers":)" << capture_native_triggers << R"(,"title":)" << Json(capture_title)
			   << R"(,"source":"direct2d-final-composition","width":)" << capture_width << R"(,"height":)" << capture_height
			   << R"(,"dpi":[)" << capture_dpi_x << ',' << capture_dpi_y << ']';
		output << R"(},"preferences_entry":{"toolbar_before":)" << preferences_toolbar_before << R"(,"toolbar_clicked":)" << preferences_toolbar_clicked
			   << R"(,"toolbar_enabled":)" << preferences_toolbar->GetEnabled() << R"(,"toolbar_visually_enabled":)" << preferences_toolbar->GetVisuallyEnabled()
			   << R"(,"fixture_before":)" << preferences_open_before << R"(,"fixture_clicked":)" << preferences_open_clicked;
		output << R"(},"owner_key_sequence":)" << owner_keys.sequence << R"(,"owner_last_chord":)" << Json(owner_keys.chord) << R"(,"fixture_pid":)" << GetCurrentProcessId() << R"(,"hotkey_map":[)";
		bool hotkey_comma = false;
		for (auto const& [command, combo] : hotkeys->GetHotkeyMap()) {
			if (hotkey_comma)
				output << ',';
			hotkey_comma = true;
			output << '[' << Json(combo.Context()) << ',' << Json(combo.CmdName()) << ',' << Json(combo.Str()) << ']';
		}
		auto const& audio = workspace->Audio().Snapshot();
		auto const& wave = workspace->Audio().Waveform().Snapshot();

		output << ']';
		if (std::filesystem::exists("audio-backend-mode.txt")) {
			auto const& content = workspace->Audio().ContentData();
			auto const& waveform = workspace->Audio().WaveformData();
			output << R"(,"audio_backend":{"configured_skia":)" << options.audio_skia_enabled
				   << R"(,"actual":)" << Json(workspace->Audio().UsesSkiaAudio() ? "Skia" : "Direct2D")
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
				   << R"(,"skia_available":true)"
				   << R"(,"renderer_error":)" << Json(workspace->Audio().SkiaView() ? workspace->Audio().SkiaView()->DebugSnapshot().error : "")
#else
				   << R"(,"skia_available":false)"
				   << R"(,"renderer_error":"")"
#endif
				   << R"(,"content_request":)" << content.request_id << R"(,"content_source":)" << content.source_generation
				   << R"(,"content_tiles":)" << content.tiles.size() << R"(,"content_pending":)" << content.pending << R"(,"content_error":)" << Json(content.error)
				   << R"(,"waveform_request":)" << waveform.request_id << R"(,"waveform_source":)" << waveform.source_generation
				   << R"(,"waveform_pending":)" << waveform.pending << R"(,"waveform_error":)" << Json(waveform.error)
				   << R"(,"waveform_columns":)" << wave.ready_columns << R"(,"waveform_draws":)" << wave.draw_count << '}';
		}
		output << R"(,"audio_display":{"lock":)" << OPT_GET("Audio/Lock Scroll on Cursor")->GetBool()
			   << R"(,"thickness":)" << OPT_GET("Audio/Line Boundaries Thickness")->GetInt()
			   << R"(,"mode":)" << OPT_GET("Audio/Inactive Lines Display Mode")->GetInt()
			   << R"(,"comments":)" << OPT_GET("Audio/Display/Draw/Inactive Comments")->GetBool()
			   << R"(,"cursor_time":)" << OPT_GET("Audio/Display/Draw/Cursor Time")->GetBool()
			   << R"(,"start":)" << wave.viewport_start_ms << R"(,"end":)" << wave.viewport_end_ms
			   << R"(,"zoom":)" << wave.zoom_level << R"(,"width":)" << wave.width << R"(,"height":)" << wave.height
			   << R"(,"native_viewport":{"sequence":)" << audio_viewport_key_sequence << R"(,"chord":)" << Json(audio_viewport_key_chord)
			   << R"(,"after_keydown_start":)" << audio_viewport_before_start << R"(,"after_keydown_end":)" << audio_viewport_before_end
			   << R"(,"after_start":)" << audio_viewport_after_start << R"(,"after_end":)" << audio_viewport_after_end
			   << R"(,"current":)" << audio_viewport_key_current << R"(,"id":)" << audio_viewport_key_playback_id
			   << R"(},"contexts":[)";
		for (std::size_t i = 0; i < wave.context_ranges.size(); ++i) {
			if (i)
				output << ',';
			auto const& context = wave.context_ranges[i];
			output << '[' << context.range.first << ',' << context.range.second << ',' << context.selected << ']';
		}
		output << R"(],"range":)";
		if (wave.range)
			output << '[' << wave.range->first << ',' << wave.range->second << ']';
		else
			output << "null";
		output << R"(,"native_text":{"draw_count":)" << wave.draw_count << R"(,"face":)" << Json(wave.overlay_font_face)
			   << R"(,"size":)" << wave.overlay_font_size << R"(,"scale_y":)" << wave.overlay_scale_y
			   << R"(,"cursor_drawn":)" << wave.cursor_time_drawn << R"(,"cursor":[)";
		for (std::size_t i = 0; i < wave.cursor_label_bounds.size(); ++i) {
			if (i)
				output << ',';
			output << wave.cursor_label_bounds[i];
		}
		output << R"(],"ruler":[)";
		for (std::size_t i = 0; i < wave.ruler_label_bounds.size(); ++i) {
			if (i)
				output << ',';
			output << wave.ruler_label_bounds[i];
		}
		output << R"(]},"native_seconds":{"draw_count":)" << wave.draw_count << R"(,"enabled":)" << wave.seconds_enabled
			   << R"(,"color":)" << wave.seconds_color << R"(,"scale_x":)" << wave.seconds_scale_x
			   << R"(,"body_top":)" << wave.seconds_body_top << R"(,"body_bottom":)" << wave.seconds_body_bottom << R"(,"x":[)";
		for (std::size_t i = 0; i < wave.seconds_markers.size(); ++i) {
			if (i)
				output << ',';
			output << wave.seconds_markers[i];
		}
		output << R"(]},"seconds_geometry":{"native_dense_reachable":false,"native_dense_constraint":"SetViewport caps span at logical width times 1000 ms","dense":[)";
		auto const dense_seconds = BuildAudioSecondsColumns(123, 2000123, 37);
		for (std::size_t i = 0; i < dense_seconds.size(); ++i) {
			if (i)
				output << ',';
			output << dense_seconds[i];
		}
		output << R"(]},"frame":)";
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
		auto *skia_view = workspace->Audio().SkiaView();
		auto skia_snapshot = skia_view ? skia_view->DebugSnapshot() : AudioSkiaViewSnapshot{};
		auto frame = skia_snapshot.frame;
		if (frame) {
			if (std::filesystem::exists("audio-parameters-mode.txt")) {
				auto const& content = workspace->Audio().ContentData();
				std::uint64_t digest = 1469598103934665603ULL;
				std::size_t bytes = 0;
				bool current = true;
				for (auto const& tile : content.tiles) {
					current = current && tile->key.tile.generation == content.viewport.generation;
					for (auto byte : tile->primary) {
						digest = (digest ^ byte) * 1099511628211ULL;
						++bytes;
					}
				}
				output << R"({"request":)" << skia_snapshot.request_id << R"(,"source":)" << skia_snapshot.source_generation
					   << R"(,"renderer":)" << skia_snapshot.renderer_generation << R"(,"static_revision":)" << frame->static_revision << R"(,"frame_analysis":)" << frame->generation.analysis << R"(,"frame_provider":)" << frame->generation.provider << R"(,"content_request":)" << content.request_id
					   << R"(,"content_source":)" << content.source_generation << R"(,"analysis":)" << content.viewport.generation.analysis
					   << R"(,"provider":)" << content.viewport.generation.provider << R"(,"bins":)" << content.viewport.spectrum_bin_count
					   << R"(,"payload_bytes":)" << bytes << R"(,"payload_digest":)" << Json(std::to_string(digest))
					   << R"(,"payload_current":)" << current << R"(,"draw_average":)" << frame->draw_waveform_average << R"(,"keyframes":[)";
				for (std::size_t i = 0; i < wave.keyframes.size(); ++i) {
					if (i)
						output << ',';
					output << wave.keyframes[i];
				}
				std::uint64_t bands_digest = 1469598103934665603ULL;
				if (frame->spectrum_band_plan)
					for (auto const& band : frame->spectrum_band_plan->bands) {
						bands_digest = (bands_digest ^ band.first) * 1099511628211ULL;
						bands_digest = (bands_digest ^ band.last) * 1099511628211ULL;
						bands_digest = (bands_digest ^ static_cast<std::uint64_t>(band.fraction * 1000000.f)) * 1099511628211ULL;
					}
				auto const keyframe_color = OPT_GET("Colour/Audio Display/Keyframe")->GetColor();
				auto const keyframe_argb = (static_cast<std::uint32_t>(255 - keyframe_color.a) << 24) | (static_cast<std::uint32_t>(keyframe_color.r) << 16) | (static_cast<std::uint32_t>(keyframe_color.g) << 8) | keyframe_color.b;
				auto const rendered_keyframes = std::count_if(frame->markers.begin(), frame->markers.end(), [keyframe_argb](auto const& marker) { return marker.color == keyframe_argb; });
				output << R"(],"rendered_keyframes":)" << rendered_keyframes << R"(,"bands_digest":)" << Json(std::to_string(bands_digest)) << R"(,"cache_bytes":)" << (skia_snapshot.presenter ? skia_snapshot.presenter->content_cache_bytes : 0)
					   << R"(,"cache_budget":)" << (skia_snapshot.presenter ? skia_snapshot.presenter->content_cache_budget_bytes : 0) << ',';
			}
			output << (std::filesystem::exists("audio-parameters-mode.txt") ? R"("kind":)" : R"({"kind":)") << static_cast<int>(frame->kind) << R"(,"width":)" << frame->width
				   << R"(,"height":)" << frame->height << R"(,"x":)" << frame->x << R"(,"y":)" << frame->y
				   << R"(,"surface_width":)" << skia_snapshot.surface.width << R"(,"surface_height":)" << skia_snapshot.surface.height
				   << R"(,"drawn":)" << skia_snapshot.surface.drawn_revision << R"(,"revision":)" << skia_snapshot.surface.content_revision
				   << R"(,"pending":)" << skia_snapshot.pending << R"(,"tiles":)" << frame->tiles.size()
				   << R"(,"scale":)" << frame->content_scale << R"(,"text_face":)" << Json(frame->text_style.face) << R"(,"text_size":)" << frame->text_style.size
				   << R"(,"timeline_height":)" << (frame->timeline ? frame->timeline->height : 0) << R"(,"markers":[)";
			for (std::size_t i = 0; i < frame->markers.size(); ++i) {
				if (i)
					output << ',';
				auto const& marker = frame->markers[i];
				output << R"({"x":)" << marker.x << R"(,"width":)" << marker.width << R"(,"color":)" << marker.color << R"(,"dotted":)" << (marker.line_style == aegisub::skia::audio::MarkerLineStyle::Dotted) << '}';
			}
			output << R"(],"styles":[)";
			for (std::size_t i = 0; i < frame->styles.size(); ++i) {
				if (i)
					output << ',';
				auto const& style = frame->styles[i];
				output << R"({"x":)" << style.x << R"(,"width":)" << style.width << R"(,"background":)" << style.background_color << '}';
			}
			output << R"(],"cursor":)";
			if (frame->cursor)
				output << R"({"x":)" << frame->cursor->x << R"(,"time":)" << frame->cursor->position_ms
					   << R"(,"label":)" << Json(frame->cursor->label) << R"(,"playback":)" << frame->cursor->playback << '}';
			else
				output << "null";
			output << '}';
		}
		else
#endif
			output << "null";
		output << '}';
		if (std::filesystem::exists("audio-playback-mode.txt")) {
			std::ofstream log("audio-playback-observations.jsonl", std::ios::app);
			log << std::boolalpha << R"({"sequence":)" << sequence << R"(,"id":)" << audio.playback_id
				<< R"(,"starting":)" << audio.starting << R"(,"playing":)" << audio.playing << R"(,"completed":)" << audio.completed
				<< R"(,"viewport_start":)" << wave.viewport_start_ms << R"(,"viewport_end":)" << wave.viewport_end_ms
				<< R"(,"current":)" << audio.current_sample << R"(,"first":)" << audio.range_start_sample << R"(,"end":)" << audio.range_end_sample << "}\n";
		}
		output << R"(,"advanced_media_runtime":{"audio_preferred":)" << Json(audio.last_open.provider_report.preferred_provider)
			   << R"(,"audio_selected":)" << Json(audio.last_open.provider_report.selected_provider)
			   << R"(,"audio_decoder":)" << Json(audio.last_open.decoder_name)
			   << R"(,"video_preferred":)" << Json(video_state.last_open.provider_report.preferred_provider)
			   << R"(,"video_selected":)" << Json(video_state.last_open.provider_report.selected_provider)
			   << R"(,"video_decoder":)" << Json(video_state.decoder_name)
			   << R"(,"audio_generation":)" << audio.source_generation << R"(,"video_generation":)" << video_state.source_generation << '}';
		if (std::filesystem::exists("advanced-provider-mode.txt")) {
			std::scoped_lock lock(provider_observation_mutex);
			output << R"(,"provider_observation":{"provider":)" << Json(provider_observation.provider_name)
				   << R"(,"storage_kind":)" << Json(provider_observation.storage_kind)
				   << R"(,"storage_bytes":)" << provider_observation.storage_bytes
				   << R"(,"logical_bytes":)" << provider_observation.logical_bytes
				   << R"(,"decoded_bytes":)" << provider_observation.decoded_bytes
				   << R"(,"rate":)" << provider_observation.sample_rate
				   << R"(,"channels":)" << provider_observation.channels
				   << R"(,"bytes_per_sample":)" << provider_observation.bytes_per_sample
				   << R"(,"float_samples":)" << provider_observation.float_samples
				   << R"(,"samples":)" << provider_observation_samples
				   << R"(,"video_cache_bytes":)" << video_observation.cache_total_bytes << R"(,"video_cache_native_bytes":)" << video_observation.cache_native_bytes
				   << R"(,"video_cache_bgra_frames":)" << video_observation.cache_bgra_frames << R"(,"video_cache_native_frames":)" << video_observation.cache_native_frames
				   << R"(,"ffms_index":)" << ffms_observation << '}';
		}

		auto *resolution_choice = workspace->GetVideoPropertyChoiceDialog();
		bool const resolution_choice_open = resolution_choice && resolution_choice->IsOpen();
		output << R"(,"resolution_choice":{"open":)" << resolution_choice_open;
		if (resolution_choice_open) {
			auto *list = resolution_choice->GetChoices();
			output << R"(,"title":)" << Json(Narrow(resolution_choice->GetWindow()->GetText()))
				   << R"(,"selected":)" << list->GetSelectedItemIndex() << R"(,"accept_enabled":)" << resolution_choice->GetAcceptButton()->GetEnabled() << R"(,"items":[)";
			for (vint index = 0; index < list->GetItems().Count(); ++index) {
				if (index)
					output << ',';
				output << Json(Narrow(list->GetItems()[index]->GetText()));
			}
			output << ']';
		}
		output << '}';
		auto *audio_choice = workspace->Audio().GetChoiceDialog();
		bool const audio_choice_open = audio_choice && audio_choice->IsOpen();
		output << R"(,"audio_choice":{"open":)" << audio_choice_open;
		if (audio_choice_open) {
			auto *list = audio_choice->GetChoices();
			output << R"(,"title":)" << Json(Narrow(audio_choice->GetWindow()->GetText()))
				   << R"(,"selected":)" << list->GetSelectedItemIndex() << R"(,"accept_enabled":)" << audio_choice->GetAcceptButton()->GetEnabled()
				   << R"(,"items":[)";
			for (vint index = 0; index < list->GetItems().Count(); ++index) {
				if (index)
					output << ',';
				output << Json(Narrow(list->GetItems()[index]->GetText()));
			}
			output << ']';
		}
		output << '}';
		output << R"(,"resolution_gate":{"entered":)" << resolution_gate_entered.load() << R"(,"released":)" << resolution_gate_released.load()
			   << R"(,"factory_calls":)" << resolution_factory_calls.load() << R"(,"factory_exists":)" << resolution_factory_exists.load() << R"(,"factory_ready":)" << resolution_factory_ready.load() << '}';
		output << R"(,"audio_factory":{"source_creations":)" << audio_source_creations.load() << R"(,"player_creations":)" << audio_player_creations.load() << '}';
		output << R"(,"audio_playback":{"loaded":)" << audio.loaded << R"(,"opening":)" << audio.opening
			   << R"(,"starting":)" << audio.starting << R"(,"playing":)" << audio.playing << R"(,"stopping":)" << audio.stopping
			   << R"(,"completed":)" << audio.completed << R"(,"id":)" << audio.playback_id << R"(,"current":)" << audio.current_sample
			   << R"(,"first":)" << audio.range_start_sample << R"(,"end":)" << audio.range_end_sample
			   << R"(,"rate":)" << audio.sample_rate << R"(,"samples":)" << audio.total_samples << R"(,"decoded_samples":)" << audio.decoded_samples << R"(,"storage_kind":)" << Json(audio.storage_kind)
			   << R"(,"provider":)" << Json(audio.selected_provider) << R"(,"error":)" << Json(audio.error)
			   << R"(},"audio_opening_guard":)" << audio_opening_guard << R"(,"video_opening_guard":)" << video_opening_guard << R"(,"audio_unloaded_guard":)" << audio_unloaded_guard
			   << R"(,"hotkey_audio":{"loaded":)" << audio.loaded << R"(,"opening":)" << audio.opening << R"(,"start":)" << wave.viewport_start_ms << R"(,"end":)" << wave.viewport_end_ms << R"(,"zoom":)" << wave.zoom_level << R"(},"hotkey_ui":{)";
		if (open) {
			output << R"("search":)" << Json(Narrow(preferences->GetControl("hotkeySearch")->GetText()))
				   << R"(,"capture":)" << Json(Narrow(preferences->GetControl("hotkeyCapture")->GetText()))
				   << R"(,"command":)" << Json(Narrow(preferences->GetControl("hotkeyCommand")->GetText()))
				   << R"(,"capture_enabled":)" << preferences->GetControl("hotkeyCapture")->GetEnabled()
				   << R"(,"new_enabled":)" << preferences->GetControl("hotkeyNew")->GetEnabled()
				   << R"(,"edit_enabled":)" << preferences->GetControl("hotkeyEdit")->GetEnabled()
				   << R"(,"delete_enabled":)" << preferences->GetControl("hotkeyDelete")->GetEnabled() << R"(,"rows":[)";
			auto *list = static_cast<GuiListView *>(preferences->GetControl("hotkeyList"));
			for (vint i = 0; i < list->GetItems().Count(); ++i) {
				if (i)
					output << ',';
				auto item = list->GetItems()[i];
				output << '[' << Json(Narrow(item->GetText()));
				for (auto const& text : item->GetSubItems())
					output << ',' << Json(Narrow(text));
				output << ']';
			}
			output << R"(],"selected_index":)" << (list->GetSelectedItems().Count() == 1 ? list->GetSelectedItems()[0] : -1);
			PayloadInsets(output, {"hotkeyNew", "hotkeyEdit", "hotkeyDelete", "hotkeyList"});
		}
		output << R"(},"fields":{)";
		if (open) {
			auto *layout = dynamic_cast<generated::PreferencesWindow *>(preferences->GetWindow());
			Require(layout, "Preferences must expose its actual generated window state");
			output << R"("valid":)" << layout->GetValid() << R"(,"changed":)" << layout->GetChanged() << ',';

			for (auto const& [name, id] : std::array<std::pair<char const *, char const *>, 3>{{{"character_limit", "characterLimit"}, {"cps_warning_threshold", "cpsWarningThreshold"}, {"cps_error_threshold", "cpsErrorThreshold"}}}) {
				auto *control = preferences->GetControl(id);
				generated::NumericSpinner *numeric = nullptr;
				for (auto *parent = control; parent && !numeric; parent = parent->GetParent())
					numeric = dynamic_cast<generated::NumericSpinner *>(parent);
				Require(numeric && numeric->GetTextEditor() == control, "Character counter must resolve its actual native spinner editor");
				output << Json(name) << R"(:{"text":)" << Json(Narrow(numeric->GetText())) << R"(,"valid":)" << numeric->GetValid()
					   << R"(,"minimum":)" << numeric->GetMinimum() << R"(,"maximum":)" << numeric->GetMaximum() << R"(,"step":)" << numeric->GetStepValue()
					   << R"(,"up":)" << numeric->GetIncreaseButton()->GetEnabled() << R"(,"down":)" << numeric->GetDecreaseButton()->GetEnabled() << "},";
			}
			output << R"("show_decimal_cps":)" << dynamic_cast<GuiSelectableButton *>(preferences->GetControl("showDecimalCps"))->GetSelected() << ',';
			auto *audio_skia = dynamic_cast<GuiSelectableButton *>(preferences->GetControl("audioSkiaEnabled"));
			Require(audio_skia && audio_skia->GetRelatedControlHost() == preferences->GetWindow(), "Audio Skia preference must resolve its hosted native checkbox");
			output << R"("audio_skia":{"selected":)" << audio_skia->GetSelected() << R"(,"enabled":)" << audio_skia->GetEnabled() << R"(},)";
			if (std::filesystem::exists("video-renderer-mode.txt")) {
				auto *renderer = dynamic_cast<GuiComboBoxListControl *>(preferences->GetControl("videoRenderer"));
				Require(renderer && renderer->GetRelatedControlHost() == preferences->GetWindow(), "Renderer must expose its hosted native combo box");
				auto *items = dynamic_cast<GuiTextList *>(renderer->GetContainedListControl());
				Require(items, "Renderer choices must use the actual native text list");
				output << R"("video_renderer":{"index":)" << renderer->GetSelectedIndex() << R"(,"text":)" << Json(Narrow(renderer->GetText()))
					   << R"(,"enabled":)" << renderer->GetEnabled() << R"(,"subtitle_enabled":)" << preferences->GetControl("subtitleProvider")->GetEnabled() << R"(,"items":[)";
				for (vint i = 0; i < items->GetItems().Count(); ++i) {
					if (i)
						output << ',';
					output << Json(Narrow(items->GetItems()[i]->GetText()));
				}
				output << "]},";
			}
			{
				auto *provider = dynamic_cast<GuiComboBoxListControl *>(preferences->GetControl("subtitleProvider"));
				Require(provider && provider->GetRelatedControlHost() == preferences->GetWindow(), "Subtitle provider must expose its hosted native combo box");
				auto *items = dynamic_cast<GuiTextList *>(provider->GetContainedListControl());
				Require(items, "Subtitle provider choices must use the actual native text list");
				output << R"("subtitle_provider":{"index":)" << provider->GetSelectedIndex() << R"(,"text":)" << Json(Narrow(provider->GetText()))
					   << R"(,"enabled":)" << provider->GetEnabled() << R"(,"items":[)";
				for (vint i = 0; i < items->GetItems().Count(); ++i) {
					if (i)
						output << ',';
					output << Json(Narrow(items->GetItems()[i]->GetText()));
				}
				output << "]},";
			}
			output << R"("translation_skip_whitespace":)" << dynamic_cast<GuiSelectableButton *>(preferences->GetControl("translationSkipWhitespace"))->GetSelected() << ',';
			output << R"("advanced_provider_choices":{)";
			bool first_choice = true;
			for (auto name : {"audioCacheType", "ffmsAudioErrorHandling", "ffmsLogLevel", "sceneChangeBackend"}) {
				if (!first_choice)
					output << ',';
				first_choice = false;
				auto *choice = dynamic_cast<GuiComboBoxListControl *>(preferences->GetControl(name));
				Require(choice, "Actual provider parameter ComboBox unavailable");
				auto *items = dynamic_cast<GuiTextList *>(choice->GetContainedListControl());
				Require(items, "Actual provider parameter choice list unavailable");
				output << Json(name) << R"(:{"index":)" << choice->GetSelectedIndex() << R"(,"text":)" << Json(Narrow(choice->GetText())) << R"(,"items":[)";
				for (vint i = 0; i < items->GetItems().Count(); ++i) {
					if (i)
						output << ',';
					output << Json(Narrow(items->GetItems()[i]->GetText()));
				}
				output << "]}";
			}
			output << "},";
			output << R"("advanced_media_choices":{)";
			bool first_provider = true;
			for (auto const& [name, choices] : std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>>{
					 {"audioProvider", GetAudioProviderChoices()},
					 {"audioPlayer", [] { std::vector<std::pair<std::string, std::string>> result; for (auto const& name : AudioPlayerFactory::GetClasses()) result.emplace_back(name, name); return result; }()},
					 {"videoProvider", VideoProviderFactory::GetChoices()}}) {
				if (!first_provider)
					output << ',';
				first_provider = false;
				auto *choice = dynamic_cast<GuiComboBoxListControl *>(preferences->GetControl(name));
				Require(choice, "Actual provider ComboBox unavailable");
				auto *items = dynamic_cast<GuiTextList *>(choice->GetContainedListControl());
				Require(items && static_cast<std::size_t>(items->GetItems().Count()) == choices.size(), "Provider control must expose exactly the real factory choices");
				output << Json(name) << R"(:{"index":)" << choice->GetSelectedIndex() << R"(,"text":)" << Json(Narrow(choice->GetText())) << R"(,"items":[)";
				for (std::size_t i = 0; i < choices.size(); ++i) {
					if (i)
						output << ',';
					output << R"({"id":)" << Json(choices[i].second) << R"(,"display":)" << Json(Narrow(items->GetItems()[static_cast<vint>(i)]->GetText())) << '}';
					Require(Narrow(items->GetItems()[static_cast<vint>(i)]->GetText()) == choices[i].first, "Provider choice caption differs from real factory");
				}
				output << "]}";
			}
			output << "},";
			output << R"("default_catalog_choices":[)";
			for (int i = 7; i < 12; ++i) {
				if (i != 7)
					output << ',';
				auto *choice = dynamic_cast<GuiComboBoxListControl *>(preferences->GetControl(PreviewName(i)));
				Require(choice, "Actual default style catalog ComboBox unavailable");
				auto *items = dynamic_cast<GuiTextList *>(choice->GetContainedListControl());
				Require(items, "Actual default style catalog TextList unavailable");
				output << R"({"index":)" << choice->GetSelectedIndex() << R"(,"value":)" << Json(Narrow(choice->GetText())) << R"(,"items":[)";
				for (vint j = 0; j < items->GetItems().Count(); ++j) {
					if (j)
						output << ',';
					output << Json(Narrow(items->GetItems()[j]->GetText()));
				}
				output << "]}";
			}
			output << "],";
			auto *linked_choice = dynamic_cast<GuiComboBoxListControl *>(preferences->GetControl("linkedFilePolicy"));
			Require(linked_choice, "Actual linked-file policy ComboBox unavailable");
			auto *linked_items = dynamic_cast<GuiTextList *>(linked_choice->GetContainedListControl());
			Require(linked_items, "Actual linked-file policy item list unavailable");
			output << R"("linked_policy_text":)" << Json(Narrow(linked_choice->GetText())) << R"(,"linked_policy_items":[)";
			for (vint index = 0; index < linked_items->GetItems().Count(); ++index) {
				if (index)
					output << ',';
				output << Json(Narrow(linked_items->GetItems()[index]->GetText()));
			}
			output << "],";
			auto *cache = dynamic_cast<generated::NumericSpinner *>(preferences->GetControl("spectrumCacheMemorySpinner"));
			Require(cache, "Actual spectrum cache NumericSpinner unavailable");
			{
				auto *numeric = dynamic_cast<generated::NumericSpinner *>(preferences->GetControl("editorPreferredHeightSpinner"));
				Require(numeric, "Editor height must expose its actual native NumericSpinner");
				output << R"("editor_height":{"text":)" << Json(Narrow(numeric->GetText())) << R"(,"valid":)" << numeric->GetValid()
					   << R"(,"minimum":)" << numeric->GetMinimum() << R"(,"maximum":)" << numeric->GetMaximum()
					   << R"(,"step":)" << numeric->GetStepValue() << R"(,"default":)" << numeric->GetDefaultValue()
					   << R"(,"up":)" << numeric->GetIncreaseButton()->GetEnabled() << R"(,"down":)" << numeric->GetDecreaseButton()->GetEnabled() << "},";
			}
			{
				auto *control = preferences->GetControl("marginSpinStep");
				generated::NumericSpinner *numeric = nullptr;
				for (auto *parent = control; parent && !numeric; parent = parent->GetParent())
					numeric = dynamic_cast<generated::NumericSpinner *>(parent);
				Require(numeric && numeric->GetTextEditor() == control, "Margin step must resolve its actual native spinner editor");
				output << R"("margin_spin":{"text":)" << Json(Narrow(numeric->GetText())) << R"(,"valid":)" << numeric->GetValid()
					   << R"(,"minimum":)" << numeric->GetMinimum() << R"(,"maximum":)" << numeric->GetMaximum()
					   << R"(,"up":)" << numeric->GetIncreaseButton()->GetEnabled() << R"(,"down":)" << numeric->GetDecreaseButton()->GetEnabled()
					   << R"(,"step":)" << numeric->GetStepValue() << "},";
			}
			{
				auto *numeric = dynamic_cast<generated::NumericSpinner *>(preferences->GetControl("fastJumpStepSpinner"));
				Require(numeric, "Fast jump must use its actual native NumericSpinner");
				output << R"("fast_jump_step":{"text":)" << Json(Narrow(numeric->GetText())) << R"(,"valid":)" << numeric->GetValid()
					   << R"(,"minimum":)" << numeric->GetMinimum() << R"(,"maximum":)" << numeric->GetMaximum()
					   << R"(,"step":)" << numeric->GetStepValue() << R"(,"default":)" << numeric->GetDefaultValue()
					   << R"(,"up":)" << numeric->GetIncreaseButton()->GetEnabled() << R"(,"down":)" << numeric->GetDecreaseButton()->GetEnabled() << "},";
			}
			{
				auto *numeric = dynamic_cast<generated::NumericSpinner *>(preferences->GetControl("previewValue065"));
				Require(numeric && numeric->GetRelatedControlHost() == preferences->GetWindow(), "Coordinate font must expose the actual hosted NumericSpinner");
				output << R"("visual_coordinate_font_size":{"text":)" << Json(Narrow(numeric->GetText())) << R"(,"valid":)" << numeric->GetValid()
					   << R"(,"enabled":)" << numeric->GetEnabled() << R"(,"minimum":)" << numeric->GetMinimum() << R"(,"maximum":)" << numeric->GetMaximum()
					   << R"(,"step":)" << numeric->GetStepValue() << R"(,"places":)" << numeric->GetDecimalPlaces() << R"(,"default":)" << numeric->GetDefaultValue()
					   << R"(,"up":)" << numeric->GetIncreaseButton()->GetEnabled() << R"(,"down":)" << numeric->GetDecreaseButton()->GetEnabled() << "},";
			}
			output << R"("visual_nudge":[)";
			bool nudge_comma = false;
			for (auto const *name : {"previewValue070", "previewValue071", "previewValue072", "previewValue073", "previewValue074", "previewValue075", "visualShearStepSpinner", "visualShearLargeStepSpinner"}) {
				auto *numeric = dynamic_cast<generated::NumericSpinner *>(preferences->GetControl(name));
				Require(numeric && numeric->GetRelatedControlHost() == preferences->GetWindow(), "Visual Nudge must expose the actual hosted NumericSpinner");
				if (nudge_comma)
					output << ',';
				nudge_comma = true;
				output << R"({"name":)" << Json(name) << R"(,"text":)" << Json(Narrow(numeric->GetText())) << R"(,"valid":)" << numeric->GetValid()
					   << R"(,"enabled":)" << numeric->GetEnabled() << R"(,"minimum":)" << numeric->GetMinimum() << R"(,"maximum":)" << numeric->GetMaximum()
					   << R"(,"step":)" << numeric->GetStepValue() << R"(,"places":)" << numeric->GetDecimalPlaces() << R"(,"default":)" << numeric->GetDefaultValue()
					   << R"(,"up":)" << numeric->GetIncreaseButton()->GetEnabled() << R"(,"down":)" << numeric->GetDecreaseButton()->GetEnabled() << '}';
			}
			output << "],";
			output << R"("visual_perspective":{)";
			for (auto const& [name, id] : std::array<std::pair<char const *, char const *>, 3>{{{"fit_text", "previewValue066"}, {"best_fit", "visualPerspectiveBestFit"}, {"fax_frz_only", "previewValue067"}}}) {
				auto *checkbox = dynamic_cast<GuiSelectableButton *>(preferences->GetControl(id));
				Require(checkbox && checkbox->GetRelatedControlHost() == preferences->GetWindow(), "Perspective must expose the actual hosted checkbox");
				output << Json(name) << R"(:{"selected":)" << checkbox->GetSelected() << R"(,"enabled":)" << checkbox->GetEnabled() << "},";
			}
			output << R"("numeric":[)";
			bool perspective_comma = false;
			for (auto const *name : {"previewValue068", "previewValue069", "previewValue076", "previewValue077"}) {
				auto *numeric = dynamic_cast<generated::NumericSpinner *>(preferences->GetControl(name));
				Require(numeric && numeric->GetRelatedControlHost() == preferences->GetWindow(), "Perspective must expose the actual hosted NumericSpinner");
				if (perspective_comma)
					output << ',';
				perspective_comma = true;
				output << R"({"name":)" << Json(name) << R"(,"text":)" << Json(Narrow(numeric->GetText())) << R"(,"valid":)" << numeric->GetValid()
					   << R"(,"enabled":)" << numeric->GetEnabled() << R"(,"minimum":)" << numeric->GetMinimum() << R"(,"maximum":)" << numeric->GetMaximum()
					   << R"(,"step":)" << numeric->GetStepValue() << R"(,"places":)" << numeric->GetDecimalPlaces() << R"(,"default":)" << numeric->GetDefaultValue()
					   << R"(,"up":)" << numeric->GetIncreaseButton()->GetEnabled() << R"(,"down":)" << numeric->GetDecreaseButton()->GetEnabled() << '}';
			}
			output << "]},";
			auto *visual_autohide = dynamic_cast<GuiSelectableButton *>(preferences->GetControl("previewValue064"));
			auto *visual_alpha = dynamic_cast<generated::NumericSpinner *>(preferences->GetControl("previewValue163"));
			Require(visual_autohide && visual_alpha && visual_autohide->GetRelatedControlHost() == preferences->GetWindow() &&
						visual_alpha->GetRelatedControlHost() == preferences->GetWindow(),
					"Visual appearance must expose its actual hosted checkbox and NumericSpinner");
			output << R"("visual_appearance":{"autohide":{"selected":)" << visual_autohide->GetSelected() << R"(,"enabled":)" << visual_autohide->GetEnabled()
				   << R"(},"alpha":{"text":)" << Json(Narrow(visual_alpha->GetText())) << R"(,"valid":)" << visual_alpha->GetValid()
				   << R"(,"enabled":)" << visual_alpha->GetEnabled() << R"(,"minimum":)" << visual_alpha->GetMinimum() << R"(,"maximum":)" << visual_alpha->GetMaximum()
				   << R"(,"step":)" << visual_alpha->GetStepValue() << R"(,"places":)" << visual_alpha->GetDecimalPlaces() << R"(,"default":)" << visual_alpha->GetDefaultValue()
				   << R"(,"up":)" << visual_alpha->GetIncreaseButton()->GetEnabled() << R"(,"down":)" << visual_alpha->GetDecreaseButton()->GetEnabled() << R"(},"colors":[)";
			bool visual_color_comma = false;
			for (auto const *name : {"previewValue157", "previewValue158", "previewValue159", "previewValue160", "previewValue161", "previewValue162"}) {
				auto *button = dynamic_cast<GuiButton *>(preferences->GetControl(name));
				Require(button && button->GetRelatedControlHost() == preferences->GetWindow(), "Visual color must expose an actual hosted swatch button");
				auto swatch = button->GetContainerComposition()->GetOwnedElement().Cast<elements::GuiSolidBackgroundElement>();
				Require(swatch, "Visual color picker button is missing its actual swatch");
				if (visual_color_comma)
					output << ',';
				visual_color_comma = true;
				auto color = swatch->GetColor();
				output << R"({"name":)" << Json(name) << R"(,"enabled":)" << button->GetEnabled() << R"(,"rgb":[)" << static_cast<int>(color.r) << ',' << static_cast<int>(color.g) << ',' << static_cast<int>(color.b) << "]}";
			}
			output << "]},";
			for (auto const& [name, id] : std::array<std::pair<char const *, char const *>, 2>{{{"script_resolution_width", "scriptResolutionWidthSpinner"}, {"script_resolution_height", "scriptResolutionHeightSpinner"}}}) {
				auto *numeric = dynamic_cast<generated::NumericSpinner *>(preferences->GetControl(id));
				Require(numeric, "Script resolution must use native NumericSpinner controls");
				output << Json(name) << R"(:{"text":)" << Json(Narrow(numeric->GetText())) << R"(,"valid":)" << numeric->GetValid()
					   << R"(,"enabled":)" << numeric->GetEnabled() << R"(,"minimum":)" << numeric->GetMinimum() << R"(,"maximum":)" << numeric->GetMaximum()
					   << R"(,"step":)" << numeric->GetStepValue() << R"(,"up":)" << numeric->GetIncreaseButton()->GetEnabled() << R"(,"down":)" << numeric->GetDecreaseButton()->GetEnabled() << "},";
			}
			{
				auto *editor = preferences->GetControl("audioOverlayFontSize");
				generated::NumericSpinner *numeric = nullptr;
				for (auto *parent = editor; parent && !numeric; parent = parent->GetParent())
					numeric = dynamic_cast<generated::NumericSpinner *>(parent);
				Require(numeric && numeric->GetTextEditor() == editor, "Audio overlay size must resolve its actual native spinner editor");
				output << R"("audio_overlay_size":{"text":)" << Json(Narrow(numeric->GetText())) << R"(,"valid":)" << numeric->GetValid()
					   << R"(,"minimum":)" << numeric->GetMinimum() << R"(,"maximum":)" << numeric->GetMaximum() << R"(,"default":)" << numeric->GetDefaultValue() << "},";
			}
			output << R"("audio_parameters":{)";
			for (int index = 24; index <= 47; ++index) {
				if (index > 26 && index != 37 && index < 42)
					continue;
				auto name = PreviewName(index);
				auto *control = preferences->GetControl(name);
				if (index != 24)
					output << ',';
				output << Json(name) << R"(:{"enabled":)" << control->GetEnabled() << R"(,"text":)" << Json(Narrow(control->GetText()));
				if (index <= 26) {
					generated::NumericSpinner *numeric = nullptr;
					for (auto *parent = control; parent && !numeric; parent = parent->GetParent())
						numeric = dynamic_cast<generated::NumericSpinner *>(parent);
					Require(numeric && numeric->GetTextEditor() == control, "Audio parameter descriptor must resolve its native spinner editor");
					output << R"(,"valid":)" << numeric->GetValid() << R"(,"minimum":)" << numeric->GetMinimum() << R"(,"maximum":)" << numeric->GetMaximum() << R"(,"up":)" << numeric->GetIncreaseButton()->GetEnabled() << R"(,"down":)" << numeric->GetDecreaseButton()->GetEnabled();
				}
				if (auto *choice = dynamic_cast<GuiComboBoxListControl *>(control)) {
					output << R"(,"selected":)" << choice->GetSelectedIndex() << R"(,"items":[)";
					auto *items = dynamic_cast<GuiTextList *>(choice->GetContainedListControl());
					Require(items, "Audio parameter enum must use native text list");
					for (vint i = 0; i < items->GetItems().Count(); ++i) {
						if (i)
							output << ',';
						output << Json(Narrow(items->GetItems()[i]->GetText()));
					}
					output << ']';
				}
				output << '}';
			}
			output << "},";
			output << R"("spectrumCacheMemory":)" << Json(Narrow(cache->GetText()))
				   << R"(,"spectrumCacheValid":)" << cache->GetValid() << R"(,"spectrumCacheMinimum":)" << cache->GetMinimum()
				   << R"(,"spectrumCacheMaximum":)" << cache->GetMaximum() << R"(,"spectrumCacheStep":)" << cache->GetStepValue()
				   << R"(,"spectrumCacheDefault":)" << cache->GetDefaultValue() << R"(,"spectrumCachePlaces":)" << cache->GetDecimalPlaces()
				   << R"(,"spectrumCacheUp_enabled":)" << cache->GetIncreaseButton()->GetEnabled()
				   << R"(,"spectrumCacheDown_enabled":)" << cache->GetDecreaseButton()->GetEnabled() << ',';
			Require(dynamic_cast<GuiSelectableButton *>(preferences->GetControl("backupEnabled")) &&
						dynamic_cast<GuiSinglelineTextBox *>(preferences->GetControl("backupPath")) &&
						dynamic_cast<GuiButton *>(preferences->GetControl("chooseBackupPath")),
					"Backup must expose stock checkbox, path textbox and Browse button controls");
			Require(dynamic_cast<GuiSelectableButton *>(preferences->GetControl("autosaveOnEveryChange")),
					"Every-change autosave must expose its native checkbox");
			auto *autosave = dynamic_cast<generated::NumericSpinner *>(preferences->GetControl("autosaveIntervalSpinner"));
			Require(autosave && autosave->GetRelatedControlHost() == preferences->GetWindow() &&
						preferences->GetControl("autosaveInterval") == autosave->GetTextEditor() &&
						dynamic_cast<GuiSelectableButton *>(preferences->GetControl("autosaveEnabled")) &&
						dynamic_cast<GuiSinglelineTextBox *>(preferences->GetControl("autosavePath")) &&
						dynamic_cast<GuiButton *>(preferences->GetControl("chooseAutosavePath")),
					"Autosave must expose its hosted native spinner editor, checkbox, path textbox and Browse button");
			output << R"("autosaveMinimum":)" << autosave->GetMinimum() << R"(,"autosaveMaximum":)" << autosave->GetMaximum()
				   << R"(,"autosaveValid":)" << autosave->GetValid() << R"(,"autosave_browse_enabled":)" << preferences->GetControl("chooseAutosavePath")->GetEnabled() << ',';
			output << R"("backup_browse_before":)" << backup_browse_before << R"(,"backup_browse_returned":)" << backup_browse_returned
				   << R"(,"backup_browse_enabled":)" << preferences->GetControl("chooseBackupPath")->GetEnabled() << ',';
			Require(dynamic_cast<GuiSelectableButton *>(preferences->GetControl("discordEnabled")) &&
						dynamic_cast<GuiSinglelineTextBox *>(preferences->GetControl("discordApplicationId")) &&
						dynamic_cast<GuiSinglelineTextBox *>(preferences->GetControl("discordApplicationName")) &&
						dynamic_cast<GuiSinglelineTextBox *>(preferences->GetControl("discordLargeImageKey")),
					"Discord must expose real checkbox and textbox controls");
			output << R"("discordEnabled":)" << static_cast<GuiSelectableButton *>(preferences->GetControl("discordEnabled"))->GetSelected() << ',';
			output << R"("validation_visible":)" << preferences->GetControl("validation")->GetVisible() << ',';
			for (auto name : {"discordApplicationId", "discordApplicationName", "discordLargeImageKey", "discordStatus", "validation"})
				output << Json(name) << ':' << Json(Narrow(preferences->GetControl(name)->GetText())) << ',';
			output << R"("apply_enabled":)" << preferences->GetControl("apply")->GetEnabled() << R"(,"accept_enabled":)" << preferences->GetControl("accept")->GetEnabled() << R"(,"choose_enabled":)" << preferences->GetControl("chooseFont")->GetEnabled();
			output << R"(,"history_key_ups":)" << history_key_ups << R"(,"font_key_ups":)" << font_key_ups << R"(,"grid_font_key_ups":)" << grid_font_key_ups << R"(,"choose_grid_enabled":)" << preferences->GetControl("chooseGridFont")->GetEnabled();
			for (auto name : {"historyUp", "historyDown", "fontUp", "fontDown", "gridFontUp", "gridFontDown"})
				output << ',' << Json(std::string{name} + "_enabled") << ':' << preferences->GetControl(name)->GetEnabled();
			for (auto name : {"fontFace", "fontSize", "findHistory", "gridFontFace", "gridFontSize", "backupPath", "autosaveInterval", "autosavePath"})
				output << ',' << Json(name) << ':' << Json(Narrow(preferences->GetControl(name)->GetText()));
			for (auto name : {"localized", "contains", "expand", "compact", "ignoreWhitespace", "ignorePunctuation", "backupEnabled", "autosaveEnabled", "autosaveOnEveryChange", "reloadExternalChanges"})
				output << ',' << Json(name) << ':' << static_cast<GuiSelectableButton *>(preferences->GetControl(name))->GetSelected();
		}
		std::ostringstream layout;
		layout << std::boolalpha;
		bool layout_positive = true;
		if (open) {
			auto *pages = preferences->GetPageTree();
			auto selected = pages->GetSelectedItem();
			auto size = preferences->GetWindow()->GetClientSize();
			layout << R"("generation":)" << preferences->ShowGeneration() << R"(,"selected_page":)" << preferences->SelectedPage() << R"(,"tree_index":)" << pages->GetSelectedItemIndex()
				   << R"(,"tree_tag":)" << (selected ? vl::reflection::description::UnboxValue<vint>(selected->tag) : -1)
				   << R"(,"tree_text":)" << Json(selected ? Narrow(selected->text) : "") << R"(,"client_width":)" << size.x << R"(,"client_height":)" << size.y;
			layout << R"(,"validation_visible":)" << preferences->GetControl("validation")->GetVisible()
				   << R"(,"validation_text":)" << Json(Narrow(preferences->GetControl("validation")->GetText()));
			auto *active_page = ActivePage();
			layout << R"(,"scroll_x":)" << active_page->GetViewPosition().x << R"(,"scroll_y":)" << active_page->GetViewPosition().y << R"(,"content_height":)" << active_page->GetContainerComposition()->GetGlobalBounds().Height() << R"(,"viewport":)";
			layout_positive = Geometry(layout, active_page->GetContainerComposition()->GetParent()) && layout_positive;
			if (layout_matrix_mode)
				layout_positive = LayoutMatrix(layout, active_page) && layout_positive;
			layout << R"(,"page_visibility":[)";
			for (std::size_t index = 0; index < PreferencesPreviewPages().size(); ++index) {
				if (index)
					layout << ',';
				layout << preferences->GetControl(std::string{"page:"} + PreferencesPreviewPages()[index].id)->GetBoundsComposition()->GetEventuallyVisible();
			}
			layout << ']';
			layout << R"(,"tree_inventory":[)";
			for (vint index = 0; index < pages->GetItemProvider()->Count(); ++index) {
				if (index)
					layout << ',';
				auto node = pages->GetNodeItemView()->RequestNode(index);
				auto data = pages->Nodes()->GetTreeViewData(node.Obj());
				layout << R"({"tag":)" << vl::reflection::description::UnboxValue<vint>(data->tag) << R"(,"label":)" << Json(Narrow(data->text)) << '}';
			}
			layout << ']';
			for (auto name : {"generalPage", "interfacePage", "recentGroup", "fontNamesGroup", "editGroup", "counterGroup"}) {
				auto *composition = preferences->GetComposition(name);
				layout << ',' << Json(name) << ':';
				layout_positive = Geometry(layout, composition) && layout_positive;
				if (auto *control = composition->GetAssociatedControl(); control && (name == std::string_view{"recentGroup"} || name == std::string_view{"fontNamesGroup"} || name == std::string_view{"editGroup"} || name == std::string_view{"counterGroup"}))
					layout << ',' << Json(std::string{name} + "_title") << ':' << Json(Narrow(control->GetText()));
			}
			for (auto name : {"pages", "localized", "contains", "expand", "compact", "findHistory", "historyUp", "historyDown", "fontFace", "fontSize", "fontUp", "fontDown", "chooseFont", "gridFontFace", "gridFontSize", "gridFontUp", "gridFontDown", "chooseGridFont", "ignoreWhitespace", "ignorePunctuation", "restore", "accept", "cancel", "apply", "help"}) {
				layout << ',' << Json(name) << ':';
				layout_positive = Geometry(layout, preferences->GetControl(name)->GetBoundsComposition()) && layout_positive;
				layout << ',' << Json(std::string{name} + "_caption") << ':' << Json(Narrow(preferences->GetControl(name)->GetText()));
			}
			for (vint index = 0; index < pages->GetItemProvider()->Count(); ++index) {
				if (auto *style = pages->GetArranger()->GetVisibleStyle(index)) {
					layout << ',' << Json("treeNode" + std::to_string(index)) << ':';
					layout_positive = Geometry(layout, pages->GetArranger()->GetCallback()->GetItemBounds(style)) && layout_positive;
				}
			}
		}
		auto signature = layout.str();
		if (open && layout_positive && signature == last_layout)
			stable_layout_frames = 2;
		else
			stable_layout_frames = open && layout_positive ? 1 : 0;
		last_layout = std::move(signature);
		bool layout_ready = open && stable_layout_frames >= 2;
		output << R"(},"layout":{)" << last_layout << R"(},"layout_ready":)" << layout_ready << R"(,"options_menu_caption":)" << Json(Narrow(workspace->MediaCommands().GetMenuItem("app/options")->GetText())) << R"(,"help_menu_open":)" << workspace->MediaCommands().GetHelpMenuButton()->GetSubMenuOpening() << R"(,"commands_ready":)" << !editor->CommandsBlocked() << R"(,"geometry_ready":)" << (!open || layout_ready) << R"(,"previews":[)";
		if (open) {
			for (std::size_t index = 0; index < PreferencesPlaceholderFields().size(); ++index) {
				if (index)
					output << ',';
				auto const& field = PreferencesPlaceholderFields()[index];
				auto *control = preferences->GetControl(PreviewName(index));
				auto const *label = dynamic_cast<GuiLabel *>(control);
				auto const *textbox = dynamic_cast<GuiSinglelineTextBox *>(control);
				auto const *kind = label ? "label" : textbox                                          ? "textbox"
												 : dynamic_cast<GuiSelectableButton *>(control)       ? "checkbox"
												 : dynamic_cast<GuiComboBoxListControl *>(control)    ? "combobox"
												 : dynamic_cast<generated::NumericSpinner *>(control) ? "spinner"
																									  : "control";
				bool const input_capable = !label;
				if (PreviewName(index) == "previewValue016")
					Require(label && !textbox, "Discord status must remain a noneditable actual GuiLabel");
				output << R"({"name":)" << Json(PreviewName(index)) << R"(,"page":)" << Json(field.page_id) << R"(,"group":)" << Json(field.group) << R"(,"key":)" << Json(field.option_key) << R"(,"enabled":)" << control->GetVisuallyEnabled() << R"(,"value":)" << Json(ControlValue(control))
					   << R"(,"kind":)" << Json(kind) << R"(,"input_capable":)" << input_capable << R"(,"role":)" << Json(PreviewName(index) == "previewValue016" ? "status" : "option") << '}';
			}
		}
		output << ']';
		output << R"(,"ui_language":{"requested":)" << Json(requested_ui_language) << R"(,"configured":)" << Json(OPT_GET("App/Language")->GetString())
			   << R"(,"startup":)" << Json(startup_ui_language) << '}';
		if (backend_locale_mode) {
			output << R"(,"backend_locale":{"locale":)" << Json(Narrow(GetApplication()->GetLocale().GetName()))
				   << R"(,"saved_locale":)" << Json(Narrow(backend_locale_saved.GetName())) << R"(,"sequence":)" << backend_locale_sequence
				   << R"(,"committed_mru":)" << OPT_GET("Limits/MRU")->GetInt()
				   << R"(,"title":)" << Json(open ? Narrow(preferences->GetWindow()->GetText()) : "")
				   << R"(,"apply":)" << Json(open ? Narrow(preferences->GetControl("apply")->GetText()) : "")
				   << R"(,"cancel":)" << Json(open ? Narrow(preferences->GetControl("cancel")->GetText()) : "")
				   << R"(,"accept":)" << Json(open ? Narrow(preferences->GetControl("accept")->GetText()) : "")
				   << R"(,"files_label":)" << Json(open ? Narrow(preferences->GetControl("mruLimitLabel")->GetText()) : "")
				   << R"(,"chord":)" << Json(backend_locale_chord) << R"(,"pending_mru":)" << Json(open ? Narrow(preferences->GetControl("mruLimit")->GetText()) : "") << R"(,"texts":[)";
			if (open) {
				for (auto const *name : {"previewLabel017", "previewLabel110", "previewLabel111", "previewLabel194", "previewLabel195", "previewLabel200", "previewLabel201", "previewLabel205", "previewLabel206", "previewLabel208", "previewLabel209", "previewLabel210"}) {
					auto *label = dynamic_cast<GuiLabel *>(preferences->GetControl(std::string{"backendLocale:"} + name));
					Require(label, "Backend locale owner must be its real GuiLabel");
					if (std::string_view{name} == "previewLabel017")
						output << Json(Narrow(label->GetText()));
					else if (std::string_view{name} == "previewLabel205")
						output << ',' << Json(Narrow(label->GetText()));
					auto *tooltip = dynamic_cast<GuiLabel *>(label->GetTooltipControl());
					Require(tooltip, "Backend locale help must be its real tooltip GuiLabel");
					output << ',' << Json(Narrow(tooltip->GetText()));
				}
			}
			auto *caption = open ? preferences->GetControl("backendLocale:previewLabel017") : nullptr;
			auto *tooltip = caption ? caption->GetTooltipControl() : nullptr;
			auto *popup = tooltip ? dynamic_cast<GuiWindow *>(tooltip->GetRelatedControlHost()) : nullptr;
			bool const visible = popup && popup->GetNativeWindow() && popup->GetNativeWindow()->IsVisible() && GetApplication()->GetTooltipOwner() == caption;
			auto const size = visible ? popup->GetNativeWindow()->GetClientSize() : NativeSize{};
			output << R"(],"waveform_choices":[)";
			if (open) {
				auto *choice = dynamic_cast<GuiComboBoxListControl *>(preferences->GetControl("audioWaveformStyle"));
				Require(choice, "Backend locale waveform choice must be its actual ComboBox");
				auto *items = dynamic_cast<GuiTextList *>(choice->GetContainedListControl());
				Require(items, "Backend locale waveform choice must retain its actual TextList");
				for (vint i = 0; i < items->GetItems().Count(); ++i) {
					if (i)
						output << ',';
					output << Json(Narrow(items->GetItems()[i]->GetText()));
				}
			}
			output << R"(],"tooltip":{"open":)" << visible << R"(,"owner":)" << Json(visible ? "previewLabel017" : "")
				   << R"(,"text":)" << Json(visible ? Narrow(tooltip->GetText()) : "") << R"(,"title":)" << Json(visible ? Narrow(popup->GetText()) : "")
				   << R"(,"width":)" << size.x.value << R"(,"height":)" << size.y.value << "}}";
		}
		if (std::filesystem::exists("video-toolbar-mode.txt"))
			VideoToolbarSnapshot(output);
		if (std::filesystem::exists("toolbar-mode.txt")) {
			ToolbarSnapshot(output);
			output << R"(,"toolbar_blank":{)";
			ToolbarBlankState(output, commands.at("hotkeyAudioBlank"));
			output << R"(,"sequence":)" << toolbar_blank_sequence << R"(,"events_dropped":)" << toolbar_blank_events_dropped << R"(,"events":[)";
			for (std::size_t i = 0; i < toolbar_blank_events.size(); ++i) {
				if (i)
					output << ',';
				output << toolbar_blank_events[i];
			}
			output << "]}";
			output << R"(,"toolbar_waveform":{"down_count":)" << toolbar_waveform_down
				   << R"(,"current_dragging":)" << workspace->Audio().Waveform().Snapshot().dragging
				   << R"(,"observation":)" << toolbar_waveform_observation << '}';
		}
		output << R"(,"command_bar":{"enabled":)" << options.command_buttons_enabled << R"(,"entries":[)";
		for (std::size_t i = 0; i < options.command_buttons.size(); ++i) {
			if (i)
				output << ',';
			output << Json(options.command_buttons[i]);
		}
		output << R"(],"buttons":[)";
		auto const command_buttons = editor->GetCommandButtons();
		for (std::size_t i = 0; i < command_buttons.size(); ++i) {
			if (i)
				output << ',';
			auto const& [command, button] = command_buttons[i];
			output << R"({"command":)" << Json(command) << R"(,"caption":)" << Json(Narrow(button->GetText())) << R"(,"enabled":)" << button->GetEnabled() << R"(,"geometry":)";
			Geometry(output, button->GetBoundsComposition());
			output << '}';
		}
		output << R"(],"row":)";
		Geometry(output, editor->GetCommandButtonsRow());
		auto *automation_manager = workspace->GetAutomationManagerDialog();
		bool automation_open = automation_manager && automation_manager->IsOpen();
		output << R"(},"command_bar_automation":{"open":)" << automation_open << R"(,"initialized":)" << workspace->IsAutomationInitialized() << R"(},"command_bar_ui":{)";
		if (open) {
			auto *list = static_cast<GuiListView *>(preferences->GetControl("commandButtonList"));
			output << R"("selected":)" << (list->GetSelectedItems().Count() == 1 ? list->GetSelectedItems()[0] : -1) << R"(,"rows":[)";
			for (vint i = 0; i < list->GetItems().Count(); ++i) {
				if (i)
					output << ',';
				auto item = list->GetItems()[i];
				output << '[' << Json(Narrow(item->GetText()));
				for (auto const& value : item->GetSubItems())
					output << ',' << Json(Narrow(value));
				output << ']';
			}
			output << ']';
			for (auto name : {"commandButtonsEnabled", "commandButtonNew", "commandButtonSeparator", "commandButtonEdit", "commandButtonDelete", "commandButtonUp", "commandButtonDown", "commandButtonDisplayName", "commandButtonCommand"})
				output << ',' << Json(name) << ":{\"value\":" << Json(ControlValue(preferences->GetControl(name))) << ",\"enabled\":" << preferences->GetControl(name)->GetEnabled() << '}';
			PayloadInsets(output, {"commandButtonList", "commandButtonNew", "commandButtonSeparator", "commandButtonEdit", "commandButtonDelete", "commandButtonUp", "commandButtonDown", "commandButtonCommandChoice"});
		}
		output << R"(},"fixture_client":)";
		Geometry(output, owner.GetContainerComposition());
		output << R"(,"fixture_controls":{)";
		comma = false;
		for (auto const& [name, control] : commands) {
			if (comma)
				output << ',';
			comma = true;
			auto *composition = control->GetBoundsComposition();
			output << Json(name) << R"(:{"enabled":)" << control->GetEnabled()
				   << R"(,"visually_enabled":)" << control->GetVisuallyEnabled()
				   << R"(,"same_layer":)" << (composition->GetParent() == owner.GetContainerComposition())
				   << R"(,"geometry":)";
			Geometry(output, composition);
			output << '}';
		}
		output << R"(},"seconds_menu_controls":{)";
		comma = false;
		if (std::filesystem::exists("audio-seconds-mode.txt")) {
			for (auto const& [name, control] : AudioSecondsMenuControls()) {
				if (comma)
					output << ',';
				comma = true;
				auto *host = control->GetRelatedControlHost();
				auto *native = host ? host->GetNativeWindow() : nullptr;
				output << Json(name) << R"(:{"enabled":)" << control->GetEnabled()
					   << R"(,"visually_enabled":)" << control->GetVisuallyEnabled()
					   << R"(,"popup_visible":)" << (native && native->IsVisible())
					   << R"(,"submenu_open":)" << control->GetSubMenuOpening() << R"(,"geometry":)";
				Geometry(output, control->GetBoundsComposition());
				output << '}';
			}
		}
		output << R"(},"targets":{)";
		comma = false;
		for (auto const& [name, control] : commands) {
			if (comma)
				output << ',';
			comma = true;
			Target(output, name.c_str(), owner, control);
		}
		if (std::filesystem::exists("video-toolbar-mode.txt")) {
			auto const& panel = workspace->Video().DebugPanelView();
			auto targets = [&](char const *group, auto const& buttons) {
				for (std::size_t i = 0; i < buttons.size(); ++i) {
					if (comma) output << ',';
					comma = true;
					Target(output, (std::string("videoToolbarIcon") + group + std::to_string(i)).c_str(), workspace->Video().GetWindow(), buttons[i]);
				}
			};
			targets("visual", std::array<GuiControl *, 12>{panel.visual_tools[0], panel.visual_tools[1], panel.visual_tools[2], panel.visual_tools[3], panel.visual_tools[4], panel.visual_tools[5], panel.visual_move, panel.visual_normalize[0], panel.visual_normalize[1], panel.visual_tools[6], panel.visual_tools[7], panel.visual_tools[8]});
			targets("video", std::array<GuiControl *, 5>{panel.play, panel.play_line, panel.stop, panel.autoscroll, panel.secondary_subtitles});
			targets("geometry", std::array{panel.geometry_linking});
			targets("motion", std::array{panel.motion_track});
			targets("vector", panel.visual_vector_modes);
			targets("measure", std::array<GuiControl *, 9>{panel.visual_measure_modes[0], panel.visual_measure_modes[1], panel.visual_measure_actions[0], panel.visual_measure_actions[1], panel.visual_measure_actions[2], panel.visual_measure_actions[3], panel.visual_measure_actions[4], panel.visual_measure_actions[5], panel.visual_measure_actions[6]});
			for (auto *control = static_cast<GuiControl *>(panel.visual_tools[0]); control; control = control->GetParent()) {
				if (auto *rail = dynamic_cast<GuiScrollContainer *>(control)) {
					if (comma) output << ',';
					comma = true;
					Target(output, "videoToolbarRailViewport", workspace->Video().GetWindow(), rail->GetControlTemplateObject()->GetContainerComposition());
					break;
				}
			}
			for (std::size_t i = 0; i < panel.visual_measure_modes.size(); ++i) {
				auto *button = panel.visual_measure_modes[i];
				if (button->GetBoundsComposition()->GetEventuallyVisible()) {
					if (comma)
						output << ',';
					comma = true;
					Target(output, ("videoToolbarMeasureMode" + std::to_string(i)).c_str(), workspace->Video().GetWindow(), button);
				}
			}
		}
		if (std::filesystem::exists("audio-seconds-mode.txt")) {
			for (auto const& [name, control] : AudioSecondsMenuControls()) {
				auto *host = dynamic_cast<GuiWindow *>(control->GetRelatedControlHost());
				if (host && host->GetNativeWindow() && host->GetNativeWindow()->IsVisible() && control->GetBoundsComposition()->GetEventuallyVisible()) {
					output << ',';
					Target(output, name.c_str(), *host, control);
				}
			}
		}

		if (translation_open) {
			output << ',';
			Target(output, "translation", *translation->GetWindow(), translation->GetTranslation());
			output << ',';
			Target(output, "translationCancel", *translation->GetWindow(), translation->GetControl("cancel"));
		}
		if (automation_open) {
			output << ',';
			Target(output, "commandBarAutomationClose", *automation_manager->GetWindow(), automation_manager->GetControl("close"));
		}
		for (std::size_t i = 0; i < command_buttons.size(); ++i) {
			output << ',';
			Target(output, ("commandBar" + std::to_string(i)).c_str(), owner, command_buttons[i].second);
		}
		if (std::filesystem::exists("toolbar-mode.txt")) {
			for (std::size_t i = 0; i < editor->GetMainToolbarButtons().size(); ++i) {
				output << ',';
				Target(output, ("toolbar" + std::to_string(i)).c_str(), owner, editor->GetMainToolbarButtons()[i].second);
			}
		}
		output << ',';
		Target(output, "grid", owner, grid);
		output << ',';
		Target(output, "gridScroll", owner, grid->GetVerticalScroll());
		std::vector<GuiGraphicsComposition *> grid_nodes{grid->GetBoundsComposition()};
		while (!grid_nodes.empty()) {
			auto *node = grid_nodes.back();
			grid_nodes.pop_back();
			if (auto *header = dynamic_cast<GuiListViewColumnHeader *>(node->GetAssociatedControl()); header && header->GetText() == L"Line") {
				output << ',';
				Target(output, "gridHeader", owner, header);
				break;
			}
			for (auto *child : node->Children())
				grid_nodes.push_back(child);
		}

		output << ',';
		Target(output, "cancelLoad", owner, editor->GetButton(EditorAction::CancelLoad));
		output << ',';
		Target(output, "discordSaveAs", owner, editor->GetButton(EditorAction::SaveAs));
		output << ',';
		Target(output, "srtComment", owner, editor->GetCommentCheck());

		output << ',';
		Target(output, "tagMode", owner, editor->GetMainToolbarButtons().at(28).second);
		if ((std::filesystem::exists("autosave-every-change-mode.txt") || std::filesystem::exists("external-changes-mode.txt") || std::filesystem::exists("srt-mode.txt") || std::filesystem::exists("default-styles-mode.txt") || std::filesystem::exists("audio-parameters-mode.txt") || std::filesystem::exists("script-resolution-mode.txt"))) {
			for (auto const& [command, button] : editor->GetMainToolbarButtons())
				if (command == "subtitle/save") {
					output << ',';
					Target(output, "manualSave", owner, button);
				}
		}
		if (std::filesystem::exists("video-slider-keyframes-mode.txt") || std::filesystem::exists("autosave-mode.txt") || std::filesystem::exists("character-counter-mode.txt") || std::filesystem::exists("script-resolution-mode.txt")) {
			output << ',';
			Target(output, "editorFont", owner, editor->GetButton(EditorAction::Font));
			for (auto const& [command, button] : editor->GetMainToolbarButtons())
				if (command == "app/options") {
					output << ',';
					Target(output, "preferencesToolbar", owner, button);
				}

			output << ',';
			for (auto const& [command, button] : editor->GetMainToolbarButtons())
				if (command == "subtitle/new")
					Target(output, "newDocument", owner, button);
		}
		for (int row : snapshot.visible_row_indices) {
			if (auto *style = grid->GetArranger()->GetVisibleStyle(row)) {
				output << ',';
				Target(output, ("gridRow" + std::to_string(row)).c_str(), owner, grid->GetArranger()->GetCallback()->GetItemBounds(style));
			}
		}

		if (manager_open) {
			auto& host = *manager->GetWindow();
			for (auto name : {"catalogNew", "currentTransfer", "storageEdit", "storageNew", "close"}) {
				output << ',';
				Target(output, (std::string{"manager"} + name).c_str(), host, manager->GetButton(name));
			}
			output << ',';
			Target(output, "managerCatalog", host, manager->GetCatalogControl());
			output << ',';
			Target(output, "managerStorage", host, manager->GetStorageList());
			output << ',';
			Target(output, "managerCurrent", host, manager->GetCurrentList());
			if (auto *prompt = manager->GetPromptWindow()) {
				output << ',';
				Target(output, "catalogName", *prompt, manager->GetCatalogNameEditor());
				output << ',';
				Target(output, "catalogAccept", *prompt, manager->GetPromptAcceptButton());
				output << ',';
				Target(output, "catalogCancel", *prompt, manager->GetPromptCancelButton());
			}
		}
		if (style_editor_open) {
			auto& host = *style_editor->GetWindow();
			for (auto name : {"name", "family", "fontsize", "margin0", "margin1", "margin2", "color0", "accept", "cancel"}) {
				output << ',';
				Target(output, (std::string{"style"} + name).c_str(), host, style_editor->GetControl(name));
			}
		}
		if (style_color_open) {
			auto& host = *style_color->GetWindow();
			output << ',';
			Target(output, "styleColorHtml", host, style_color->GetHtmlEditor());
			output << ',';
			Target(output, "styleColorAccept", host, style_color->GetButton(ColorPickerAction::Accept));
			output << ',';
			Target(output, "styleColorCancel", host, style_color->GetButton(ColorPickerAction::Cancel));
		}
		if (dummy_open) {
			for (auto name : {"width", "height", "fps", "frames", "accept", "cancel"}) {
				output << ',';
				Target(output, (std::string{"dummy"} + name).c_str(), *dummy->GetWindow(), dummy->GetControl(name));
			}
		}
		if (jump_open) {
			output << ',';
			Target(output, "jumpFrame", *jump->GetWindow(), jump->GetFrameInput());
			output << ',';
			Target(output, "jumpAccept", *jump->GetWindow(), jump->GetAcceptButton());
			output << ',';
			Target(output, "jumpTime", *jump->GetWindow(), jump->GetTimeInput());
			output << ',';
			Target(output, "jumpCancel", *jump->GetWindow(), jump->GetCancelButton());
		}
		output << ',';
		Target(output, "videoMenu", owner, workspace->MediaCommands().GetMenuButton(false));
		if (std::filesystem::exists("fast-jump-mode.txt")) {
			output << ',';
			Target(output, "audioMenu", owner, workspace->MediaCommands().GetMenuButton(true));
			for (auto const& [name, command] : std::array<std::pair<char const *, char const *>, 6>{{{"fastJumpNext", "video/frame/next/large"}, {"fastJumpPrev", "video/frame/prev/large"}, {"fastJumpAudioBlank", "audio/open/blank"}, {"fastJumpAudioClose", "audio/close"}, {"fastJumpAudioStop", "audio/stop"}, {"fastJumpVideoClose", "video/close"}}}) {
				auto *item = workspace->MediaCommands().GetMenuItem(command);
				if (item && item->GetBoundsComposition()->GetEventuallyVisible()) {
					auto *host = dynamic_cast<GuiWindow *>(item->GetRelatedControlHost());
					Require(host, "Fast jump menu item requires its actual native popup host");
					output << ',';
					Target(output, name, *host, item);
				}
			}
		}

		output << ',';
		Target(output, "videoDisplay", owner, workspace->Video().GetDisplayComposition());
		output << ',';
		Target(output, "videoSeek", owner, workspace->Video().GetSeekBar());

		if (std::filesystem::exists("video-slider-keyframes-mode.txt")) {
			GuiColumnSplitterComposition *splitter = nullptr;
			for (auto *ancestor = workspace->Video().GetSeekBar()->GetBoundsComposition()->GetParent(); ancestor && !splitter; ancestor = ancestor->GetParent()) {
				for (auto *child : ancestor->Children())
					if ((splitter = dynamic_cast<GuiColumnSplitterComposition *>(child)))
						break;
			}
			Require(splitter, "Real video pane must expose its native splitter");
			output << ',';
			Target(output, "videoSplitter", owner, splitter);
		}
		output << ',';
		Target(output, "audioDisplay", owner, workspace->Audio().Waveform().GetComposition());
		if (std::filesystem::exists("audio-playback-mode.txt")) {
			output << ',';
			Target(output, "audioMenu", owner, workspace->MediaCommands().GetMenuButton(true));
			for (auto const& [name, action] : std::array<std::pair<char const *, AudioAction>, 5>{{{"audioBefore", AudioAction::PlayBefore}, {"audioAfter", AudioAction::PlayAfter}, {"audioBegin", AudioAction::PlayBegin}, {"audioEnd", AudioAction::PlayEnd}, {"audioStop", AudioAction::Stop}}}) {
				output << ',';
				Target(output, name, owner, workspace->Audio().GetButton(action));
			}
		}
		if (std::filesystem::exists("audio-display-mode.txt") || std::filesystem::exists("audio-parameters-mode.txt")) {
			for (auto const& [name, action] : std::array<std::pair<char const *, AudioAction>, 8>{{{"audioPlay", AudioAction::PlaySelection}, {"audioPanLeft", AudioAction::PanLeft}, {"audioPanRight", AudioAction::PanRight}, {"audioZoomIn", AudioAction::ZoomIn}, {"audioZoomOut", AudioAction::ZoomOut}, {"audioFit", AudioAction::FitLine}, {"audioSpectrum", AudioAction::ToggleSpectrum}, {"audioPrevious", AudioAction::Previous}}}) {
				output << ',';
				Target(output, name, owner, workspace->Audio().GetButton(action));
			}
			output << ',';
			Target(output, "audioNext", owner, workspace->Audio().GetButton(AudioAction::Next));
		}
		if (std::filesystem::exists("audio-parameters-mode.txt")) {
			for (auto const& [name, action] : std::array<std::pair<char const *, AudioAction>, 3>{{{"audioLeadInCommand", AudioAction::LeadIn}, {"audioLeadOutCommand", AudioAction::LeadOut}, {"audioCommit", AudioAction::Commit}}}) {
				output << ',';
				Target(output, name, owner, workspace->Audio().GetButton(action));
			}
		}
		for (auto const& [name, command] : std::array<std::pair<char const *, char const *>, 10>{{{"keyframesClose", "keyframe/close"}, {"keyframesOpen", "keyframe/open"}, {"sceneGenerate", "video/keyframes/generate"}, {"audioOpen", "audio/open"}, {"audioClose", "audio/close"}, {"videoOpen", "video/open"}, {"dummyOpen", "video/open/dummy"}, {"videoJump", "video/jump"}, {"timecodesOpen", "timecode/open"}, {"videoClose", "video/close"}}}) {
			auto *item = workspace->MediaCommands().GetMenuItem(command);
			if (item->GetBoundsComposition()->GetEventuallyVisible()) {
				auto *host = dynamic_cast<GuiWindow *>(item->GetRelatedControlHost());
				output << ',';
				Target(output, name, *host, item);
			}
		}
		for (auto const& [name, action] : std::array<std::pair<char const *, VideoAction>, 4>{{{"videoNext", VideoAction::Next}, {"videoPrevious", VideoAction::Previous}, {"videoPlay", VideoAction::Play}, {"videoStop", VideoAction::Stop}}}) {
			output << ',';
			Target(output, name, owner, workspace->Video().GetButton(action));
		}
		if (picker_open) {
			for (auto const& [name, control] : std::map<std::string, GuiControl *>{{"pickerFace", picker->GetFaceEditor()}, {"pickerSize", picker->GetSizeEditor()}, {"pickerUp", picker->GetSizeStepButton(true)}, {"pickerDown", picker->GetSizeStepButton(false)}, {"pickerAccept", picker->GetButton(FontPickerAction::Accept)}, {"pickerCancel", picker->GetButton(FontPickerAction::Cancel)}}) {
				output << ',';
				Target(output, name.c_str(), *picker->GetWindow(), control);
			}
			if (font_catalog_source) {
				output << ',';
				Target(output, "pickerBold", *picker->GetWindow(), picker->GetBoldControl());
				output << ',';
				Target(output, "pickerInformation", *picker->GetWindow(), picker->GetInformationControl());
				output << ',';
				Target(output, "pickerFamily", *picker->GetWindow(), picker->GetFamilyCombo());
			}
		}
		for (auto const& [name, control] : parameter_controls) {
			output << ',';
			Target(output, name.c_str(), owner, control);
		}
		if (open) {
			if (backend_locale_mode && preferences->SelectedPage() == 3) {
				output << ',';
				Target(output, "backendLocaleCaption", *preferences->GetWindow(), preferences->GetControl("backendLocale:previewLabel017"));
			}
			bool general = preferences->SelectedPage() == 0;
			auto *pages = preferences->GetPageTree();
			output << ',';
			Target(output, "viewport", *preferences->GetWindow(), ActivePage()->GetContainerComposition()->GetParent());
			for (vint index = 0; index < pages->GetItemProvider()->Count(); ++index) {
				if (auto *style = pages->GetArranger()->GetVisibleStyle(index)) {
					auto node = pages->GetNodeItemView()->RequestNode(index);
					auto data = pages->Nodes()->GetTreeViewData(node.Obj());
					auto tag = vl::reflection::description::UnboxValue<vint>(data->tag);
					output << ',';
					auto target_name = std::string{"page:"} + PreferencesPreviewPages()[tag].id;
					Target(output, target_name.c_str(), *preferences->GetWindow(), pages->GetArranger()->GetCallback()->GetItemBounds(style));
					if (tag == 0 || tag == 6) {
						output << ',';
						Target(output, tag == 0 ? "general" : "interface", *preferences->GetWindow(), pages->GetArranger()->GetCallback()->GetItemBounds(style));
					}
				}
			}
			for (std::size_t index = 0; index < PreferencesPlaceholderFields().size(); ++index) {
				auto *control = preferences->GetControl(PreviewName(index));
				if (control->GetBoundsComposition()->GetEventuallyVisible()) {
					output << ',';
					auto *spinner = dynamic_cast<generated::NumericSpinner *>(control);
					Target(output, PreviewName(index).c_str(), *preferences->GetWindow(), spinner ? spinner->GetTextEditor() : control);
				}
			}
			for (auto name : {"visualShearStepSpinner", "visualShearLargeStepSpinner"}) {
				auto *spinner = static_cast<generated::NumericSpinner *>(preferences->GetControl(name));
				if (spinner->GetBoundsComposition()->GetEventuallyVisible()) {
					output << ',';
					Target(output, name, *preferences->GetWindow(), spinner->GetTextEditor());
				}
			}
			auto *best_fit = preferences->GetControl("visualPerspectiveBestFit");
			if (best_fit->GetBoundsComposition()->GetEventuallyVisible()) {
				output << ',';
				Target(output, "visualPerspectiveBestFit", *preferences->GetWindow(), best_fit);
			}
			for (auto name : {"toolbarIconSizeUp", "toolbarIconSizeDown", "characterLimitUp", "characterLimitDown", "cpsWarningThresholdUp", "cpsWarningThresholdDown", "cpsErrorThresholdUp", "cpsErrorThresholdDown", "scriptResolutionWidth", "scriptResolutionWidthUp", "scriptResolutionWidthDown", "scriptResolutionHeight", "scriptResolutionHeightUp", "scriptResolutionHeightDown", "fastJumpStep", "fastJumpUp", "fastJumpDown", "marginSpinStepUp", "marginSpinStepDown", "editorPreferredHeightUp", "editorPreferredHeightDown", "discordStatus", "chooseAudioCachePath", "videoCacheMemoryUp", "videoCacheMemoryDown", "ffmsVideoThreadsUp", "ffmsVideoThreadsDown", "lsmasThreadsUp", "lsmasThreadsDown", "spectrumCacheMemory", "spectrumCacheUp", "spectrumCacheDown", "chooseBackupPath", "autosaveInterval", "autosaveUp", "autosaveDown", "chooseAutosavePath", "audioDefaultDurationUp", "audioDefaultDurationDown", "audioLeadInUp", "audioLeadInDown", "audioLeadOutUp", "audioLeadOutDown"}) {
				auto *control = preferences->GetControl(name);
				if (control->GetBoundsComposition()->GetEventuallyVisible()) {
					output << ',';
					Target(output, name, *preferences->GetWindow(), control);
				}
			}
			if (preferences->SelectedPage() == 9) {
				for (auto name : {"hotkeySearch", "hotkeyCapture", "hotkeyList", "hotkeyNew", "hotkeyEdit", "hotkeyDelete", "hotkeyCommand", "hotkeyCommandChoice"}) {
					output << ',';
					Target(output, name, *preferences->GetWindow(), preferences->GetControl(name));
				}
				auto *list = static_cast<GuiListView *>(preferences->GetControl("hotkeyList"));
				for (vint i = 0; i < list->GetItems().Count(); ++i)
					if (auto *style = list->GetArranger()->GetVisibleStyle(i)) {
						output << ',';
						Target(output, ("hotkeyRow" + std::to_string(i)).c_str(), *preferences->GetWindow(), list->GetArranger()->GetCallback()->GetItemBounds(style));
					}
			}
			if (preferences->SelectedPage() == 8) {
				for (auto name : {"commandButtonsEnabled", "commandButtonList", "commandButtonNew", "commandButtonSeparator", "commandButtonEdit", "commandButtonDelete", "commandButtonUp", "commandButtonDown", "commandButtonDisplayName", "commandButtonCommand", "commandButtonCommandChoice"}) {
					output << ',';
					Target(output, name, *preferences->GetWindow(), preferences->GetControl(name));
				}
			}
			for (auto name : {"pages", "accept", "cancel", "apply", "restore", "help"}) {
				output << ',';
				Target(output, name, *preferences->GetWindow(), preferences->GetControl(name));
			}
			if (general)
				for (auto name : {"localized", "contains", "expand", "compact", "findHistory", "historyUp", "historyDown"}) {
					output << ',';
					Target(output, name, *preferences->GetWindow(), preferences->GetControl(name));
				}
			else
				for (auto name : {"fontFace", "fontSize", "fontUp", "fontDown", "chooseFont", "gridFontFace", "gridFontSize", "gridFontUp", "gridFontDown", "chooseGridFont", "ignoreWhitespace", "ignorePunctuation"}) {
					auto *control = preferences->GetControl(name);
					if (control->GetBoundsComposition()->GetEventuallyVisible()) {
						output << ',';
						Target(output, name, *preferences->GetWindow(), control);
					}
				}
		}

		if (resolution_choice_open) {
			for (auto const& [name, control] : std::map<std::string, GuiControl *>{{"resolutionChoiceList", resolution_choice->GetChoices()}, {"resolutionChoiceAccept", resolution_choice->GetAcceptButton()}, {"resolutionChoiceCancel", resolution_choice->GetCancelButton()}}) {
				output << ',';
				Target(output, name.c_str(), *resolution_choice->GetWindow(), control);
			}
		}
		if (audio_choice_open) {
			for (auto const& [name, control] : std::map<std::string, GuiControl *>{
					 {"audioChoiceList", audio_choice->GetChoices()}, {"audioChoiceAccept", audio_choice->GetAcceptButton()}, {"audioChoiceCancel", audio_choice->GetCancelButton()}}) {
				output << ',';
				Target(output, name.c_str(), *audio_choice->GetWindow(), control);
			}
		}
		for (auto const& [name, control] : std::map<std::string, GuiControl *>{{"duration", editor->GetDurationEditor()}, {"modeAss", editor->GetTimeModeButton(SubtitleTimeDisplayMode::Ass)}, {"modeExact", editor->GetTimeModeButton(SubtitleTimeDisplayMode::Exact)}, {"modeFrame", editor->GetTimeModeButton(SubtitleTimeDisplayMode::Frame)}, {"body", editor->GetTextEditor()}, {"start", editor->GetStartEditor()}, {"end", editor->GetEndEditor()}, {"actor", editor->GetActorEditor()}, {"effect", editor->GetEffectEditor()}, {"layer", editor->GetLayerEditor()}, {"margin", editor->GetMarginEditor(0)}}) {
			output << ',';
			Target(output, name.c_str(), owner, control);
		}
		if (file_open && !observed.file_model->GetIsLoadingFiles()) {
			std::set<GuiControl *> controls;
			std::vector<GuiGraphicsComposition *> pending{observed.file->GetBoundsComposition()};
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				if (auto *control = node->GetAssociatedControl(); control && control->GetRelatedControlHost() == observed.file)
					controls.insert(control);
				for (auto *child : node->Children())
					pending.push_back(child);
			}
			GuiSinglelineTextBox *filename = nullptr;
			for (auto *control : controls) {
				if (auto *field = dynamic_cast<GuiSinglelineTextBox *>(control)) {
					Require(!filename, "Ambiguous stock file name field");
					filename = field;
					observed.file_name = field;
					output << ',';
					Target(output, "fileName", *observed.file, field);
				}
				if (auto *button = dynamic_cast<GuiButton *>(control); button && (button->GetText() == L"Cancel" || button->GetText() == L"&Cancel")) {
					output << ',';
					Target(output, "fileCancel", *observed.file, button);
				}
				if (auto *button = dynamic_cast<GuiButton *>(control); button && (button->GetText() == L"Open" || button->GetText() == L"&Open" || button->GetText() == L"Save" || button->GetText() == L"&Save")) {
					if (observed.file_accept != button) {
						observed.file_accept = button;
						button->BeforeClicked.AttachLambda([this](auto *, auto&) {
							auto& dialog = PreferencesDialogsPlugin::instance->dialogs;
							++dialog.file_accept_before;
							if (std::filesystem::exists("backup-mode.txt"))
								std::ofstream("backup-file-accept-events.jsonl", std::ios::app) << R"({"phase":"before","sequence":)" << dialog.file_accept_before
																								<< R"(,"enabled":)" << (dialog.file_accept->GetEnabled() ? "true" : "false")
																								<< R"(,"visually_enabled":)" << (dialog.file_accept->GetVisuallyEnabled() ? "true" : "false")
																								<< R"(,"loading":)" << (dialog.file_model->GetIsLoadingFiles() ? "true" : "false")
																								<< R"(,"file_text":)" << Json(dialog.file_name ? Narrow(dialog.file_name->GetText()) : "") << "}\n";
						});
						button->Clicked.AttachLambda([](auto *, auto&) {
							auto& dialog = PreferencesDialogsPlugin::instance->dialogs;
							++dialog.file_accept_after;
							if (std::filesystem::exists("backup-mode.txt"))
								std::ofstream("backup-file-accept-events.jsonl", std::ios::app) << R"({"phase":"after","sequence":)" << dialog.file_accept_after << "}\n";
						});
					}
					output << ',';
					Target(output, "fileAccept", *observed.file, button);
				}
			}
		}
		auto *item = workspace->MediaCommands().GetMenuItem("app/options");
		if (item->GetBoundsComposition()->GetEventuallyVisible()) {
			auto *host = dynamic_cast<GuiWindow *>(item->GetRelatedControlHost());
			Require(host, "Preferences menu lacks native popup host");
			output << ',';
			Target(output, "optionsMenu", *host, item);
		}
		GuiToolstripButton *view_menu = nullptr, *subtitle_menu = nullptr;
		std::vector<GuiGraphicsComposition *> nodes{owner.GetBoundsComposition()};
		while (!nodes.empty()) {
			auto *node = nodes.back();
			nodes.pop_back();
			if (auto *button = dynamic_cast<GuiToolstripButton *>(node->GetAssociatedControl()); button && button->GetText() == L"View") {
				Require(!view_menu || view_menu == button, "Ambiguous View menu");
				view_menu = button;
			}
			if (auto *button = dynamic_cast<GuiToolstripButton *>(node->GetAssociatedControl()); button && button->GetText() == L"Subtitle") {
				Require(!subtitle_menu || subtitle_menu == button, "Ambiguous Subtitle menu");
				subtitle_menu = button;
			}
			for (auto *child : node->Children())
				nodes.push_back(child);
		}
		if (view_menu) {
			output << ',';
			Target(output, "viewMenu", owner, view_menu);
		}
		if (subtitle_menu) {
			output << ',';
			Target(output, "subtitleMenu", owner, subtitle_menu);
		}
		auto *translation_item = workspace->MediaCommands().GetMenuItem("tool/translation_assistant");
		if (translation_item && translation_item->GetBoundsComposition()->GetEventuallyVisible()) {
			auto *host = dynamic_cast<GuiWindow *>(translation_item->GetRelatedControlHost());
			Require(host, "Translation Assistant menu lacks native popup host");
			output << ',';
			Target(output, "translationMenu", *host, translation_item);
		}
		auto& dialogs = PreferencesDialogsPlugin::instance->dialogs;
		if (dialogs.message && dialogs.message_cancel) {
			output << ',';
			Target(output, "confirmCancel", *dialogs.message, dialogs.message_cancel);
		}
		if (dialogs.message && dialogs.ok) {
			output << ',';
			Target(output, "notificationOk", *dialogs.message, dialogs.ok);
		}
		if (dialogs.message && dialogs.yes && dialogs.no) {
			output << ',';
			Target(output, "confirmYes", *dialogs.message, dialogs.yes);
			output << ',';
			Target(output, "confirmNo", *dialogs.message, dialogs.no);
		}
		output << "}}";
		if (output.str() != last_observation) {
			last_observation = output.str();
			PublishObservation(++sequence, last_observation);
		}
	}

	json::Object EditorThemeLivePalette(EditorThemePalette const& expected) {
		auto *body = editor->GetTextEditor();
		auto *control_template = dynamic_cast<templates::GuiDocumentViewerTemplate *>(body->GetControlTemplateObject());
		Require(control_template, "Editor theme live owner has no actual document viewer template");
		auto background = control_template->GetOwnedElement().Cast<elements::GuiSolidBackgroundElement>();
		Require(background && background->GetColor() == Color(expected[0].r, expected[0].g, expected[0].b) &&
					control_template->GetCaretColor() == Color(expected[1].r, expected[1].g, expected[1].b),
				"Editor theme live background or template caret differs from independent RGB literals");
		elements::GuiDocumentElement *document_element = nullptr;
		std::vector<GuiGraphicsComposition *> nodes{body->GetBoundsComposition()};
		while (!nodes.empty()) {
			auto *node = nodes.back();
			nodes.pop_back();
			if (auto *element = dynamic_cast<elements::GuiDocumentElement *>(node->GetOwnedElement().Obj())) {
				Require(!document_element, "Editor theme live owner contains multiple document elements");
				document_element = element;
			}
			for (auto *child : node->Children())
				nodes.push_back(child);
		}
		Require(document_element && document_element->GetCaretColor() == Color(expected[1].r, expected[1].g, expected[1].b),
				"Editor theme actual document element caret differs from independent Normal RGB literals");
		json::Array runs;
		std::set<std::string> observed_colors;
		auto collect = [&](auto const& self, DocumentRun *run, Color inherited) -> void {
			if (auto *style = dynamic_cast<DocumentStylePropertiesRun *>(run); style && style->style && style->style->color)
				inherited = style->style->color.Value();
			if (auto *text = dynamic_cast<DocumentTextRun *>(run); text && text->text.Length()) {
				auto const color = agi::Color(inherited.r, inherited.g, inherited.b).GetHexFormatted();
				bool known = false;
				for (std::size_t index = 1; index < expected.size(); ++index)
					known = known || inherited == Color(expected[index].r, expected[index].g, expected[index].b);
				Require(known, "Editor theme live ASS run contains an RGB color outside the independent expected palette");
				observed_colors.insert(color);
				json::Object entry;
				entry["text"] = Narrow(text->text);
				entry["rgb"] = color;
				runs.emplace_back(std::move(entry));
			}
			if (auto *container = dynamic_cast<DocumentContainerRun *>(run))
				for (auto const& child : container->runs)
					self(self, child.Obj(), inherited);
		};
		for (auto const& paragraph : body->GetDocument()->paragraphs)
			collect(collect, paragraph.Obj(), Color(expected[1].r, expected[1].g, expected[1].b));
		json::Array missing_styles;
		for (auto const index : {1, 6, 7, 8, 9}) {
			if (observed_colors.contains(expected[index].GetHexFormatted()))
				continue;
			json::Object missing;
			missing["key"] = EditorThemeKey(index);
			missing["rgb"] = expected[index].GetHexFormatted();
			missing_styles.emplace_back(std::move(missing));
		}
		if (!missing_styles.empty()) {
			json::Object diagnostic;
			diagnostic["body_text"] = Narrow(body->GetText());
			diagnostic["normalized_body_text"] = SubtitleDocument::NormalizeBodyText(Narrow(body->GetText()));
			diagnostic["source_text"] = document.ActiveText();
			diagnostic["syntax_enabled"] = OPT_GET("Subtitle/Highlight/Syntax")->GetBool();
			diagnostic["actual_runs"] = EditorThemeClone(runs);
			diagnostic["missing_expected_styles"] = std::move(missing_styles);
			json::Array observed;
			for (auto const& color : observed_colors)
				observed.emplace_back(color);
			diagnostic["observed_rgb"] = std::move(observed);
			EditorThemeArtifact("editor-colors-live-palette-diagnostic.json", diagnostic);
		}
		for (auto const index : {1, 6, 7, 8, 9})
			Require(observed_colors.contains(expected[index].GetHexFormatted()), "Representative live ASS did not expose Normal, brackets, slashes, tags and parameter RGB styles");
		json::Object result;
		result["background_rgb"] = expected[0].GetHexFormatted();
		result["caret_rgb"] = expected[1].GetHexFormatted();
		result["body_run_rgb"] = std::move(runs);
		return result;
	}

	bool EditorThemeAllocated(char const *name) {
		auto *control = preferences->GetControl(name);
		Require(control, "Editor theme self-check lacks its actual bound Preferences control");
		auto *bounds = control->GetBoundsComposition();
		auto const rect = bounds->GetGlobalBounds();
		auto const client = editor_colors_window->GetClientSize();
		bool visible = bounds->GetEventuallyVisible() && rect.Width() > 0 && rect.Height() > 0 && rect.x1 >= 0 && rect.y1 >= 0 &&
					   rect.x2 <= client.x && rect.y2 <= client.y;
		for (auto *parent = bounds->GetParent(); parent; parent = parent->GetParent()) {
			auto const clip = parent->GetGlobalBounds();
			visible = visible && rect.x1 >= clip.x1 && rect.y1 >= clip.y1 && rect.x2 <= clip.x2 && rect.y2 <= clip.y2;
		}
		return visible;
	}

	void EditorThemeScrollTo(char const *name) {
		auto *scroll = dynamic_cast<GuiScrollContainer *>(preferences->GetControl("page:colors"));
		Require(scroll, "Editor theme Colors page lacks its real scroll owner");
		auto const content = scroll->GetContainerComposition()->GetGlobalBounds();
		auto const target = preferences->GetControl(name)->GetBoundsComposition()->GetGlobalBounds();
		scroll->SetViewPosition(Point(0, target.y1 - content.y1));
		editor_colors_render_boundary = editor_colors_rendered;
		editor_colors_window->GetNativeWindow()->RedrawContent();
	}

	bool EditorThemePreviewReady(EditorThemePalette const& expected) {
		for (std::size_t index = 0; index < editor_theme_previews.size(); ++index) {
			auto const name = "previewValue" + std::to_string(editor_theme_previews[index]);
			auto* control = preferences->GetControl(name);
			Require(FindSwatch(control) && control->GetEnabled() && ControlValue(control) == expected[index].GetHexFormatted(),
					"Actual editor color swatch differs from its independent RGB literal");
		}
		if (editor_colors_preview_index == editor_theme_previews.size())
			return true;
		auto const name = "previewValue" + std::to_string(editor_theme_previews[editor_colors_preview_index]);
		if (!EditorThemeAllocated(name.c_str())) {
			Require(!editor_colors_preview_scrolling, "Editor theme preview remained clipped after its actual scroll owner completed a render");
			EditorThemeScrollTo(name.c_str());
			editor_colors_preview_scrolling = true;
			return false;
		}
		auto const rect = preferences->GetControl(name)->GetBoundsComposition()->GetGlobalBounds();
		json::Object preview;
		preview["key"] = EditorThemeKey(editor_colors_preview_index);
		preview["control"] = name;
		preview["value"] = ControlValue(preferences->GetControl(name));
		json::Array bounds;
		for (auto const coordinate : {rect.x1, rect.y1, rect.x2, rect.y2})
			bounds.emplace_back(static_cast<int64_t>(coordinate));
		preview["bounds"] = std::move(bounds);
		preview["rendered_frame"] = static_cast<int64_t>(editor_colors_rendered);
		preview["fully_allocated"] = true;
		editor_colors_preview_observations.emplace_back(std::move(preview));
		++editor_colors_preview_index;
		editor_colors_preview_scrolling = false;
		return editor_colors_preview_index == editor_theme_previews.size();
	}

	void EditorThemeRenderBoundary() {
		editor_colors_render_boundary = editor_colors_rendered;
		editor_colors_owner_render_boundary = editor_colors_owner_rendered;
		editor_colors_preview_index = 0;
		editor_colors_preview_scrolling = false;
		editor_colors_preview_observations.clear();
		editor_colors_window->GetNativeWindow()->RedrawContent();
		owner.GetNativeWindow()->RedrawContent();
	}

	void EditorThemeAssertState(bool committed) {
		auto expected = editor_colors_baseline;
		if (committed)
			expected.editor_colors = editor_theme_dark;
		auto const expected_config = committed ? EditorThemeCanonical(ExpectedRestoredEditorTheme(editor_colors_config)) : EditorThemeCanonical(editor_colors_config);
		Require(ReadPreferencesOptions() == expected && EditorThemeCanonical(EditorThemeConfig()) == expected_config,
				"Editor theme transaction changed outside its exact independent fifteen-color palette or unrelated Preferences values");
		if (!committed)
			Require(EditorThemeConfigBytes() == editor_colors_config_bytes, "Pending, cancelled or read-only editor theme transaction rewrote the complete configuration bytes");
		else
			for (std::size_t index = 0; index < editor_theme_keys.size(); ++index)
				Require(OPT_GET(EditorThemeKey(index))->GetColor() == editor_theme_dark[index] && OPT_GET(EditorThemeKey(index))->IsDefault(),
						"Committed editor colors or active host default identities differ from independent RGB literals");
		editor_colors_owner_check();
		auto const live = EditorThemeLivePalette(expected.editor_colors);
		if (!committed)
			Require(EditorThemeCanonical(live) == editor_colors_live_baseline, "Pending or cancelled editor theme restore changed the actual live editor palette");
	}

	void EditorThemeSnapshot(char const *stage, bool committed) {
		EditorThemeAssertState(committed);
		auto const palette = ReadPreferencesOptions().editor_colors;
		auto snapshot = EditorThemeLivePalette(palette);
		auto const prefix = "editor-colors-" + std::to_string(editor_colors_cycle) + "-" + stage;
		auto const owner_image = prefix + "-owner.bmp";
		CaptureWindow(owner, owner_image);
		snapshot["owner_image"] = owner_image;
		if (preferences->IsOpen() && editor_colors_window->GetOpening()) {
			auto const preferences_image = prefix + "-preferences.bmp";
			CaptureWindow(*editor_colors_window, preferences_image);
			snapshot["preferences_image"] = preferences_image;
		}
		Require(std::chrono::steady_clock::now() < editor_colors_deadline, "Editor theme capture exceeded its non-resetting total scenario deadline");
		EditorThemeAssertState(committed);
		snapshot["stage"] = stage;
		snapshot["cycle"] = int64_t{editor_colors_cycle};
		snapshot["revision"] = static_cast<int64_t>(document.Revision());
		snapshot["committed_revision"] = static_cast<int64_t>(document.CommittedRevision());
		snapshot["active_row"] = int64_t{document.ActiveRow()};
		snapshot["row_count"] = int64_t{document.RowCount()};
		snapshot["timing_draft"] = editor->HasDraft();
		snapshot["timing_start"] = int64_t{editor->GetTimingRange()->first};
		snapshot["timing_end"] = int64_t{editor->GetTimingRange()->second};
		snapshot["closed_transactions"] = int64_t{editor_colors_closed};
		snapshot["rendered_frames"] = static_cast<int64_t>(editor_colors_rendered);
		snapshot["owner_rendered_frames"] = static_cast<int64_t>(editor_colors_owner_rendered);
		snapshot["previews"] = EditorThemeClone(editor_colors_preview_observations);
		json::Array colors;
		for (auto const& color : palette) {
			json::Array components;
			for (auto const component : {color.r, color.g, color.b, color.a})
				components.emplace_back(static_cast<int64_t>(component));
			colors.emplace_back(std::move(components));
		}
		snapshot["live_palette"] = std::move(colors);
		editor_colors_snapshots.emplace_back(std::move(snapshot));
		EditorThemeArtifact("editor-colors-lifecycle-snapshots.json", editor_colors_snapshots);
	}

	bool EditorThemeEntryDiagnostic(char const *stage) {
		auto *native = owner.GetNativeWindow();
		auto const command = editor->QueryCommand("app/options");
		auto *toolbar = editor->GetCommandButton("app/options");
		Require(toolbar && toolbar == preferences_toolbar, "Editor theme entry lost its actual bound Preferences toolbar identity");
		auto const local_blocked = editor->HasBlockingInteraction();
		auto const commands_blocked = editor->CommandsBlocked();
		bool const ready = native && owner.GetOpening() && native->IsVisible() && native->IsEnabled() && owner.GetEnabled() &&
						   !owner.GetBlockedByModalWindow() && !commands_blocked && command.exists && command.enabled;
		json::Object diagnostic;
		diagnostic["stage"] = stage;
		diagnostic["owner_native_identity"] = static_cast<int64_t>(reinterpret_cast<std::intptr_t>(native));
		diagnostic["owner_opening"] = owner.GetOpening();
		diagnostic["owner_enabled"] = owner.GetEnabled();
		diagnostic["owner_modal_blocked"] = owner.GetBlockedByModalWindow();
		diagnostic["native_visible"] = native && native->IsVisible();
		diagnostic["native_enabled"] = native && native->IsEnabled();
		diagnostic["local_blocked"] = local_blocked;
		diagnostic["commands_blocked"] = commands_blocked;
		if (!local_blocked)
			diagnostic["external_blocked"] = commands_blocked;
		else
			diagnostic["external_blocked"] = json::Null{};
		diagnostic["command_exists"] = command.exists;
		diagnostic["command_enabled"] = command.enabled;
		diagnostic["toolbar_exists"] = toolbar != nullptr;
		if (toolbar)
			diagnostic["toolbar_enabled"] = toolbar->GetEnabled();
		diagnostic["toolbar_visible"] = toolbar->GetBoundsComposition()->GetEventuallyVisible();
		diagnostic["toolbar_visually_enabled"] = toolbar->GetVisuallyEnabled();
		diagnostic["automation_initialized"] = workspace->IsAutomationInitialized();
		diagnostic["reported_error"] = error;
		diagnostic["dispatch_count"] = int64_t{editor_colors_command_dispatches};
		diagnostic["entry_ready"] = ready;
		auto const canonical = EditorThemeCanonical(diagnostic);
		if (canonical != editor_colors_last_entry) {
			editor_colors_last_entry = canonical;
			EditorThemeArtifact("editor-colors-entry-diagnostic.json", diagnostic);
			auto const artifact = "editor-colors-entry-" + std::string(stage) + "-diagnostic.json";
			EditorThemeArtifact(artifact.c_str(), diagnostic);
		}
		return ready;
	}

	json::Object EditorThemeResult(char const *status) {
		json::Object result;
		result["status"] = status;
		result["case_id"] = "PreferencesEditorThemeRestoreStagesCancelApplyAndReopen";
		result["case_ids"] = EditorThemeClone(editor_colors_cases);
		result["phase"] = editor_colors_phase;
		result["palette"] = editor_colors_palette;
		result["step"] = int64_t{editor_colors_step};
		result["cycle"] = int64_t{editor_colors_cycle};
		result["closed_transactions"] = int64_t{editor_colors_closed};
		result["rendered_frames"] = static_cast<int64_t>(editor_colors_rendered);
		result["owner_rendered_frames"] = static_cast<int64_t>(editor_colors_owner_rendered);
		result["physical_mouse_acceptance"] = false;
		result["button_dispatch"] = "bound-control-clicked-event";
		result["native_close_dispatch"] = "INativeWindow::Hide(true)/WM_CLOSE";
		result["total_timeout_seconds"] = int64_t{45};
		result["command_dispatches"] = int64_t{editor_colors_command_dispatches};
		result["snapshots"] = EditorThemeClone(editor_colors_snapshots);
		return result;
	}

	void EditorThemeRestoreStagesCancelApplyAndReopen() {
		if (editor_colors_step == 5)
			return;
		if (!EditorThemeOwnerReady(std::chrono::seconds(45)))
			return;
		if (editor_colors_step == 0) {
			std::ifstream("editor-colors-phase.txt") >> editor_colors_phase;
			std::ifstream("editor-colors-palette.txt") >> editor_colors_palette;
			Require(editor_colors_phase == "cancel" || editor_colors_phase == "apply" || editor_colors_phase == "ok" || editor_colors_phase == "restart", "Editor theme self-check requires an explicit lifecycle phase");
			Require(editor_colors_palette == "legacy" || editor_colors_palette == "partial" || editor_colors_palette == "partial-rgb" || editor_colors_palette == "dark", "Editor theme self-check requires an independent input palette partition");
			Require(editor_colors_phase == "restart" || editor_colors_palette != "dark", "Restore lifecycle must begin from a non-restored existing palette");
			auto expected = editor_colors_palette == "legacy" ? editor_theme_legacy : editor_colors_palette == "partial" || editor_colors_palette == "partial-rgb" ? editor_theme_partial
																																								   : editor_theme_dark;
			if (editor_colors_palette == "partial-rgb")
				for (auto& color : expected)
					color.a = 0;
			Require(ReadPreferencesOptions().editor_colors == expected, "Editor theme process did not preserve the externally seeded independent RGB and alpha palette");
			editor_colors_baseline = ReadPreferencesOptions();
			editor_colors_config = EditorThemeConfig();
			editor_colors_config_bytes = EditorThemeConfigBytes();
			EditorThemeArtifact("editor-colors-before-config.json", editor_colors_config);
			document.New();
			constexpr auto representative_ass = "{\\pos(120,240)\\c&H33AAFF&}Theme Ω😀\\Nsecond line";
			Require(document.ApplyText(representative_ass), "Editor theme fixture did not create representative ASS content and history");
			document.SaveAs("editor-colors-owner.ass");
			Require(document.Path() == agi::fs::path("editor-colors-owner.ass") && document.CanSave() && !document.IsModified(), "Editor theme owner checkpoint did not complete its explicit save");
			SubtitleDocument saved;
			saved.Load("editor-colors-owner.ass");
			Require(saved.ActiveText() == document.ActiveText() && saved.RowCount() == document.RowCount() && !saved.IsModified(), "Editor theme checkpoint artifact did not retain the complete saved source");
			editor->RefreshAfterAutomation();
			Require(SubtitleDocument::NormalizeBodyText(Narrow(editor->GetTextEditor()->GetText())) == representative_ass && document.ActiveText() == representative_ass,
					"Editor theme fixture did not project its complete representative ASS literal into the actual body owner");
			Require(editor->SetTimingDraft(1234, 5678) && editor->HasDraft(), "Editor theme fixture did not stage an independent timing draft");
			auto *body = editor->GetTextEditor();
			editor_colors_owner_check = [this, body, native = owner.GetNativeWindow(), source = document.ActiveText(),
										 revision = document.Revision(), committed = document.CommittedRevision(), selected = document.SelectedRows(),
										 active = document.ActiveRow(), anchor = document.AnchorRow(), row_id = document.ActiveLine()->Id,
										 rows = document.RowCount(), text = body->GetText(), undo = document.CanUndo(), redo = document.CanRedo(),
										 caret_begin = body->GetCaretBegin(), caret_end = body->GetCaretEnd(), start = editor->GetStartEditor()->GetText(),
										 end = editor->GetEndEditor()->GetText(), timing = document.TimingRange(document.ActiveRow())] {
				Require(owner.GetNativeWindow() == native && editor->GetTextEditor() == body && document.ActiveText() == source &&
							document.Revision() == revision && document.CommittedRevision() == committed && document.SelectedRows() == selected &&
							document.ActiveRow() == active && document.AnchorRow() == anchor && document.ActiveLine()->Id == row_id && document.RowCount() == rows &&
							!document.IsModified() && document.CanUndo() == undo && document.CanRedo() == redo && body->GetText() == text &&
							!body->CanUndo() && !body->CanRedo() && body->GetCaretBegin() == caret_begin && body->GetCaretEnd() == caret_end &&
							editor->HasDraft() && editor->GetTimingRange() == std::pair<std::int64_t, std::int64_t>{1234, 5678} &&
							editor->GetStartEditor()->GetText() == start && editor->GetEndEditor()->GetText() == end && document.TimingRange(active) == timing,
						"Editor theme transaction changed its external window, ASS source, row identity, selection, timing draft or single history owner");
			};
			editor_colors_live_baseline = EditorThemeCanonical(EditorThemeLivePalette(expected));
			editor_colors_step = 6;
		}
		editor_colors_owner_check();
		if (editor_colors_step == 6) {
			auto const ready = EditorThemeEntryDiagnostic("waiting-for-entry");
			Require(error.empty(), error.c_str());
			if (!ready)
				return;
			++editor_colors_command_dispatches;
			EditorThemeEntryDiagnostic("before-command");
			editor->ExecuteCommand("app/options");
			EditorThemeEntryDiagnostic("after-command");
			Require(error.empty(), error.c_str());
			preferences = editor->GetPreferencesDialog();
			Require(preferences && preferences->IsOpen(), "Editor theme command did not open the real Preferences owner");
			editor_colors_window = preferences->GetWindow();
			editor_colors_window->WindowClosed.AttachLambda([this](auto *, auto&) {
				++editor_colors_closed;
				GetApplication()->InvokeInMainThread(nullptr, [this] { ++editor_colors_closed_queued; });
			});
			auto observe_render = [](GuiWindow& window, std::function<void()> rendered) {
				auto element = Ptr<elements::GuiDirect2DElement>(elements::GuiDirect2DElement::Create());
				element->Rendering.AttachLambda([rendered = std::move(rendered)](auto *, auto&) { rendered(); });
				auto observer = std::make_unique<GuiBoundsComposition>();
				observer->SetAlignmentToParent(Margin(0, 0, 0, 0));
				observer->SetOwnedElement(element);
				Require(window.GetContainerComposition()->AddChild(observer.get()), "Editor theme render observer could not attach to its actual window owner");
				observer.release();
			};
			observe_render(*editor_colors_window, [this] { ++editor_colors_rendered; });
			observe_render(owner, [this] { ++editor_colors_owner_rendered; });
			EditorThemeRenderBoundary();
			editor_colors_step = 1;
			return;
		}
		auto const final_cycle = editor_colors_phase == "apply" ? 3 : editor_colors_phase == "cancel" ? 2
																									  : 1;
		auto const committed = (editor_colors_phase == "apply" && editor_colors_cycle == 3) || (editor_colors_phase == "ok" && editor_colors_cycle == 1) || editor_colors_step == 3;
		auto click = [this](char const *name) {
			auto *button = dynamic_cast<GuiButton *>(preferences->GetControl(name));
			Require(button && button->GetEnabled() && EditorThemeAllocated(name), "Editor theme self-check requires the actual enabled and fully allocated Preferences button");
			GuiEventArgs event(button->GetBoundsComposition());
			button->Clicked.Execute(event);
		};
		if (editor_colors_step == 4) {
			auto const expected_closed = editor_colors_cycle + 1;
			if (editor_colors_closed_queued < expected_closed)
				return;
			Require(editor_colors_closed == expected_closed && editor_colors_closed_queued == expected_closed && !preferences->IsOpen() &&
						!editor_colors_window->GetOpening() && owner.GetEnabled() && !owner.GetBlockedByModalWindow(),
					"Editor theme close did not complete its public WindowClosed and queued modal-owner transaction exactly once");
			auto const persisted = committed || (editor_colors_phase == "apply" && editor_colors_cycle == 2) || (editor_colors_phase == "ok" && editor_colors_cycle == 0);
			EditorThemeAssertState(persisted);
			if ((editor_colors_phase == "apply" || editor_colors_phase == "cancel") && editor_colors_cycle < 2) {
				editor_colors_cases.emplace_back(editor_colors_cycle == 0 ? "PreferencesEditorThemeRestorePendingCancelPreservesProfile" : "PreferencesEditorThemeRestoreNativeClosePreservesProfile");
				EditorThemeSnapshot(editor_colors_cycle == 0 ? "cancelled" : "native-closed", false);
			}
			if (editor_colors_cycle == final_cycle) {
				editor_colors_cases.emplace_back(editor_colors_phase == "apply" ? "PreferencesEditorThemeRestoreApplyCancelAndReopen" : editor_colors_phase == "ok"   ? "PreferencesEditorThemeRestoreOkAndReopen"
																																	: editor_colors_phase == "cancel" ? "PreferencesEditorThemeCancelReopenPreservesProfile"
																																									  : "PreferencesEditorThemeRestartReadOnlyPreservesProfile");
				EditorThemeArtifact("editor-colors-after-config.json", EditorThemeConfig());
				EditorThemeArtifact("editor-colors-selfcheck-result.json", EditorThemeResult("passed"));
				editor_colors_owner_check();
				editor->DiscardTiming();
				Require(!editor->HasDraft() && !document.IsModified(), "Editor theme fixture could not retire its own uncommitted timing draft before normal exit");
				editor_colors_step = 5;
				owner.Close();
				return;
			}
			++editor_colors_cycle;
			Require(error.empty(), error.c_str());
			++editor_colors_command_dispatches;
			editor->ExecuteCommand("app/options");
			Require(error.empty(), error.c_str());
			Require(editor->GetPreferencesDialog() == preferences && preferences->GetWindow() == editor_colors_window, "Reopening editor colors replaced the Preferences window identity");
			EditorThemeRenderBoundary();
			editor_colors_step = 1;
			return;
		}
		if (editor_colors_rendered <= editor_colors_render_boundary || editor_colors_owner_rendered <= editor_colors_owner_render_boundary)
			return;
		Require(preferences->IsOpen() && editor_colors_window->GetOpening() && editor_colors_window->GetNativeWindow()->IsVisible() &&
					editor_colors_window->GetNativeWindow()->GetParent() == owner.GetNativeWindow(),
				"Rendered editor color Preferences belongs to a different or hidden native owner");
		if (preferences->SelectedPage() != 7) {
			auto *pages = preferences->GetPageTree();
			for (vint index = 0; index < pages->GetItemProvider()->Count(); ++index) {
				auto node = pages->GetNodeItemView()->RequestNode(index);
				auto data = pages->Nodes()->GetTreeViewData(node.Obj());
				if (vl::reflection::description::UnboxValue<vint>(data->tag) == 7) {
					pages->SetSelected(index, true);
					break;
				}
			}
			Require(preferences->SelectedPage() == 7, "Editor color self-check could not select the actual Colors page");
			EditorThemeRenderBoundary();
			return;
		}
		auto const& expected_preview = editor_colors_step == 2 || committed ? editor_theme_dark : editor_colors_baseline.editor_colors;
		if (!EditorThemePreviewReady(expected_preview))
			return;
		if (editor_colors_step == 1) {
			EditorThemeAssertState(committed);
			Require(!preferences->GetControl("apply")->GetEnabled(), "Reopened editor colors retained a cancelled or already committed pending draft");
			if (editor_colors_cycle == final_cycle || editor_colors_phase == "restart") {
				EditorThemeSnapshot(editor_colors_cycle ? "reopened" : "restart-read-only", committed);
				EditorThemeArtifact("editor-colors-reopened-config.json", EditorThemeConfig());
				click("cancel");
				editor_colors_step = 4;
				return;
			}
			if (!EditorThemeAllocated("restoreEditorColors")) {
				Require(!editor_colors_preview_scrolling, "Rendered Restore Editor Theme Colors remained clipped after its actual scroll owner rendered");
				EditorThemeScrollTo("restoreEditorColors");
				editor_colors_preview_scrolling = true;
				return;
			}
			EditorThemeSnapshot(editor_colors_cycle ? "reopened-baseline" : "baseline", false);
			click("restoreEditorColors");
			Require(preferences->GetControl("apply")->GetEnabled(), "Staging restored editor colors did not enable real Apply");
			EditorThemeAssertState(false);
			EditorThemeRenderBoundary();
			editor_colors_step = 2;
			return;
		}
		if (editor_colors_step == 2) {
			EditorThemeAssertState(false);
			bool const native_close = (editor_colors_phase == "apply" || editor_colors_phase == "cancel") && editor_colors_cycle == 1;
			bool const accept = editor_colors_phase == "ok";
			bool const apply = editor_colors_phase == "apply" && editor_colors_cycle == 2;
			EditorThemeSnapshot(native_close ? "pending-native-close" : accept ? "pending-ok"
																	: apply    ? "pending-apply"
																			   : "pending-cancel",
								false);
			EditorThemeArtifact(native_close ? "editor-colors-pending-native-close-config.json" : accept ? "editor-colors-pending-ok-config.json"
																							  : apply    ? "editor-colors-pending-apply-config.json"
																										 : "editor-colors-pending-cancel-config.json",
								EditorThemeConfig());
			if (apply) {
				click("apply");
				EditorThemeAssertState(true);
				Require(preferences->IsOpen() && !preferences->GetControl("apply")->GetEnabled(), "Apply did not retain a clean open Preferences transaction");
				EditorThemeRenderBoundary();
				editor_colors_step = 3;
				return;
			}
			if (native_close)
				editor_colors_window->GetNativeWindow()->Hide(true);
			else
				click(accept ? "accept" : "cancel");
			if (accept) {
				EditorThemeAssertState(true);
				EditorThemeArtifact("editor-colors-accepted-config.json", EditorThemeConfig());
			}
			editor_colors_step = 4;
			return;
		}
		Require(editor_colors_step == 3 && preferences->IsOpen() && !preferences->GetControl("apply")->GetEnabled(), "Applied editor theme transaction lost its clean open baseline");
		EditorThemeSnapshot("applied", true);
		EditorThemeArtifact("editor-colors-applied-config.json", EditorThemeConfig());
		click("cancel");
		editor_colors_step = 4;
	}

	json::Object EndpointPreferencesResult(char const *status) {
		json::Object result;
		result["status"] = status;
		result["case_id"] = "PreferencesDrawingEndpointUnderlineTransactions";
		result["case_ids"] = EditorThemeClone(editor_colors_cases);
		result["deadline_seconds"] = int64_t{180};
		result["cleanup_seconds"] = int64_t{20};
		result["closed_transactions"] = int64_t{editor_colors_closed};
		result["accepted"] = OPT_GET("Colour/Subtitle/Syntax/Underline/Drawing Endpoint")->GetBool();
		result["config"] = EditorThemeConfig();
		return result;
	}

	bool EditorThemeOwnerReady(std::chrono::seconds timeout) {
		auto const now = std::chrono::steady_clock::now();
		if (editor_colors_deadline == std::chrono::steady_clock::time_point{})
			editor_colors_deadline = now + timeout;
		Require(now < editor_colors_deadline, "Editor appearance self-check exceeded its total deadline");
		Require(error.empty(), error.c_str());
		// Startup Automation runs a nested message loop while loading scripts for the current document.
		return workspace->IsAutomationInitialized();
	}

	void DrawingEndpointUnderlineTransactions() {
		constexpr auto key = "Colour/Subtitle/Syntax/Underline/Drawing Endpoint";
		if (editor_colors_step == 5)
			return;
		if (!EditorThemeOwnerReady(std::chrono::seconds(180)))
			return;
		if (editor_colors_step == 0) {
			OPT_SET(key)->SetBool(true);
			auto const enabled = ReadPreferencesOptions();
			OPT_SET(key)->SetBool(false);
			auto const disabled = ReadPreferencesOptions();
			Require(enabled != disabled, "Preferences typed baseline omits the existing drawing endpoint underline bool");
			WritePreferencesOptions(enabled);
			Require(OPT_GET(key)->GetBool(), "Preferences typed writer did not publish the enabled endpoint bool");
			WritePreferencesOptions(disabled);
			Require(!OPT_GET(key)->GetBool(), "Preferences typed writer did not publish the disabled endpoint bool");
			editor_colors_cases.emplace_back("PreferencesDrawingEndpointTypedReadWrite");
			editor_colors_baseline = disabled;
			editor_colors_config = EditorThemeConfig();
			editor_colors_config_bytes = EditorThemeConfigBytes();
			document.New();
			Require(document.ApplyText("你😀{\\p1}m 0 0 b 10 20 30 40 50 60{\\p0}尾"), "Endpoint Preferences fixture could not create its independent ASS literal");
			document.SaveAs("endpoint-preferences-owner.ass");
			editor->RefreshAfterAutomation();
			Require(editor->SetTimingDraft(1234, 5678), "Endpoint Preferences fixture could not establish its independent timing draft");
			auto *body = editor->GetTextEditor();
			body->SetCaret(TextPos(0, 33), TextPos(0, 28));
			editor_colors_owner_check = [this, body, source = document.ActiveText(), revision = document.Revision(),
										 committed = document.CommittedRevision(), selected = document.SelectedRows(), active = document.ActiveRow(),
										 row_id = document.ActiveLine()->Id, undo = document.CanUndo(), redo = document.CanRedo(), text = body->GetText()] {
				Require(editor->GetTextEditor() == body && document.ActiveText() == source && document.Revision() == revision &&
							document.CommittedRevision() == committed && document.SelectedRows() == selected && document.ActiveRow() == active &&
							document.ActiveLine()->Id == row_id && !document.IsModified() && document.CanUndo() == undo && document.CanRedo() == redo &&
							body->GetText() == text && body->GetCaretBegin() == TextPos(0, 33) && body->GetCaretEnd() == TextPos(0, 28) &&
							!body->CanUndo() && !body->CanRedo() && editor->HasDraft() &&
							editor->GetTimingRange() == std::pair<std::int64_t, std::int64_t>{1234, 5678},
						"Endpoint Preferences changed source, row identity, reverse selection, pending timing or global history");
			};
			editor_colors_step = 6;
		}
		editor_colors_owner_check();
		auto const accepted = endpoint_accepted;
		auto expected_config = EditorThemeClone(editor_colors_config);
		auto& colour = static_cast<json::Object&>(expected_config)["Colour"];
		auto& subtitle = static_cast<json::Object&>(colour)["Subtitle"];
		auto& syntax = static_cast<json::Object&>(subtitle)["Syntax"];
		static_cast<json::Object&>(static_cast<json::Object&>(syntax)["Underline"])["Drawing Endpoint"] = accepted;
		auto assert_accepted = [&] {
			Require(OPT_GET(key)->GetBool() == accepted && ReadPreferencesOptions().editor_colors == editor_colors_baseline.editor_colors &&
						EditorThemeCanonical(EditorThemeConfig()) == EditorThemeCanonical(expected_config),
					"Endpoint Preferences changed an unaccepted value, the palette or unrelated complete configuration");
			if (editor_colors_cycle == 0)
				Require(EditorThemeConfigBytes() == editor_colors_config_bytes, "Pending or cancelled endpoint Preferences rewrote the complete configuration bytes");
		};
		auto click = [this](char const *name) {
			auto *button = dynamic_cast<GuiButton *>(preferences->GetControl(name));
			Require(button && button->GetVisuallyEnabled() && EditorThemeAllocated(name), "Endpoint Preferences requires its actual enabled and allocated button");
			GuiEventArgs event(button->GetBoundsComposition());
			button->Clicked.Execute(event);
		};
		if (editor_colors_step == 4) {
			if (editor_colors_closed_queued < editor_colors_cycle + 1)
				return;
			Require(editor_colors_closed == editor_colors_cycle + 1 && editor_colors_closed_queued == editor_colors_cycle + 1 &&
						!preferences->IsOpen() && !editor_colors_window->GetOpening() && owner.GetEnabled() && !owner.GetBlockedByModalWindow(),
					"Endpoint Preferences close did not complete its exact modal-owner transaction");
			assert_accepted();
			if (editor_colors_cycle == 3) {
				ResetPreferencesOptions();
				Require(OPT_GET(key)->GetBool(), "Global Preferences Restore did not reset the existing endpoint bool to its true default");
				editor_colors_cases.emplace_back("PreferencesDrawingEndpointGlobalRestoreResetsBool");
				EditorThemeArtifact("endpoint-preferences-result.json", EndpointPreferencesResult("passed"));
				editor->DiscardTiming();
				editor_colors_step = 5;
				owner.Close();
				return;
			}
			++editor_colors_cycle;
			editor_colors_step = 6;
		}
		if (editor_colors_step == 6) {
			auto const command = editor->QueryCommand("app/options");
			if (!owner.GetOpening() || !owner.GetNativeWindow()->IsVisible() || !owner.GetEnabled() || owner.GetBlockedByModalWindow() || !command.enabled)
				return;
			editor->ExecuteCommand("app/options");
			preferences = editor->GetPreferencesDialog();
			Require(preferences && preferences->IsOpen(), "Endpoint Preferences command did not open its real dialog");
			editor_colors_window = preferences->GetWindow();
			if (editor_colors_cycle == 0) {
				editor_colors_window->WindowClosed.AttachLambda([this](auto *, auto&) {
					++editor_colors_closed;
					GetApplication()->InvokeInMainThread(nullptr, [this] { ++editor_colors_closed_queued; });
				});
				auto element = Ptr<elements::GuiDirect2DElement>(elements::GuiDirect2DElement::Create());
				element->Rendering.AttachLambda([this](auto *, auto&) { ++editor_colors_rendered; });
				auto observer = std::make_unique<GuiBoundsComposition>();
				observer->SetAlignmentToParent(Margin(0, 0, 0, 0));
				observer->SetOwnedElement(element);
				Require(editor_colors_window->GetContainerComposition()->AddChild(observer.get()), "Endpoint Preferences could not observe its actual rendered dialog");
				observer.release();
			}
			EditorThemeRenderBoundary();
			editor_colors_preview_scrolling = false;
			editor_colors_preview_index = 0;
			editor_colors_step = 1;
			return;
		}
		Require(preferences->IsOpen() && editor_colors_window->GetOpening() && editor_colors_window->GetNativeWindow()->IsVisible() &&
					editor_colors_window->GetNativeWindow()->GetParent() == owner.GetNativeWindow(),
				"Endpoint Preferences lost its actual native owner");
		if (editor_colors_rendered <= editor_colors_render_boundary)
			return;
		if (preferences->SelectedPage() != 7) {
			auto *pages = preferences->GetPageTree();
			for (vint index = 0; index < pages->GetItemProvider()->Count(); ++index) {
				auto node = pages->GetNodeItemView()->RequestNode(index);
				auto data = pages->Nodes()->GetTreeViewData(node.Obj());
				if (vl::reflection::description::UnboxValue<vint>(data->tag) == 7) {
					pages->SetSelected(index, true);
					break;
				}
			}
			EditorThemeRenderBoundary();
			return;
		}
		auto *checkbox = dynamic_cast<GuiSelectableButton *>(preferences->GetControl("drawingEndpointUnderline"));
		Require(checkbox && checkbox->GetVisuallyEnabled(), "Endpoint Preferences lacks its enabled bound checkbox");
		if (editor_colors_step == 1 && !EditorThemeAllocated("drawingEndpointUnderline")) {
			Require(!editor_colors_preview_scrolling, "Endpoint checkbox remained clipped after scrolling its actual Colors owner");
			EditorThemeScrollTo("drawingEndpointUnderline");
			editor_colors_preview_scrolling = true;
			return;
		}
		if (editor_colors_step == 2) {
			Require(!checkbox->GetSelected() && OPT_GET(key)->GetBool(), "Pending endpoint draft was lost before dedicated palette Restore");
			if (!EditorThemeAllocated("restoreEditorColors")) {
				Require(!editor_colors_preview_scrolling, "Dedicated palette Restore remained clipped after scrolling its actual Colors owner");
				EditorThemeScrollTo("restoreEditorColors");
				editor_colors_preview_scrolling = true;
				return;
			}
			click("restoreEditorColors");
			Require(!checkbox->GetSelected() && OPT_GET(key)->GetBool() && preferences->GetControl("apply")->GetEnabled(),
					"Dedicated palette Restore reset or accepted the non-color endpoint bool");
			EditorThemeRenderBoundary();
			editor_colors_step = 3;
			return;
		}
		if (editor_colors_step == 3) {
			Require(!checkbox->GetSelected() && OPT_GET(key)->GetBool(), "Dedicated theme Restore altered the pending or accepted endpoint bool");
			if (!EditorThemePreviewReady(editor_theme_dark))
				return;
			assert_accepted();
			editor_colors_cases.emplace_back("PreferencesDrawingEndpointPaletteRestoreKeepsBool");
			click("cancel");
			editor_colors_step = 4;
			return;
		}
		Require(editor_colors_step == 1 && checkbox->GetSelected() == accepted && !preferences->GetControl("apply")->GetEnabled(),
				"Reopened endpoint Preferences did not load its exact accepted baseline");
		assert_accepted();
		if (editor_colors_cycle == 3) {
			editor_colors_cases.emplace_back("PreferencesDrawingEndpointOkAndReopen");
			click("cancel");
			editor_colors_step = 4;
			return;
		}
		checkbox->SetSelected(!accepted);
		Require(preferences->GetControl("apply")->GetEnabled() && OPT_GET(key)->GetBool() == accepted,
				"Pending endpoint checkbox did not stay local to Preferences");
		assert_accepted();
		if (editor_colors_cycle == 0) {
			editor_colors_cases.emplace_back("PreferencesDrawingEndpointPendingCancelPreservesProfile");
			click("cancel");
			editor_colors_step = 4;
			return;
		}
		click(editor_colors_cycle == 1 ? "apply" : "accept");
		Require(OPT_GET(key)->GetBool() == !accepted, "Accepting Preferences did not publish the pending endpoint bool");
		endpoint_accepted = !accepted;
		if (editor_colors_cycle == 2) {
			editor_colors_step = 4;
			return;
		}
		Require(preferences->IsOpen() && !preferences->GetControl("apply")->GetEnabled(), "Endpoint Apply did not keep a clean open baseline");
		editor_colors_cases.emplace_back("PreferencesDrawingEndpointApplyKeepsOpenBaseline");
		checkbox->SetSelected(false);
		editor_colors_preview_scrolling = false;
		editor_colors_step = 2;
	}

	public:
	void GlobalTimer() override {
		if (!running || editor_colors_advancing)
			return;
		// Document adoption, modal commands and captures can pump the native timer before this step finishes.
		editor_colors_advancing = endpoint_underline_mode || editor_colors_mode;
		auto finish_step = agi::make_scope_exit([this] { editor_colors_advancing = false; });
		try {
			if (endpoint_underline_mode)
				DrawingEndpointUnderlineTransactions();
			else if (editor_colors_mode)
				EditorThemeRestoreStagesCancelApplyAndReopen();
			else
				Observe();
		}
		catch (...) {
			error = FixtureFailureText(std::current_exception());
			std::ofstream("fixture-result.txt") << "STATUS failed\n"
												<< error;
			if (editor_colors_advancing) {
				running = false;
				auto result = endpoint_underline_mode ? EndpointPreferencesResult("failed") : EditorThemeResult("failed");
				result["detail"] = error;
				EditorThemeArtifact(endpoint_underline_mode ? "endpoint-preferences-result.json" : "editor-colors-selfcheck-result.json", result);
				workspace.reset();
				editor = nullptr;
				preferences = nullptr;
				owner.Close();
			}
		}
	}
	void Run() {
		if (backend_locale_mode)
			backend_locale_saved = GetApplication()->GetLocale();
		if (std::filesystem::exists("audio-seconds-mode.txt")) {
			// Public view clamping makes same-pixel dense seconds unreachable at
			// ordinary device scales. Exercise the shared projection contract here,
			// without falsifying provider duration or weakening the native clamp.
			auto const dense = BuildAudioSecondsColumns(123, 2000123, 37);
			Require(dense.size() == 37, "Dense seconds must deduplicate to every one of 37 device columns");
			for (int x = 0; x < 37; ++x)
				Require(dense[static_cast<std::size_t>(x)] == x, "Dense seconds contain a missing, duplicate or unordered device column");
			Require(BuildAudioSecondsColumns(1000, 4000, 12) == std::vector<int>({0, 4, 8}), "Seconds must include exact start and exclude exact end");
			Require(BuildAudioSecondsColumns(123, 3123, 12) == std::vector<int>({3, 7, 11}), "Noninteger seconds start must use absolute whole-second positions");
			Require(BuildAudioSecondsColumns(990, 1010, 12) == std::vector<int>({6}), "Short viewport must retain the single visible whole second");
			Require(BuildAudioSecondsColumns(1001, 1999, 12).empty(), "Subsecond viewport without a boundary must remain empty");
		}
		owner_keys.on_key_down = [this](NativeWindowKeyInfo const& info) {
			if (std::filesystem::exists("audio-display-mode.txt") && info.ctrl && info.shift && !info.alt &&
				(info.code == VKEY::KEY_F4 || info.code == VKEY::KEY_F5 || info.code == VKEY::KEY_F6 || info.code == VKEY::KEY_F7)) {
				auto const& view = workspace->Audio().Waveform().Snapshot();
				audio_viewport_before_start = view.viewport_start_ms;
				audio_viewport_before_end = view.viewport_end_ms;
			}
		};
		std::filesystem::create_directories("profile/local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = CreateUiTimerHost([this](auto const& failure) { error = FixtureFailureText(failure); });
		options.initialize_commands = false;
		options.initialize_ui_locale = true;
		options.locale_host = BuildGacuiRuntimeLocaleHost();
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		if (layout_matrix_mode) {
			std::ifstream("ui-font-scale.txt") >> preferences_ui_font_scale;
			Require(preferences_ui_font_scale == 1 || preferences_ui_font_scale == 1.5, "UI layout font scale must be exactly one or one and a half");
		}
		std::ifstream("ui-language.txt") >> requested_ui_language;
		Require(!requested_ui_language.empty(), "Preferences fixture requires an explicit startup language");
		std::string failure;
		options.config_defaults = GacColorDefaultsConfig();
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		InitializeGridColorDefaults();
		startup_ui_language = OPT_GET("App/Language")->GetString();
		backend_locale_saved = GetApplication()->GetLocale();
		if (std::filesystem::exists("advanced-media-mode.txt") || std::filesystem::exists("advanced-provider-mode.txt"))
			perf_trace::InitializeAt("advanced-media-perf", "preferences-native", "audio");
		auto release_font_gate = agi::make_scope_exit([this] { if (font_catalog_source) font_catalog_source->Release(); });
		if (std::filesystem::exists("font-catalog-mode.txt")) {
			font_catalog_source = std::make_shared<GatedFontCatalogSource>();
			font_family_catalog_cache::SetSource(font_catalog_source);
		}
		if (!editor_colors_mode) {
			OPT_SET("Colour/Subtitle/Syntax/Normal")->SetColor(agi::Color{17, 34, 51});
			OPT_SET("Tool/Timing Post Processor/Adjacent Bias")->SetDouble(0.375);
			OPT_SET("Player/Audio/OSS/Device")->SetString("preview-cache");
			config::opt->Flush();
		}
		owner.SetText(L"Automation preferences owner");
		const bool grid_color_mode = std::filesystem::exists("grid-color-mode.txt");
		const int fixture_offset = grid_color_mode ? 140 : 0;
		owner.SetClientSize(Size(1360, grid_color_mode ? 1040 : std::filesystem::exists("video-toolbar-mode.txt")  ? 980
															: std::filesystem::exists("external-changes-mode.txt") ? 950
																												   : 900));
		if ((std::filesystem::exists("hotkeys-mode.txt") || std::filesystem::exists("commands-bar-mode.txt") || std::filesystem::exists("translation-preferences-mode.txt") || std::filesystem::exists("fast-jump-mode.txt") || std::filesystem::exists("character-counter-mode.txt") || std::filesystem::exists("script-resolution-mode.txt")))
			hotkeys = LoadEditorHotkeys("profile/user/hotkey.json", *config::opt);
		else
			hotkeys = std::make_shared<agi::hotkey::Hotkey>(agi::fs::path{"profile/user/hotkey.json"}, R"({})");
		VideoSessionSourceFactory observed_video;
		if (std::filesystem::exists("script-resolution-mode.txt")) {
			observed_video = [this](aegisub::media_open::MediaOpenRequest const& request, agi::BackgroundRunner *runner, std::shared_ptr<agi::SingleChoiceInteractionSink> choices) {
				++resolution_factory_calls;
				std::error_code path_error;
				resolution_factory_exists.store(std::filesystem::exists(request.path, path_error));
				resolution_factory_ready.store(false);
				auto source = VideoProviderFactory::GetProviderWithPreferred(request.path, request.color_matrix, request.preferred_provider.value_or(""), runner, std::move(choices));
				resolution_factory_ready.store(true);
				if (request.path.filename() == "resolution-race.mkv") {
					std::unique_lock lock(resolution_gate_mutex);
					resolution_gate_entered.store(true);
					Require(resolution_gate_changed.wait_for(lock, std::chrono::seconds(5), [this] { return resolution_gate_released.load(); }), "Resolution source gate exceeded its bounded five-second native workflow");
				}
				return source;
			};
		}
		auto release_resolution_gate = agi::make_scope_exit([this] {
			resolution_gate_released.store(true);
			resolution_gate_changed.notify_all();
		});
		if (std::filesystem::exists("advanced-provider-mode.txt")) {
			observed_video = [this](aegisub::media_open::MediaOpenRequest const& request, agi::BackgroundRunner *runner, std::shared_ptr<agi::SingleChoiceInteractionSink> choices) {
				if (!agi::IsNonFilesystemMediaPath(request.path))
					agi::acs::CheckFileRead(request.path);
				auto source = VideoProviderFactory::GetProviderWithPreferred(request.path, request.color_matrix, request.preferred_provider.value_or(""), runner, std::move(choices));
				VideoFrame frame;
				for (int index : {0, 37, 101, source->GetFrameCount() - 1}) {
					Require(index >= 0 && index < source->GetFrameCount(), "Representative provider media must contain every diagnostic frame");
					source->GetFrame(index, frame);
				}
				{
					std::scoped_lock lock(provider_observation_mutex);
					video_observation = source->GetMemoryStats();
				}
				return source;
			};
		}
		AudioSessionSourceFactory observed_source;
		if (std::filesystem::exists("advanced-provider-mode.txt") || std::filesystem::exists("audio-parameters-mode.txt") || std::filesystem::exists("audio-colors-mode.txt") || std::filesystem::exists("audio-overlay-mode.txt")) {
			observed_source = [this](aegisub::media_open::MediaOpenRequest const& request, agi::BackgroundRunner *runner,
									 agi::NotificationSink& notifications, std::shared_ptr<agi::SingleChoiceInteractionSink> choice) {
				if (!config::path)
					throw std::logic_error("Audio opening requires an initialized runtime path service");
				if (!agi::IsNonFilesystemMediaPath(request.path))
					agi::acs::CheckFileRead(request.path);
				++audio_source_creations;
				auto source = GetAudioProvider(request.path, request.preferred_provider.value_or(""), *config::path, runner, notifications, std::move(choice));
				{
					std::scoped_lock lock(provider_observation_mutex);
					provider_observation = source->GetMemoryStats();
					provider_observation_samples = source->GetNumSamples();
#ifdef WITH_FFMS2
					ffms_observation = provider_observation.provider_name.find("FFmpegSource") != std::string::npos ? ObserveFFMSIndex(request.path) : "null";
#endif
				}
				return source;
			};
		}
		AudioSessionPlayerFactory observed_player;
		if (std::filesystem::exists("audio-colors-mode.txt") || std::filesystem::exists("fast-jump-mode.txt"))
			observed_player = [this](agi::AudioProvider *provider) {
				++audio_player_creations;
				return std::make_unique<ColorsSilentPlayer>(provider);
			};
		else if (std::filesystem::exists("audio-parameters-mode.txt") || std::filesystem::exists("audio-overlay-mode.txt"))
			observed_player = [this](agi::AudioProvider *provider) {
				++audio_player_creations;
				return AudioPlayerFactory::GetAudioPlayer(provider);
			};
		std::string discord_endpoint = R"(\\.\pipe\aegisub-discord-e2e-fallback-)" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64());
		if (std::filesystem::exists("discord-endpoint.txt")) {
			std::ifstream endpoint_file("discord-endpoint.txt");
			std::getline(endpoint_file, discord_endpoint);
			std::string const prefix = R"(\\.\pipe\aegisub-discord-e2e-)";
			Require(discord_endpoint.starts_with(prefix) && discord_endpoint.size() == prefix.size() + 32 &&
						std::all_of(discord_endpoint.begin() + prefix.size(), discord_endpoint.end(), [](char value) { return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f'); }),
					"Discord fixture endpoint must be a private GUID pipe");
		}
		owner.EnabledChanged.AttachLambda([this](auto *, auto&) {
			if (!std::filesystem::exists("backup-mode.txt") || !std::filesystem::exists("notification-open-transition.txt") || owner.GetEnabled())
				return;
			std::filesystem::remove("notification-open-transition.txt");
			auto& observed = PreferencesDialogsPlugin::instance->dialogs;
			Require(owner.GetBlockedByModalWindow(), "Notification opening transition requires actual SDK modal blocking");
			for (auto *candidate : GetApplication()->GetWindows())
				Require(candidate == &owner || !candidate->GetModal() || !candidate->GetOpening() || candidate->GetNativeWindow()->GetParent() != owner.GetNativeWindow(),
						"Notification opening transition must precede native child attachment and visibility");
			auto const before = observed.message_generation;
			CreateNotificationSink(owner, activation.GetLifetime())->ShowError("Opening transition", "Original opening-transition error retained");
			Require(observed.message_generation == before, "Disabled opening-transition owner must defer notification");
			++observed.open_transition_attempts;
		});
		workspace = std::make_unique<WorkspaceWindow>(owner, document, loader, CreateFileDialogService(owner, activation.GetLifetime()), CreateInteractionSink(owner, activation.GetLifetime()), [this](auto const& failure) {
			if (std::filesystem::exists("srt-mode.txt")) {
				auto const text = FixtureFailureText(failure);
				if (!std::filesystem::exists("srt-expected-parse-error.txt") || text.find("Parsing SRT: Expected timestamp pair at line 2") == std::string::npos)
					error = text;
				else {
					++srt_expected_errors;
					CreateNotificationSink(owner, activation.GetLifetime())->ShowError("Subtitle open", text);
				}
			}
			else if (std::filesystem::exists("backup-mode.txt")) {
				auto const text = FixtureFailureText(failure);
				std::ofstream("workspace-native-errors.jsonl", std::ios::app)
					<< std::boolalpha << R"({"phase":"workspace-error","owner_enabled":)" << owner.GetEnabled()
					<< R"(,"message":)" << Json(text) << "}\n";
				CreateNotificationSink(owner, activation.GetLifetime())->ShowError("Subtitle open", text);
			}
			else
				error = FixtureFailureText(failure); }, std::move(observed_source), std::move(observed_player), std::move(observed_video), PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, std::shared_ptr<RowClipboard>{}, hotkeys, std::shared_ptr<agi::BackgroundRunnerFactory>{}, std::filesystem::exists("audio-overlay-native-mode.txt") ? AudioDisplayBackend::Legacy : AudioDisplayBackend::Configured, discord_endpoint);
		editor = &workspace->Editor();
		if (std::filesystem::exists("toolbar-mode.txt")) {
			workspace->Audio().Waveform().GetComposition()->GetEventReceiver()->mouseDown.AttachLambda([this](auto *, GuiMouseEventArgs& args) {
				if (args.button == NativeMouseButton::Left)
					ObserveToolbarWaveform(args);
			});
			for (std::size_t i = 0; i < editor->GetMainToolbarButtons().size(); ++i) {
				auto *button = editor->GetMainToolbarButtons()[i].second;
				button->BeforeClicked.AttachLambda([this, i](auto *, auto&) { ++toolbar_before[i]; });
				button->Clicked.AttachLambda([this, i](auto *, auto&) { ++toolbar_clicked[i]; });
			}
		}
		for (auto const& [command, button] : editor->GetMainToolbarButtons())
			if (command == "app/options") {
				preferences_toolbar = button;
				button->BeforeClicked.AttachLambda([this](auto *, auto&) {
					++preferences_toolbar_before;
					std::ofstream("preferences-entry-events.jsonl", std::ios::app) << R"({"entry":"toolbar","phase":"before","count":)" << preferences_toolbar_before << "}\n";
				});
				button->Clicked.AttachLambda([this](auto *, auto&) {
					++preferences_toolbar_clicked;
					std::ofstream("preferences-entry-events.jsonl", std::ios::app) << R"({"entry":"toolbar","phase":"clicked","count":)" << preferences_toolbar_clicked << "}\n";
				});
			}
		Require(preferences_toolbar, "Actual app/options toolbar button unavailable");
		for (auto const& [control, counter] : std::array<std::pair<GuiControl *, int *>, 2>{{{editor->GetTextEditor(), &body_navigation_keys}, {editor->GetGrid(), &grid_navigation_keys}}}) {
			control->GetFocusableComposition()->GetEventReceiver()->keyDown.AttachLambda([counter](auto *, GuiKeyEventArgs& args) {
				if (args.code == VKEY::KEY_UP || args.code == VKEY::KEY_DOWN)
					++*counter;
			});
		}

		document_connections.emplace_back(document.AddContentChangedListener([this] { ++content_events; }));
		document_connections.emplace_back(document.AddActiveLineChangedListener([this] { ++active_events; }));
		document_connections.emplace_back(document.AddSelectedSetChangedListener([this] { ++selected_events; }));
		document_connections.emplace_back(document.AddTextSelectionChangedListener([this] { ++text_selection_events; }));
		auto *workspace_bounds = dynamic_cast<GuiBoundsComposition *>(owner.GetContainerComposition()->Children()[0]);
		Require(workspace_bounds, "Workspace did not publish its root bounds");
		workspace_bounds->SetAlignmentToParent(Margin(0, 0, 0, std::filesystem::exists("video-toolbar-mode.txt") ? 180 : 90));
		int x = 10;
		for (auto name : {"open", "load", "finish"}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(Wide(name));
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(x, 850 + fixture_offset), Size(100, 32)));
			x += 105;
			owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
			commands[name] = button;
		}
		commands["open"]->BeforeClicked.AttachLambda([this](auto *, auto&) {
			++preferences_open_before;
			std::ofstream("preferences-entry-events.jsonl", std::ios::app) << R"({"entry":"fixture","phase":"before","count":)" << preferences_open_before << "}\n";
		});
		commands["open"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("app/options"); });
		commands["open"]->Clicked.AttachLambda([this](auto *, auto&) {
			++preferences_open_clicked;
			std::ofstream("preferences-entry-events.jsonl", std::ios::app) << R"({"entry":"fixture","phase":"clicked","count":)" << preferences_open_clicked << "}\n";
		});
		commands["load"]->Clicked.AttachLambda([this](auto *, auto&) { editor->ExecuteCommand("subtitle/open"); });
		commands["finish"]->Clicked.AttachLambda([this](auto *, auto&) { if (document.HasDocument()) document.SaveAs("final.ass"); owner.Close(); });
		if (std::filesystem::exists("audio-seconds-mode.txt")) {
			std::array<int, 4> const seconds_x{10, 770, 960, 1150};
			std::size_t seconds_index = 0;
			for (auto const& [name, viewport] : std::array<std::pair<char const *, std::pair<std::int64_t, std::int64_t>>, 4>{{{"audioSecondsOffset", {123, 10123}}, {"audioSecondsEndpoints", {1000, 4000}}, {"audioSecondsShort", {990, 1010}}, {"audioSecondsEmpty", {1001, 1999}}}}) {
				auto *button = new GuiButton(theme::ThemeName::Button);
				button->SetText(Wide(name));
				button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(seconds_x[seconds_index++], 810 + fixture_offset), Size(180, 32)));
				owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
				commands[name] = button;
				button->Clicked.AttachLambda([this, viewport](auto *, auto&) { workspace->Audio().Waveform().SetViewport(viewport.first, viewport.second); });
			}
		}
		for (auto const& [name, action] : std::vector<std::pair<char const *, std::function<void()>>>{
				 {"discardDraft", [this] { editor->ExecuteCommand("gacui/edit/discard"); }},
				 {"hotkeyForeignContext", [this] { auto map = hotkeys->GetHotkeyMap(); map.emplace("foreign/preserved", agi::hotkey::Combo("Later foreign context", "foreign/preserved", "Ctrl-F24")); hotkeys->SetHotkeyMap(std::move(map)); }},
				 {"hotkeyAudioBlank", [this] { workspace->MediaCommands().Execute("audio/open/blank"); }}}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(Wide(name));
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(std::filesystem::exists("commands-bar-mode.txt") ? 350 : 1100, fixture_offset + (name == std::string_view{"discardDraft"} ? 850 : name == std::string_view{"hotkeyForeignContext"} ? 810
																																																															: 770)),
																   Size(170, 32)));
			owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
			commands[name] = button;
			if (std::filesystem::exists("toolbar-mode.txt") && name == std::string_view{"hotkeyAudioBlank"}) {
				auto *events = button->GetBoundsComposition()->GetEventReceiver();
				events->mouseDown.AttachLambda([this, button](auto *, GuiMouseEventArgs& args) {
					if (args.button == NativeMouseButton::Left) {
						++toolbar_blank_down;
						ObserveToolbarBlank("down", button, args, &args);
					}
				});
				events->mouseUp.AttachLambda([this, button](auto *, GuiMouseEventArgs& args) {
					if (args.button == NativeMouseButton::Left) {
						++toolbar_blank_up;
						ObserveToolbarBlank("up", button, args, &args);
					}
				});
				button->BeforeClicked.AttachLambda([this, button](auto *, GuiEventArgs& args) {
					++toolbar_blank_before;
					ObserveToolbarBlank("before_clicked", button, args);
				});
				button->Clicked.AttachLambda([this, button](auto *, GuiEventArgs& args) {
					++toolbar_blank_clicked;
					ObserveToolbarBlank("clicked", button, args);
				});
			}
			button->Clicked.AttachLambda([action](auto *, auto&) { action(); });
		}

		if (std::filesystem::exists("audio-playback-mode.txt")) {
			int guard_x = 540;
			for (auto name : {"audioOpeningGuard", "videoOpeningGuard", "audioUnloadedGuard"}) {
				auto *button = new GuiButton(theme::ThemeName::Button);
				button->SetText(Wide(name));
				button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(name == std::string_view{"audioUnloadedGuard"} ? 540 : guard_x, name == std::string_view{"audioUnloadedGuard"} ? 810 : 850), Size(210, 32)));
				guard_x += 220;
				owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
				commands[name] = button;
				button->Clicked.AttachLambda([this, name](auto *, auto&) {
					if (name == std::string_view{"audioUnloadedGuard"}) {
						auto const before = workspace->Audio().Snapshot();
						std::ostringstream evidence;
						evidence << std::boolalpha << R"({"loaded":)" << before.loaded << R"(,"opening":)" << before.opening
								 << R"(,"before_id":)" << before.playback_id << R"(,"commands":[)";
						bool comma = false;
						for (auto command : {"audio/play/selection/before", "audio/play/selection/after", "audio/play/selection/begin", "audio/play/selection/end"}) {
							if (comma)
								evidence << ',';
							comma = true;
							auto const enabled = workspace->MediaCommands().QueryCommand(command).enabled;
							auto const old_id = workspace->Audio().Snapshot().playback_id;
							auto const recognized = workspace->MediaCommands().Execute(command);
							evidence << R"({"command":)" << Json(command) << R"(,"enabled":)" << enabled << R"(,"recognized":)" << recognized
									 << R"(,"before_id":)" << old_id << R"(,"after_id":)" << workspace->Audio().Snapshot().playback_id << '}';
						}
						evidence << R"(],"after_id":)" << workspace->Audio().Snapshot().playback_id << '}';
						audio_unloaded_guard = evidence.str();
						return;
					}
					bool const opening_audio = name == std::string_view{"audioOpeningGuard"};
					if (opening_audio)
						workspace->Audio().Open(workspace->Audio().Snapshot().path);
					else
						workspace->Video().Open(workspace->Video().Snapshot().path);
					auto const audio_before = workspace->Audio().Snapshot();
					auto const video_before = workspace->Video().Snapshot();
					auto const audio_enabled = workspace->MediaCommands().QueryCommand("audio/play/selection/before").enabled;
					auto const step_enabled = workspace->MediaCommands().QueryCommand("video/frame/next").enabled;
					auto const audio_recognized = opening_audio && workspace->MediaCommands().Execute("audio/play/selection/before");
					auto const step_recognized = workspace->MediaCommands().Execute("video/frame/next");
					auto const& audio_after = workspace->Audio().Snapshot();
					auto const& video_after = workspace->Video().Snapshot();
					std::ostringstream evidence;
					evidence << std::boolalpha << R"({"audio_opening":)" << audio_before.opening << R"(,"video_opening":)" << video_before.opening
							 << R"(,"audio_enabled":)" << audio_enabled << R"(,"step_enabled":)" << step_enabled
							 << R"(,"audio_recognized":)" << audio_recognized << R"(,"step_recognized":)" << step_recognized
							 << R"(,"audio_before_id":)" << audio_before.playback_id << R"(,"audio_after_id":)" << audio_after.playback_id
							 << R"(,"video_before_frame":)" << video_before.requested_frame << R"(,"video_after_frame":)" << video_after.requested_frame << '}';
					(opening_audio ? audio_opening_guard : video_opening_guard) = evidence.str();
					std::ofstream("audio-opening-guards.jsonl", std::ios::app) << evidence.str() << '\n';
				});
			}
		}

		if ((std::filesystem::exists("autosave-every-change-mode.txt") || std::filesystem::exists("external-changes-mode.txt") || std::filesystem::exists("srt-mode.txt") || std::filesystem::exists("default-styles-mode.txt") || std::filesystem::exists("audio-parameters-mode.txt"))) {
			int history_x = 940;
			for (auto const& [name, command] : std::array<std::pair<char const *, char const *>, 2>{{{"undo", "edit/undo"}, {"redo", "edit/redo"}}}) {
				auto *button = new GuiButton(theme::ThemeName::Button);
				button->SetText(Wide(name));
				button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(history_x, 850), Size(100, 32)));
				history_x += 105;
				owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
				commands[name] = button;
				button->Clicked.AttachLambda([this, command](auto *, auto&) { editor->ExecuteCommand(command); });
			}
		}

		if (std::filesystem::exists("default-styles-mode.txt")) {
			int index = 0;
			for (auto const& [name, command] : std::array<std::pair<char const *, char const *>, 2>{{{"defaultManager", "tool/style/manager"}, {"srtSaveAs", "subtitle/save/as"}}}) {
				auto *button = new GuiButton(theme::ThemeName::Button);
				button->SetText(Wide(name));
				button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(10 + index * 160, 810), Size(150, 32)));
				++index;
				owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
				commands[name] = button;
				button->Clicked.AttachLambda([this, command](auto *, auto&) { editor->ExecuteCommand(command); });
			}
		}
		if (std::filesystem::exists("visual-appearance-mode.txt") || std::filesystem::exists("video-slider-keyframes-mode.txt") || std::filesystem::exists("default-styles-mode.txt") || std::filesystem::exists("audio-colors-mode.txt") || std::filesystem::exists("audio-seconds-mode.txt") || std::filesystem::exists("grid-color-mode.txt") || std::filesystem::exists("fast-jump-mode.txt") || std::filesystem::exists("character-counter-mode.txt") || std::filesystem::exists("script-resolution-mode.txt")) {
			auto *flush = new GuiButton(theme::ThemeName::Button);
			flush->SetText(L"Config fence");
			flush->GetBoundsComposition()->SetExpectedBounds(Rect(Point(330, 810 + fixture_offset), Size(150, 32)));
			owner.GetContainerComposition()->AddChild(flush->GetBoundsComposition());
			commands["defaultConfigFence"] = flush;
			flush->Clicked.AttachLambda([this](auto *, auto&) { config::opt->Flush(); ++default_config_fences; });
		}
		if (std::filesystem::exists("script-resolution-mode.txt")) {
			auto *release = new GuiButton(theme::ThemeName::Button);
			release->SetText(L"Release video source");
			release->GetBoundsComposition()->SetExpectedBounds(Rect(Point(330, 850), Size(170, 32)));
			owner.GetContainerComposition()->AddChild(release->GetBoundsComposition());
			commands["resolutionGateRelease"] = release;
			release->Clicked.AttachLambda([this](auto *, auto&) {
				resolution_gate_released.store(true);
				resolution_gate_changed.notify_all();
			});
		}
		if (std::filesystem::exists("srt-mode.txt")) {
			int index = 0;
			for (auto const& [name, action] : std::vector<std::pair<char const *, std::function<void()>>>{
					 {"srtSaveAs", [this] { editor->ExecuteCommand("subtitle/save/as"); }},
					 {"srtUtf16", [] { OPT_SET("App/Save Charset")->SetString("UTF-16LE"); }},
					 {"srtUtf8", [] { OPT_SET("App/Save Charset")->SetString("UTF-8"); }},
					 {"srtEveryOn", [] { OPT_SET("App/Auto/Save on Every Change")->SetBool(true); }},
					 {"srtEveryOff", [] { OPT_SET("App/Auto/Save on Every Change")->SetBool(false); }},
					 {"srtExtraStyle", [this] { document.RunAutomation(document.Revision(), [](AssFile& file) { AssStyle extra; extra.name = "Extra SRT Style"; extra.font = "Tahoma"; extra.UpdateData(); file.Styles.push_back(*new AssStyle(extra)); file.Commit("SRT fixture style", AssFile::COMMIT_STYLES); }); }},
					 {"srtEventStyle", [this] { document.ApplyMetadata(SubtitleMetadataEdit{.style = "Extra SRT Style"}); }},
					 {"srtAttachment", [this] { document.RunAutomation(document.Revision(), [](AssFile& file) { file.Attachments.emplace_back(std::string("fontname: embedded.ttf"), AssEntryGroup::FONT); file.Attachments.back().AddData("!!!!"); file.Commit("SRT fixture attachment", AssFile::COMMIT_ATTACHMENT); }); }},
					 {"srtExternalOn", [] { OPT_SET("App/Auto/Reload External Changes")->SetBool(true); }},
					 {"srtClipboardUnsupported", [] {
						  auto *clipboard = GetCurrentController()->ClipboardService();
						  Require(dynamic_cast<FakeClipboardService *>(clipboard), "SRT paste requires the installed in-process clipboard service");
						  auto writer = clipboard->WriteClipboard();
						  Require(static_cast<bool>(writer), "In-process SRT clipboard has no writer");
						  writer->SetText(L"{\\pos(123,456)}Automatic forbidden \u03A9\U0001F600");
						  Require(writer->Submit(), "In-process clipboard rejected the SRT fixture");
					  }},
					 {"srtNormalizeComment", [this] { document.RunAutomation(document.Revision(), [](AssFile& file) { auto *line = new AssDialogue; line->Comment = true; line->Start = 8000; line->End = 9000; line->Text = "Excluded SRT comment"; file.Events.push_back(*line); file.Commit("SRT fixture comment", AssFile::COMMIT_DIAG_ADDREM); }); }}}) {
				auto *button = new GuiButton(theme::ThemeName::Button);
				button->SetText(Wide(name));
				button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(10 + index * 125, 810), Size(120, 32)));
				++index;
				owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
				commands[name] = button;
				button->Clicked.AttachLambda([action](auto *, auto&) { action(); });
			}
		}

		if (std::filesystem::exists("video-toolbar-mode.txt")) {
			int index = 0;
			for (auto const& [name, action] : std::vector<std::pair<char const *, std::function<void()>>>{
					 {"videoToolbarOpen", [this] { workspace->Video().Open("?dummy:24:240:640:480:0:0:0:", "Dummy"); workspace->SetDisplayMode(true, false); }},
					 {"videoToolbarDrag", [this] { workspace->Video().SetVisualTool(VideoVisualTool::Drag); }},
					 {"videoToolbarVector", [this] { workspace->Video().SetVisualTool(VideoVisualTool::VectorClip); }},
					 {"videoToolbarMeasure", [this] { workspace->Video().SetVisualTool(VideoVisualTool::Measure); }},
					 {"videoToolbarScale", [this] { workspace->Video().SetVisualTool(VideoVisualTool::Scale); }},
					 {"videoToolbarMove", [this] { workspace->Video().ToggleVisualMove(); }},
					 {"videoToolbarDetach", [this] { workspace->SetVideoDetached(!workspace->IsVideoDetached()); }}}) {
				auto *button = new GuiButton(theme::ThemeName::Button);
				button->SetText(Wide(name));
				button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(10 + index++ * 165, 920), Size(160, 32)));
				owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
				commands[name] = button;
				button->Clicked.AttachLambda([action](auto *, auto&) { action(); });
			}
		}
		if (std::filesystem::exists("external-changes-mode.txt")) {
			int action_x = 10;
			for (auto const& [name, action] : std::vector<std::pair<char const *, std::function<void()>>>{
					 {"externalRepeatEnabled", [] { OPT_SET("App/Auto/Reload External Changes")->SetBool(true); }},
					 {"externalSaveAs", [this] { editor->ExecuteCommand("subtitle/save/as"); }},
					 {"externalAudioBlank", [this] { workspace->MediaCommands().Execute("audio/open/blank"); }},
					 {"externalTimecodes", [this] { workspace->MediaCommands().Execute("timecode/open"); }},
					 {"externalKeyframes", [this] { workspace->MediaCommands().Execute("keyframe/open"); }}}) {
				auto *button = new GuiButton(theme::ThemeName::Button);
				button->SetText(Wide(name));
				button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(action_x, 895), Size(180, 32)));
				action_x += 185;
				owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
				commands[name] = button;
				button->Clicked.AttachLambda([action](auto *, auto&) { action(); });
			}
		}
		if (!std::filesystem::exists("visual-appearance-mode.txt") && !std::filesystem::exists("srt-mode.txt") && !std::filesystem::exists("default-styles-mode.txt") && !std::filesystem::exists("commands-bar-mode.txt") && !std::filesystem::exists("grid-color-mode.txt") && !std::filesystem::exists("fast-jump-mode.txt") && !std::filesystem::exists("character-counter-mode.txt") && !std::filesystem::exists("script-resolution-mode.txt")) {
			struct NumericSample {
				char const *name;
				double minimum, maximum, default_value, step;
				vint decimal_places;
				Nullable<double> empty_default;
				int x, y;
			};
			for (auto const& sample : std::array{
					 NumericSample{.name = "parameter", .minimum = -11, .maximum = 13, .default_value = -5, .step = 3, .decimal_places = 0, .empty_default = Nullable<double>{-2}, .x = 325, .y = 850},
					 NumericSample{.name = "nullable", .minimum = -4, .maximum = 4, .default_value = 2, .step = 2, .decimal_places = 0, .empty_default = {}, .x = 590, .y = 850},
					 NumericSample{.name = "decimal", .minimum = -1, .maximum = 1, .default_value = -0.2, .step = 0.1, .decimal_places = 2, .empty_default = Nullable<double>{0.25}, .x = 10, .y = 810},
					 NumericSample{.name = "milli", .minimum = -0.02, .maximum = 0.03, .default_value = -0.005, .step = 0.005, .decimal_places = 3, .empty_default = {}, .x = 275, .y = 810}}) {
				auto name = sample.name;
				auto *spinner = new generated::NumericSpinner;
				ConfigureNumericSpinner(*spinner);
				spinner->SetMinimum(sample.minimum);
				spinner->SetMaximum(sample.maximum);
				spinner->SetDefaultValue(sample.default_value);
				spinner->SetStepValue(sample.step);
				spinner->SetDecimalPlaces(sample.decimal_places);
				spinner->SetEmptyDefaultValue(sample.empty_default);
				spinner->ResetToDefault();
				spinner->GetBoundsComposition()->SetExpectedBounds(Rect(Point(sample.x, sample.y), Size(140, 32)));
				owner.GetContainerComposition()->AddChild(spinner->GetBoundsComposition());
				parameter_spinners[name] = spinner;
				parameter_controls[name] = spinner->GetTextEditor();
				parameter_controls[std::string{name} + "Up"] = spinner->GetIncreaseButton();
				parameter_controls[std::string{name} + "Down"] = spinner->GetDecreaseButton();
				spinner->GetTextEditor()->GetFocusableComposition()->GetEventReceiver()->keyUp.AttachLambda([this, name](auto *, GuiKeyEventArgs& args) {
					if ((args.code == VKEY::KEY_UP || args.code == VKEY::KEY_DOWN) && !args.ctrl && !args.alt && !args.shift && !args.osSuper)
						++parameter_key_ups[name];
				});
				auto *reset = new GuiButton(theme::ThemeName::Button);
				reset->SetText(Wide(std::string{name} + " reset"));
				reset->GetBoundsComposition()->SetExpectedBounds(Rect(Point(sample.x + 145, sample.y), Size(115, 32)));
				owner.GetContainerComposition()->AddChild(reset->GetBoundsComposition());
				parameter_controls[std::string{name} + "Reset"] = reset;
				reset->Clicked.AttachLambda([spinner](auto *, auto&) { spinner->ResetToDefault(); });
			}
			int configuration_x = 545;
			auto configuration_button = [this, &configuration_x](char const *name, std::function<void()> const& configure) {
				auto *button = new GuiButton(theme::ThemeName::Button);
				button->SetText(Wide(name));
				button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(configuration_x, 810), Size(100, 32)));
				configuration_x += 105;
				owner.GetContainerComposition()->AddChild(button->GetBoundsComposition());
				parameter_controls[name] = button;
				button->Clicked.AttachLambda([configure](auto *, auto&) { configure(); });
			};
			configuration_button("decimalCap", [this] { parameter_spinners.at("decimal")->SetMaximum(0.3); });
			configuration_button("decimalWide", [this] { parameter_spinners.at("decimal")->SetMaximum(1.0); });
			configuration_button("milli2dp", [this] { parameter_spinners.at("milli")->SetDecimalPlaces(2); });
			configuration_button("milli3dp", [this] { parameter_spinners.at("milli")->SetDecimalPlaces(3); });
			configuration_button("milliInvalid", [this] { parameter_spinners.at("milli")->SetDecimalPlaces(1075); });
			configuration_button("milliNegative", [this] { parameter_spinners.at("milli")->SetDecimalPlaces(-1); });
			configuration_button("milliMaxPlaces", [this] { parameter_spinners.at("milli")->SetDecimalPlaces(1074); });
			auto *parameter_focus = new GuiButton(theme::ThemeName::Button);
			parameter_focus->SetText(L"Focus");
			parameter_focus->GetBoundsComposition()->SetExpectedBounds(Rect(Point(855, 850), Size(80, 32)));
			owner.GetContainerComposition()->AddChild(parameter_focus->GetBoundsComposition());
			parameter_controls["parameterFocus"] = parameter_focus;
		}
		auto *shortcut_host = owner.GetGraphicsHost();
		auto *original_shortcuts = shortcut_host->GetShortcutKeyManager();
		std::unique_ptr<ObservedFastJumpKeys> observed_fast_jump;
		bool shortcuts_observed = false;
		if (std::filesystem::exists("fast-jump-mode.txt")) {
			observed_fast_jump = std::make_unique<ObservedFastJumpKeys>();
			observed_fast_jump->next = original_shortcuts;
			observed_fast_jump->observe = [this](NativeWindowKeyInfo const& info, bool before, bool handled) {
				if (!info.alt || info.ctrl || info.shift || info.osSuper || (info.code != VKEY::KEY_LEFT && info.code != VKEY::KEY_RIGHT))
					return;
				auto const& video = workspace->Video().Snapshot();
				int const phase = static_cast<int>(workspace->Playback().Snapshot().phase);
				if (before) {
					fast_jump_before_frame = video.requested_frame;
					fast_jump_before_phase = phase;
				}
				else {
					fast_jump_after_frame = video.requested_frame;
					fast_jump_after_phase = phase;
					fast_jump_chord = KeyChord(info);
					fast_jump_handled = handled;
					++fast_jump_key_sequence;
				}
			};
			shortcut_host->SetShortcutKeyManager(observed_fast_jump.get());
			shortcuts_observed = true;
		}
		auto restore_shortcuts = agi::make_scope_exit([&] { if (shortcuts_observed) shortcut_host->SetShortcutKeyManager(original_shortcuts); });
		CaptureKey(owner);
		owner.WindowOpened.AttachLambda([this](auto *, auto&) {
			if (std::filesystem::exists("commands-bar-mode.txt") || std::filesystem::exists("fast-jump-mode.txt") || std::filesystem::exists("character-counter-mode.txt") || std::filesystem::exists("script-resolution-mode.txt"))
				AttachNativeCapture(owner, owner_capture, owner_capture_native);
			if ((std::filesystem::exists("hotkeys-mode.txt") || std::filesystem::exists("commands-bar-mode.txt") || std::filesystem::exists("margin-spin-mode.txt")) && !owner_keys_installed) {
				owner.GetNativeWindow()->InstallListener(&owner_keys);
				owner_keys_installed = true;
			}
		});
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) { if (owner_capture_native) { Require(owner_capture_native->UninstallListener(&owner_capture), "Could not detach owner renderer capture observer"); owner_capture_native = nullptr; owner_capture.key_up = {}; } if (owner_keys_installed) { owner.GetNativeWindow()->UninstallListener(&owner_keys); owner_keys_installed = false; } running=false; preferences=nullptr; });
		owner.WindowClosed.AttachLambda([](auto *, auto&) {
			std::ofstream("discord-owner-window-closed.jsonl", std::ios::app) << R"({"event":"WindowClosed","fixture_pid":)" << GetCurrentProcessId() << "}\n";
		});
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto cleanup = agi::make_scope_exit([this] { running=false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		if (!editor_colors_mode)
			config::opt->Flush();
		GetApplication()->Run(&owner);
		activation.Deactivate();
		loader.CancelAndWait();
		if (shortcuts_observed) {
			shortcut_host->SetShortcutKeyManager(original_shortcuts);
			shortcuts_observed = false;
		}
		workspace.reset();
		editor = nullptr;
		queue.Flush();
		Require(error.empty(), error.c_str());
		std::ofstream("state.json") << last_observation;
		if (font_catalog_source)
			font_catalog_source->Release();
		if (std::filesystem::exists("advanced-media-mode.txt") || std::filesystem::exists("advanced-provider-mode.txt"))
			perf_trace::Shutdown();
		runtime.Shutdown();
		std::ofstream("fixture-result.txt") << "STATUS passed\nnormal_exit=true\n";
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		auto *plugin = AutomationFixturePlugin::instance;
		Require(plugin && PreferencesDialogsPlugin::instance && GetCurrentController()->AutomationService() == &plugin->automation && GetCurrentController()->ClipboardService() == &plugin->clipboard, "Owned Preferences automation identity mismatch");
		std::ifstream settings("transport.txt");
		std::string mode;
		int port = 0;
		settings >> mode >> port;
		Require(mode == "http", "Preferences requires HTTP");
		bool started = false;
		auto stop = agi::make_scope_exit([&] { if(started) windows::StopWindowsHttpAutomationService(); });
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
		started = true;
		Fixture fixture;
		fixture.Run();
	}
	catch (...) {
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << FixtureFailureText(std::current_exception()) << '\n';
	}
}
