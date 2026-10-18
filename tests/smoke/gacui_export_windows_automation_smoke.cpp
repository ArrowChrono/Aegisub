#include "gacui_automation_fixture.h"
#include "include/aegisub/audio_player.h"
#include <libaegisub/audio/provider.h>
#include <array>
#include <cstring>
#include "skia/audio/skia_audio_upload_payload.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <stdexcept>
#include <system_error>
#include <Windows.h>
#include <iomanip>
#include <libaegisub/background_runner.h>
#include "include/aegisub/video_provider.h"
#include "video_provider_manager.h"
#include <string_view>
#include <set>
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "options.h"
#include <libaegisub/fs.h>
#include "ass_dialogue.h"
#include "ass_attachment.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style.h"
#include <libaegisub/exception.h>
#include "ui/gacui/editor_window.h"
#include "ui/gacui/preferences_dialog.h"
#include "ui/gacui/preferences_placeholders.h"
#include "ui/gacui/export_dialog.h"
#include "ui/gacui/ebu_export_options_dialog.h"
#include "AegisubIntegerSpinner.h"
#include "ui/gacui/single_choice_dialog.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/workspace_window.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/audio_waveform.h"
#include "ui/gacui/video_window.h"
#include "ui/gacui/video_session.h"
#include "ui/gacui/scenechange_progress_dialog.h"
#include "scenechange_keyframe_cache.h"
#include <libaegisub/keyframe.h>
#include <libaegisub/log.h>
#include <mutex>
#include "ui/gacui/dummy_video_dialog.h"
#include "ui/gacui/video_aspect_dialog.h"
#include "ui/gacui/color_picker_dialog.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/playback_controller.h"
#include "ui/gacui/ui_services.h"

namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
using namespace aegisub::gacui::smoke;
std::string Narrow(WString const& value) {
	auto bytes = wtou8(value);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

std::string Json(std::string_view value) {
	static constexpr char digits[] = "0123456789abcdef";
	std::string result = "\"";
	for (unsigned char byte : value) {
		switch (byte) {
			case '"': result += "\\\""; break;
			case '\\': result += "\\\\"; break;
			case '\n': result += "\\n"; break;
			case '\r': result += "\\r"; break;
			case '\t': result += "\\t"; break;
			default:
				if (byte < 0x20) {
					result += "\\u00";
					result += digits[byte >> 4];
					result += digits[byte & 15];
				}
				else
					result += static_cast<char>(byte);
		}
	}
	result += '"';
	return result;
}

class ObservedDialogs final : public FakeDialogService {
	GuiWindow *CreateOpenFileDialog(Ptr<IFileDialogViewModel> model, WString const& initial_name) override {
		file_model = model;
		file_window = FakeDialogService::CreateOpenFileDialog(model, initial_name);
		++file_created;
		auto *created_window = file_window;
		file_window->WindowClosed.AttachLambda([this, created_window](auto *, auto&) { if (file_window == created_window) file_window = nullptr; });
		return file_window;
	}
	GuiWindow *CreateSaveFileDialog(Ptr<IFileDialogViewModel> model, WString const& initial_name) override {
		file_model = model;
		file_window = FakeDialogService::CreateSaveFileDialog(model, initial_name);
		++file_created;
		auto *created_window = file_window;
		file_window->WindowClosed.AttachLambda([this, created_window](auto *, auto&) { if (file_window == created_window) file_window = nullptr; });
		return file_window;
	}
	GuiWindow *CreateMessageBoxDialog(Ptr<IMessageBoxDialogViewModel> model) override {
		message_model = model;
		message = FakeDialogService::CreateMessageBoxDialog(model);
		++created;
		if (Narrow(model->GetTitle()) == "Generate keyframes?")
			++scenechange_confirmation_created;
		auto *created_window = message;
		message->WindowClosed.AttachLambda([this, created_window](auto *, auto&) {
			if (message == created_window)
				message = nullptr;
		});
		return message;
	}

	public:
	GuiWindow *message = nullptr;
	GuiWindow *file_window = nullptr;
	Ptr<IFileDialogViewModel> file_model;
	bool file_request_active = false, file_accepted = false;
	int file_created = 0, file_returned = 0;
	std::vector<std::string> selected_names;
	bool ShowFileDialog(INativeWindow *window, collections::List<WString>& selection, vint& filter_index, FileDialogTypes type,
						WString const& title, WString const& initial_name, WString const& initial_directory, WString const& default_extension,
						WString const& filter, FileDialogOptions options) override {
		file_request_active = true;
		file_accepted = false;
		selected_names.clear();
		auto finish = agi::make_scope_exit([this] { file_request_active = false; });
		file_accepted = FakeDialogService::ShowFileDialog(window, selection, filter_index, type, title, initial_name, initial_directory, default_extension, filter, options);
		++file_returned;
		for (auto const& name : selection)
			selected_names.push_back(Narrow(name));
		return file_accepted;
	}
	Ptr<IMessageBoxDialogViewModel> message_model;
	bool request_active = false;
	int created = 0, returned = 0;
	int scenechange_confirmation_created = 0;
	std::vector<std::string> captures;
	std::string capture_error;
	MessageBoxButtonsOutput last_result = SelectOK;
	MessageBoxButtonsOutput ShowMessageBox(INativeWindow *window, WString const& text, WString const& title,
										   MessageBoxButtonsInput buttons, MessageBoxDefaultButton default_button, MessageBoxIcons icon,
										   MessageBoxModalOptions modal) override {
		request_active = true;
		auto finish = agi::make_scope_exit([this] { request_active = false; ++returned; });
		last_result = FakeDialogService::ShowMessageBox(window, text, title, buttons, default_button, icon, modal);
		return last_result;
	}
};

class ExportDialogsPlugin : public Object, public IGuiPlugin {
	public:
	inline static ExportDialogsPlugin *instance = nullptr;
	ObservedDialogs dialogs;
	GUI_PLUGIN_NAME(Custom_ExportDialogsPlugin) {
		GUI_PLUGIN_DEPEND(Custom_AutomationFixturePlugin);
	}
	void Load(bool, bool) override {
		instance = this;
		GetNativeServiceSubstitution()->Substitute(&dialogs, false);
	}
	void Unload(bool, bool) override { GetNativeServiceSubstitution()->Unsubstitute(&dialogs); }
};
GUI_REGISTER_PLUGIN(ExportDialogsPlugin)

std::string ErrorText(std::exception_ptr const& failure) {
	try {
		std::rethrow_exception(failure);
	}
	catch (agi::Exception const& error) {
		return error.GetMessage();
	}
	catch (vl::Exception const& error) {
		return Narrow(error.Message());
	}
	catch (...) {
		return FailureText(failure);
	}
}
class SceneChangeScanLog final : public agi::log::Emitter {
	std::mutex mutex;
	std::vector<std::string> events;

	public:
	void log(agi::log::SinkMessage const& value) override {
		if (std::string_view(value.section) != "provider/lsmasnative/scenechange" || !value.message.starts_with("Scanning scene changes with backend: "))
			return;
		std::scoped_lock lock(mutex);
		events.push_back(value.message);
	}
	std::vector<std::string> Events() {
		std::scoped_lock lock(mutex);
		return events;
	}
};
struct QuietPcmEvidence {
	std::mutex mutex;
	std::thread::id ui = std::this_thread::get_id();
	bool wrong_thread = false;
	int read_blocks = 0, stops = 0, cancellations = 0, sample_rate = 0;
	std::int64_t read_samples = 0, first = 0, count = 0, total_samples = 0;
	float peak_min = 0, peak_max = 0;
};
class QuietPcmPlayer final : public AudioPlayer {
	std::shared_ptr<QuietPcmEvidence> evidence;
	std::thread::id worker = std::this_thread::get_id();
	bool playing = false;
	std::int64_t position = 0, end = 0;
	void CheckThread() {
		std::scoped_lock lock(evidence->mutex);
		evidence->wrong_thread |= worker == evidence->ui || worker != std::this_thread::get_id();
	}
	bool Cancelled(std::stop_token const& stop) {
		if (!stop.stop_requested())
			return false;
		std::scoped_lock lock(evidence->mutex);
		++evidence->cancellations;
		return true;
	}

	public:
	QuietPcmPlayer(agi::AudioProvider *source, std::shared_ptr<QuietPcmEvidence> value)
		: AudioPlayer(source), evidence(std::move(value)) {
		CheckThread();
		Require(source->GetSampleRate() > 0 && source->GetChannels() > 0 && source->GetBytesPerSample() == 2 && !source->AreSamplesFloat(), "Quiet PCM sink requires the actual converted signed16 provider");
	}
	~QuietPcmPlayer() override { CheckThread(); }
	void Play(std::int64_t, std::int64_t) override { throw std::runtime_error("Quiet PCM sink bypassed cancellable playback"); }
	void PlayWithCancellation(std::int64_t first, std::int64_t count, std::stop_token const& stop) override {
		CheckThread();
		Require(first >= 0 && count > 0 && first <= provider->GetNumSamples() && count <= provider->GetNumSamples() - first, "Quiet PCM sink received an out-of-provider range");
		auto const block = std::min<std::int64_t>(1024, count);
		std::vector<std::int16_t> samples(static_cast<std::size_t>(block) * provider->GetChannels());
		for (auto start : std::array<std::int64_t, 3>{first, first + (count - block) / 2, first + count - block}) {
			if (Cancelled(stop))
				return;
			provider->GetAudioChecked(samples.data(), start, block);
			std::scoped_lock lock(evidence->mutex);
			++evidence->read_blocks;
			evidence->read_samples += block;
			for (auto sample : samples) {
				auto normalized = static_cast<float>(sample) / 32768.f;
				evidence->peak_min = std::min(evidence->peak_min, normalized);
				evidence->peak_max = std::max(evidence->peak_max, normalized);
			}
		}
		if (Cancelled(stop))
			return;
		position = first;
		end = first + count;
		playing = true;
		std::scoped_lock lock(evidence->mutex);
		evidence->first = first;
		evidence->count = count;
		evidence->sample_rate = provider->GetSampleRate();
		evidence->total_samples = provider->GetNumSamples();
	}
	void Stop() override {
		CheckThread();
		playing = false;
		std::scoped_lock lock(evidence->mutex);
		++evidence->stops;
	}
	bool IsPlaying() override {
		CheckThread();
		return playing;
	}
	std::int64_t GetCurrentPosition() override {
		CheckThread();
		return position;
	}
	std::int64_t GetEndPosition() override {
		CheckThread();
		return end;
	}
	void SetEndPosition(std::int64_t value) override {
		CheckThread();
		end = value;
	}
	void SetVolume(double) override { CheckThread(); }
};
class Fixture final : public INativeControllerListener {
	std::string fatal, previous;
	MainQueue queue{[this](auto const& e) { fatal = ErrorText(e); }};
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	agi::ui::UiActivationScope owner_activation;
	std::unique_ptr<WorkspaceWindow> workspace;
	ObservedDialogs& dialogs = ExportDialogsPlugin::instance->dialogs;
	std::vector<std::string> errors;
	aegisub::presentation::Revision baseline_revision = 0;
	int sequence = 0;
	bool running = false, observing = false;
	bool teardown_ebu = false;
	bool timeline_mode = false;
	bool timeline_links_mode = false;
	bool associated_media_mode = false;
	bool audio_open_mode = false;
	std::shared_ptr<QuietPcmEvidence> pcm_evidence = std::make_shared<QuietPcmEvidence>();
	bool dummy_mode = false;
	bool media_recent_mode = false;
	bool scenechange_mode = false;
	bool scenechange_auto_mode = false;
	int manual_override_count = 0;
	SceneChangeScanLog *scenechange_log = nullptr;
	std::string scenechange_media_path;
	agi::fs::path scenechange_cache_path;
	std::uint64_t scenechange_cache_generation = 0;
	int scenechange_progress_created = 0;
	bool aspect_test = false;
	bool overscan_test = false;
	bool pan_test = false;
	std::vector<std::string> surface_captures;
	std::atomic<bool> video_gate_closed{false};
	std::atomic<bool> video_gate_waiting{false};
	void TraceShutdown(char const *stage) {
		std::ofstream("shutdown-stages.txt", std::ios::app) << stage << '\n';
	}
	void DisposeWorkspace() {
		running = false;
		auto *dialog = workspace ? workspace->Editor().GetExportDialog() : nullptr;
		teardown_ebu = teardown_ebu || (dialog && dialog->GetEbuOptionsDialog() && dialog->GetEbuOptionsDialog()->IsOpen());
		EbuExportSettings before("Subtitle Format/EBU STL");
		workspace.reset();
		EbuExportSettings after("Subtitle Format/EBU STL");
		Require(!teardown_ebu || before.max_line_length == after.max_line_length, "Owner teardown saved an unconfirmed EBU length");
	}
	std::set<GuiWindow *> capture_hosts;
	void InstallCapture(GuiWindow& window) {
		if (!capture_hosts.insert(&window).second)
			return;
		if (scenechange_mode && Narrow(window.GetText()) == "Generating keyframes")
			++scenechange_progress_created;
		auto *events = window.GetBoundsComposition()->GetEventReceiver();
		auto handler = events->keyUp.AttachLambda([this, &window](auto *, GuiKeyEventArgs& args) {
			if (overscan_test && args.code == VKEY::KEY_F8 && !args.ctrl && !args.alt && !args.shift && !args.osSuper && !args.handled) {
				args.handled = true;
				try {
					auto pixels = workspace->Video().CaptureRgba();
					auto snapshot = workspace->Video().DebugSurfaceSnapshot();
					Require(pixels.size() == static_cast<std::size_t>(snapshot.width) * snapshot.height * 4, "Retained diagnostic surface has incomplete RGBA pixels");
					auto path = std::string(pan_test ? "pan-surface-" : "overscan-surface-") + std::to_string(surface_captures.size() + 1) + ".rgba";
					std::ofstream output(path, std::ios::binary);
					output.write(reinterpret_cast<char const *>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
					Require(static_cast<bool>(output), "Could not save retained diagnostic surface");
					surface_captures.push_back(path);
				}
				catch (...) {
					dialogs.capture_error = FailureText(std::current_exception());
				}
				return;
			}
			if (overscan_test && args.code == VKEY::KEY_F7 && !args.ctrl && !args.alt && !args.shift && !args.osSuper && !args.handled) {
				args.handled = true;
				workspace->Video().GetWindow().GetNativeWindow()->SetClientSize(NativeSize(807, 605));
				return;
			}
			if ((timeline_links_mode || scenechange_auto_mode) && args.ctrl && args.shift && !args.alt && !args.osSuper && (args.code == VKEY::KEY_F7 || args.code == VKEY::KEY_F8 || (scenechange_auto_mode && args.code == VKEY::KEY_F6))) {
				OPT_SET("App/Auto/Load Linked Files")->SetInt(args.code == VKEY::KEY_F7 ? 0 : args.code == VKEY::KEY_F8 ? 1
																														: 2);
				args.handled = true;
				return;
			}
			if ((timeline_links_mode || scenechange_auto_mode || associated_media_mode) && args.ctrl && args.shift && !args.alt && !args.osSuper && !args.handled && (args.code == VKEY::KEY_F9 || args.code == VKEY::KEY_F10)) {
				args.handled = true;
				if (args.code == VKEY::KEY_F9)
					video_gate_closed.store(true);
				else
					video_gate_closed.store(false);
				return;
			}
			if (scenechange_auto_mode && args.ctrl && args.shift && !args.alt && !args.osSuper && !args.handled && args.code == VKEY::KEY_F11 && workspace->Video().Snapshot().scenechange_pending) {
				args.handled = true;
				++manual_override_count;
				workspace->Video().LoadKeyframes("keyframes-input.txt");
				return;
			}
			if (media_recent_mode && args.ctrl && args.shift && !args.alt && !args.osSuper && args.code == VKEY::KEY_F6) {
				config::mru->Add("Video", std::filesystem::current_path() / "missing-video.mkv");
				args.handled = true;
				return;
			}
			if (args.code == VKEY::KEY_F9 && !args.ctrl && !args.alt && !args.shift && !args.osSuper && !args.handled) {
				auto *dialog = workspace->Editor().GetExportDialog();
				if (dialog && dialog->GetEbuOptionsDialog() && dialog->GetEbuOptionsDialog()->GetWindow() == &window) {
					args.handled = true;
					agi::ui::MainAsyncIfAlive(owner_activation.GetLifetime(), [this] { DisposeWorkspace(); owner.Close(); });
					return;
				}
			}
			if (args.code != VKEY::KEY_F10 || args.ctrl || args.alt || args.shift || args.osSuper || args.handled)
				return;
			args.handled = true;
			try {
				auto path = "export-capture-" + std::to_string(dialogs.captures.size() + 1) + ".bmp";
				CaptureWindow(window, path);
				dialogs.captures.push_back(path);
			}
			catch (...) {
				dialogs.capture_error = FailureText(std::current_exception());
			}
		});
		window.WindowClosed.AttachLambda([this, events, handler, host = &window](auto *, auto&) {
			events->keyUp.Detach(handler);
			capture_hosts.erase(host);
		});
	}

	void Strings(std::ostream& output, std::vector<std::string> const& values) const {
		output << '[';
		for (std::size_t i = 0; i < values.size(); ++i) {
			if (i)
				output << ',';
			output << Json(values[i]);
		}
		output << ']';
	}
	void Document(std::ostream& output) const {
		std::vector<std::string> info, styles, events, extradata, event_extradata, addresses, attachments;
		for (auto const& value : document.ReadOnlyFile()->Info)
			info.push_back(value.GetEntryData());
		for (auto const& value : document.ReadOnlyFile()->Styles)
			styles.push_back(value.GetEntryData());
		for (auto const& value : document.ReadOnlyFile()->Events) {
			events.push_back(value.GetEntryData());
			std::string references;
			for (auto id : value.ExtradataIds.get()) {
				if (!references.empty())
					references += ',';
				references += std::to_string(id);
			}
			event_extradata.push_back(references);
			addresses.push_back(std::to_string(reinterpret_cast<std::uintptr_t>(&value)));
		}
		for (auto const& entry : document.ReadOnlyFile()->Extradata)
			extradata.push_back(std::to_string(entry.id) + '|' + entry.key + '|' + entry.value);
		for (auto const& attachment : document.ReadOnlyFile()->Attachments)
			attachments.push_back(attachment.GetEntryData());
		output << R"("path":)" << Json(document.Path().generic_string()) << R"(,"attachments":)";
		Strings(output, attachments);
		output << R"(,"transient_fonts_address":)" << Json(std::to_string(reinterpret_cast<std::uintptr_t>(document.ReadOnlyFile()->GetTransientFonts().get())));
		output << R"(,"revision":)" << document.Revision() << R"(,"baseline_revision":)" << baseline_revision
			   << R"(,"can_undo":)" << (document.CanUndo() ? "true" : "false") << R"(,"can_redo":)" << (document.CanRedo() ? "true" : "false")
			   << R"(,"modified":)" << (document.IsModified() ? "true" : "false") << R"(,"info":)";
		Strings(output, info);
		output << R"(,"styles":)";
		Strings(output, styles);
		output << R"(,"events":)";
		Strings(output, events);
		output << R"(,"extradata":)";
		Strings(output, extradata);
		output << R"(,"event_extradata":)";
		Strings(output, event_extradata);
		output << R"(,"event_addresses":)";
		Strings(output, addresses);
		output << R"(,"rows":[)";
		bool first_row = true;
		for (auto const& event : document.ReadOnlyFile()->Events) {
			if (!first_row)
				output << ',';
			output << event.Row;
			first_row = false;
		}
		output << R"(],"ids":[)";
		bool first = true;
		for (auto const& event : document.ReadOnlyFile()->Events) {
			if (!first)
				output << ',';
			output << event.Id;
			first = false;
		}
		output << R"(],"active_row":)" << document.ActiveRow() << R"(,"anchor_row":)" << document.AnchorRow() << R"(,"selected_rows":[)";
		for (std::size_t i = 0; i < document.SelectedRows().size(); ++i) {
			if (i)
				output << ',';
			output << document.SelectedRows()[i];
		}
		auto selection = document.TextSelection();
		output << R"(],"text_selection":[)" << selection.insertion_point << ',' << selection.selection_start << ',' << selection.selection_end << ']';
	}
	void Target(std::ostream& output, char const *name, GuiWindow& window, GuiGraphicsComposition *node) const {
		Require(node != nullptr, "Actual target composition is absent");
		auto *actual_host = node->GetRelatedControlHost();
		Require(window.GetOpening() && window.GetNativeWindow() && window.GetNativeWindow()->IsVisible() && actual_host == &window,
				("Target is not in its actual open native host: " + std::string(name) + " expected=" + Narrow(window.GetText()) +
				 " actual=" + (actual_host ? Narrow(actual_host->GetText()) : "<none>") + " file-loading=" +
				 std::to_string(dialogs.file_model && dialogs.file_model->GetIsLoadingFiles()))
					.c_str());
		auto b = node->GetGlobalBounds();
		Require(b.Width() > 0 && b.Height() > 0,
				("Actual target geometry is empty: " + std::string(name) + " [" + std::to_string(b.x1) + "," + std::to_string(b.y1) + "," + std::to_string(b.x2) + "," + std::to_string(b.y2) + "] in " + Narrow(window.GetText())).c_str());
		output << Json(name) << R"(:{"window_title":)" << Json(Narrow(window.GetText())) << R"(,"window_id":)" << Json(std::to_string(reinterpret_cast<std::uintptr_t>(window.GetNativeWindow()))) << R"(,"native_handle":)" << Json(std::to_string(reinterpret_cast<std::uintptr_t>(windows::GetWindowsForm(window.GetNativeWindow())->GetWindowHandle()))) << R"(,"kind":)" << Json(node->GetAssociatedControl() ? "control" : "composition") << R"(,"center":[)"
			   << (b.x1 + b.x2) / 2 << ',' << (b.y1 + b.y2) / 2 << R"(],"bounds":{"x1":)" << b.x1 << R"(,"y1":)" << b.y1 << R"(,"x2":)" << b.x2 << R"(,"y2":)" << b.y2 << "}}";
	}
	GuiButton *WindowButton(GuiWindow& window, char const *text) const {
		std::vector<GuiGraphicsComposition *> pending{window.GetBoundsComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl())) {
				auto label = Narrow(button->GetText());
				if (label == text || label == std::string("&") + text)
					return button;
			}
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		return nullptr;
	}
	bool VisibleLabel(GuiWindow& window, std::string const& text) const {
		if (text.empty())
			return false;
		std::vector<GuiGraphicsComposition *> pending{window.GetBoundsComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *label = dynamic_cast<GuiLabel *>(node->GetAssociatedControl()); label && Hosted(label) && Narrow(label->GetText()) == text)
				return true;
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		return false;
	}
	GuiGraphicsComposition *CaptionClose(GuiWindow& window) const {
		GuiGraphicsComposition *close = nullptr;
		std::vector<GuiGraphicsComposition *> pending{window.GetBoundsComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (node->GetAssociatedHitTestResult() == INativeWindowListener::ButtonClose) {
				Require(!close, "Native caption exposes more than one close hit-test composition");
				close = node;
			}
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		Require(close, "Actual native caption close hit-test composition is absent");
		return close;
	}
	GuiWindow *Hosted(GuiControl *control) const {
		if (!control || !control->GetVisible())
			return nullptr;
		for (auto *parent = control->GetParent(); parent; parent = parent->GetParent())
			if (!parent->GetVisible())
				return nullptr;
		auto *host = dynamic_cast<GuiWindow *>(control->GetRelatedControlHost());
		return host && host->GetOpening() && host->GetNativeWindow() && host->GetNativeWindow()->IsVisible() ? host : nullptr;
	}
	GuiSinglelineTextBox *FileNameBox() const {
		std::set<GuiSinglelineTextBox *> fields;
		std::vector<GuiGraphicsComposition *> pending{dialogs.file_window->GetBoundsComposition()};
		while (!pending.empty()) {
			auto *node = pending.back();
			pending.pop_back();
			if (auto *field = dynamic_cast<GuiSinglelineTextBox *>(node->GetAssociatedControl()); field && Hosted(field) == dialogs.file_window)
				fields.insert(field);
			for (auto *child : node->Children())
				pending.push_back(child);
		}
		Require(fields.size() == 1, "Stock SDK file picker did not uniquely expose its actual FileName text control");
		return *fields.begin();
	}
	void Observe() {
		Require(fatal.empty(), fatal.c_str());
		auto *dialog = workspace->Editor().GetExportDialog();
		bool form_open = dialog && dialog->GetWindow()->GetOpening();
		auto *preferences = associated_media_mode ? workspace->Editor().GetPreferencesDialog() : nullptr;
		bool preferences_open = preferences && preferences->GetWindow()->GetOpening();
		auto *preferences_linked = preferences_open ? dynamic_cast<GuiComboBoxListControl *>(preferences->GetControl("linkedFilePolicy")) : nullptr;
		auto *preferences_audio = preferences_open ? dynamic_cast<GuiSelectableButton *>(preferences->GetControl("videoOpenAudio")) : nullptr;
		auto *preferences_linked_list = preferences_linked ? dynamic_cast<GuiTextList *>(preferences_linked->GetContainedListControl()) : nullptr;
		auto *preferences_popup = Hosted(preferences_linked_list);
		if (preferences_open)
			Require(preferences_linked && preferences_audio && preferences_linked_list, "Actual linked-media preference controls are unavailable");
		bool file_open = dialogs.file_window && dialogs.file_window->GetOpening();
		bool message_open = dialogs.message && dialogs.message->GetOpening();
		auto *choice = dialog ? dialog->GetChoiceDialog() : nullptr;
		if (!choice)
			choice = workspace->Audio().GetChoiceDialog();
		if (!choice)
			choice = workspace->Video().GetChoiceDialog();
		if (!choice)
			choice = workspace->GetVideoPropertyChoiceDialog();
		bool choice_open = choice && choice->GetWindow()->GetOpening();
		auto *ebu = dialog ? dialog->GetEbuOptionsDialog() : nullptr;
		bool ebu_open = ebu && ebu->GetWindow()->GetOpening();
		auto *dummy = workspace->Video().GetDummyDialog();
		bool dummy_open = dummy && dummy->GetWindow()->GetOpening();
		auto *dummy_color = dummy ? dummy->GetColorDialog() : nullptr;
		bool dummy_color_open = dummy_color && dummy_color->GetWindow()->GetOpening();
		auto *aspect = workspace->Video().GetAspectDialog();
		bool aspect_open = aspect && aspect->GetWindow()->GetOpening();
		auto *scenechange = workspace->Video().GetSceneChangeProgressDialog();
		bool scenechange_open = scenechange && scenechange->GetWindow()->GetOpening();
		std::vector<std::pair<std::string, GuiControl *>> dummy_controls;
		if (dummy_open) {
			for (auto [name, field] : {std::pair{"dummyResolution", "resolution"}, {"dummyWidth", "width"}, {"dummyHeight", "height"}, {"dummyFps", "fps"}, {"dummyFrames", "frames"}, {"dummyColor", "color"}, {"dummyPattern", "pattern"}, {"dummyDuration", "duration"}, {"dummyAccept", "accept"}, {"dummyCancel", "cancel"}, {"dummyHelp", "help"}, {"dummyWidthUp", "widthUp"}, {"dummyWidthDown", "widthDown"}, {"dummyFpsUp", "fpsUp"}, {"dummyFpsDown", "fpsDown"}})
				dummy_controls.emplace_back(name, dummy->GetControl(field));
		}
		if (dummy_color_open) {
			dummy_controls.emplace_back("colorHtml", dummy_color->GetHtmlEditor());
			dummy_controls.emplace_back("colorAccept", dummy_color->GetButton(ColorPickerAction::Accept));
			dummy_controls.emplace_back("colorCancel", dummy_color->GetButton(ColorPickerAction::Cancel));
		}
		std::vector<std::pair<std::string, GuiControl *>> ebu_controls;
		if (ebu_open) {
			for (int i = 0; i < 6; ++i) {
				ebu_controls.emplace_back("ebuTv" + std::to_string(i), ebu->GetTvStandardControl(static_cast<EbuExportSettings::TvStandard>(i)));
				ebu_controls.emplace_back("ebuEncoding" + std::to_string(i), ebu->GetTextEncodingControl(static_cast<EbuExportSettings::TextEncoding>(i)));
			}
			for (int i = 0; i < 4; ++i)
				ebu_controls.emplace_back("ebuWrap" + std::to_string(i), ebu->GetWrappingControl(static_cast<EbuExportSettings::LineWrappingMode>(i)));
			for (int i = 0; i < 3; ++i)
				ebu_controls.emplace_back("ebuDisplay" + std::to_string(i), ebu->GetDisplayStandardControl(static_cast<EbuExportSettings::DisplayStandard>(i)));
			ebu_controls.emplace_back("ebuTimecode", ebu->GetTimecodeEditor());
			ebu_controls.emplace_back("ebuLength", ebu->GetMaxLineLengthSpinner()->GetTextEditor());
			ebu_controls.emplace_back("ebuIncrease", ebu->GetMaxLineLengthSpinner()->GetIncreaseButton());
			ebu_controls.emplace_back("ebuDecrease", ebu->GetMaxLineLengthSpinner()->GetDecreaseButton());
			ebu_controls.emplace_back("ebuInclusive", ebu->GetInclusiveEndTimesControl());
			ebu_controls.emplace_back("ebuAlignments", ebu->GetTranslateAlignmentsControl());
			ebu_controls.emplace_back("ebuAccept", ebu->GetButton(EbuExportOptionsAction::Accept));
			ebu_controls.emplace_back("ebuCancel", ebu->GetButton(EbuExportOptionsAction::Cancel));
		}
		if (aspect_open) {
			for (auto [name, field] : {std::pair{"aspectInput", "aspectInput"}, {"aspectAccept", "accept"}, {"aspectCancel", "cancel"}})
				dummy_controls.emplace_back(name, aspect->GetControl(field));
		}
		auto *encoding_list = form_open ? static_cast<GuiTextList *>(dialog->GetControl("encodings")) : nullptr;
		auto *encoding_host = Hosted(encoding_list);
		auto *video_menu_button = workspace->MediaCommands().GetMenuButton(false);
		auto *video_menu_host = video_menu_button->GetSubMenuOpening() ? video_menu_button->GetSubMenu() : nullptr;
		for (bool timecodes : {true, false}) {
			auto *recent = workspace->MediaCommands().GetRecentMenuButton(timecodes);
			if (recent->GetSubMenuOpening())
				video_menu_host = recent->GetSubMenu();
		}
		if (media_recent_mode || audio_open_mode || associated_media_mode) {
			auto *audio_menu = workspace->MediaCommands().GetMenuButton(true);
			if (audio_menu->GetSubMenuOpening())
				video_menu_host = audio_menu->GetSubMenu();
			for (auto type : {"Audio", "Video"}) {
				auto *recent = workspace->MediaCommands().GetRecentMenuButton(std::string(type));
				if (recent->GetSubMenuOpening())
					video_menu_host = recent->GetSubMenu();
			}
		}
		auto *zoom_menu = dynamic_cast<GuiMenuButton *>(WindowButton(*video_menu_button->GetSubMenu(), "Set Zoom"));
		if (overscan_test && zoom_menu && zoom_menu->GetSubMenuOpening())
			video_menu_host = zoom_menu->GetSubMenu();
		auto *aspect_menu = workspace->MediaCommands().GetAspectMenuButton();
		if (aspect_menu->GetSubMenuOpening())
			video_menu_host = aspect_menu->GetSubMenu();
		auto *context_host = overscan_test && workspace->Video().GetContextMenu()->GetOpening() ? workspace->Video().GetContextMenu() : nullptr;
		auto *view_menu = associated_media_mode ? dynamic_cast<GuiMenuButton *>(WindowButton(owner, "View")) : nullptr;
		auto *view_menu_host = view_menu && view_menu->GetSubMenuOpening() ? view_menu->GetSubMenu() : nullptr;
		auto& host = message_open ? *dialogs.message : file_open                                 ? *dialogs.file_window
												   : dummy_color_open                            ? *dummy_color->GetWindow()
												   : dummy_open                                  ? *dummy->GetWindow()
												   : aspect_open                                 ? *aspect->GetWindow()
												   : ebu_open                                    ? *ebu->GetWindow()
												   : choice_open                                 ? *choice->GetWindow()
												   : encoding_host                               ? *encoding_host
												   : form_open                                   ? *dialog->GetWindow()
												   : scenechange_open                            ? *scenechange->GetWindow()
												   : preferences_popup                           ? *preferences_popup
												   : preferences_open                            ? *preferences->GetWindow()
												   : view_menu_host                              ? *view_menu_host
												   : context_host                                ? *context_host
												   : video_menu_host                             ? *video_menu_host
												   : aspect_test && workspace->IsVideoDetached() ? workspace->Video().GetWindow()
																								 : owner;
		InstallCapture(host);
		host.GetBoundsComposition()->ForceCalculateSizeImmediately();
		auto min = host.GetNativeWindow()->Convert(host.GetBoundsComposition()->GetCachedMinSize());
		auto client = host.GetNativeWindow()->GetClientSize();
		bool ready = client.x.value >= min.x.value && client.y.value >= min.y.value;
		std::ostringstream out;
		out << std::setprecision(17);
		out << R"({"export_open":)" << (form_open ? "true" : "false") << R"(,"export_pending":)" << (dialog && dialog->IsOpen() && !form_open ? "true" : "false") << R"(,"owner_enabled":)" << (owner.GetEnabled() ? "true" : "false") << R"(,"geometry_ready":)" << (ready ? "true" : "false") << R"(,"file_open":)" << (file_open ? "true" : "false") << R"(,"message_open":)" << (message_open ? "true" : "false") << R"(,"choice_open":)" << (choice_open ? "true" : "false") << R"(,"file_created":)" << dialogs.file_created << R"(,"file_returned":)" << dialogs.file_returned << R"(,"message_created":)" << dialogs.created << R"(,"message_returned":)" << dialogs.returned << R"(,"outcome":)" << Json(dialog ? dialog->Outcome() : "");
		out << R"(,"message_request_active":)" << (dialogs.request_active ? "true" : "false")
			<< R"(,"sharing_violation_message":)" << Json(std::system_category().message(ERROR_SHARING_VIOLATION))
			<< R"(,"message_title":)" << Json(dialogs.message_model ? Narrow(dialogs.message_model->GetTitle()) : "")
			<< R"(,"message_text":)" << Json(dialogs.message_model ? Narrow(dialogs.message_model->GetText()) : "")
			<< R"(,"export_window_enabled":)" << (form_open && dialog->GetWindow()->GetEnabled() ? "true" : "false")
			<< R"(,"capture_error":)" << Json(dialogs.capture_error) << R"(,"captures":)";
		Strings(out, dialogs.captures);
		out << R"(,"choice_title":)" << Json(choice_open ? Narrow(choice->GetWindow()->GetText()) : "") << R"(,"choice_items":[)";
		if (choice_open)
			for (vint index = 0; index < choice->GetChoices()->GetItems().Count(); ++index) {
				if (index)
					out << ',';
				out << Json(Narrow(choice->GetChoices()->GetItems()[index]->GetText()));
			}
		out << R"(],"choice_selected":)" << (choice_open ? choice->GetChoices()->GetSelectedItemIndex() : -1);

		if (associated_media_mode) {
			out << R"(,"preferences_open":)" << (preferences_open ? "true" : "false")
				<< R"(,"preferences_page":)" << (preferences_open ? preferences->SelectedPage() : -1)
				<< R"(,"preferences_apply_enabled":)" << (preferences_open && preferences->GetControl("apply")->GetEnabled() ? "true" : "false")
				<< R"(,"preferences_linked_index":)" << (preferences_linked ? preferences_linked->GetSelectedIndex() : -1)
				<< R"(,"preferences_audio_checked":)" << (preferences_audio && preferences_audio->GetSelected() ? "true" : "false")
				<< R"(,"preferences_linked_text":)" << Json(preferences_linked ? Narrow(preferences_linked->GetText()) : "")
				<< R"(,"preferences_linked_items":[)";
			if (preferences_linked_list)
				for (vint index = 0; index < preferences_linked_list->GetItems().Count(); ++index) {
					if (index)
						out << ',';
					out << Json(Narrow(preferences_linked_list->GetItems()[index]->GetText()));
				}
			out << ']';
		}
		if (media_recent_mode || audio_open_mode || associated_media_mode) {
			out << R"(,"audio_menu_open":)" << (workspace->MediaCommands().GetMenuButton(true)->GetSubMenuOpening() ? "true" : "false")
				<< R"(,"video_menu_open":)" << (workspace->MediaCommands().GetMenuButton(false)->GetSubMenuOpening() ? "true" : "false");
			auto const& audio = workspace->Audio().Snapshot();
			auto const& video = workspace->Video().Snapshot();
			out << R"(,"audio_loaded":)" << (audio.loaded ? "true" : "false") << R"(,"audio_opening":)" << (audio.opening ? "true" : "false")
				<< R"(,"audio_playing":)" << (audio.playing ? "true" : "false") << R"(,"audio_starting":)" << (audio.starting ? "true" : "false")
				<< R"(,"audio_stopping":)" << (audio.stopping ? "true" : "false") << R"(,"audio_generation":)" << audio.source_generation
				<< R"(,"audio_path":)" << Json(agi::fs::PathToString(audio.path)) << R"(,"audio_provider":)" << Json(audio.selected_provider)
				<< R"(,"audio_sample_rate":)" << audio.sample_rate << R"(,"audio_total_samples":)" << audio.total_samples
				<< R"(,"audio_open_status":)" << static_cast<int>(audio.last_open.status) << R"(,"audio_open_error":)" << Json(audio.last_open.error)
				<< R"(,"video_path":)" << Json(agi::fs::PathToString(video.path)) << R"(,"video_open_status":)" << static_cast<int>(video.last_open.status)
				<< R"(,"video_open_error":)" << Json(video.last_open.error)
				<< R"(,"audio_error_visible":)" << (VisibleLabel(owner, audio.last_open.error) ? "true" : "false")
				<< R"(,"video_error_visible":)" << (VisibleLabel(owner, video.last_open.error) ? "true" : "false");
			auto const& waveform = workspace->Audio().WaveformData();
			bool const encoded_waveform = audio_open_mode && workspace->Audio().UsesSkiaAudio();
			int ready_columns = 0;
			auto waveform_generation = waveform.source_generation;
			double peak_min = 0, peak_max = 0;
			std::uint16_t encoded_min = 65535, encoded_max = 0;
			if (encoded_waveform) {
				auto const& content = workspace->Audio().ContentData();
				waveform_generation = content.source_generation;
				if (content.source_generation == audio.source_generation && content.viewport.kind == aegisub::skia::audio::ContentKind::Waveform)
					for (auto const& tile : content.tiles) {
						if (!tile || !tile->IsValid() || tile->key.tile.kind != aegisub::skia::audio::ContentKind::Waveform || tile->key.tile.generation != content.viewport.generation)
							continue;
						auto const first = tile->key.tile.tile_index * content.viewport.tile_column_count;
						auto const begin = std::max(first, content.viewport.first_column);
						auto const end = std::min(first + tile->width, content.viewport.first_column + content.viewport.column_count);
						for (auto column = begin; column < end; ++column) {
							auto const offset = static_cast<std::size_t>(column - first) * aegisub::skia::audio::kWaveformUploadBytesPerColumn;
							std::uint16_t minimum = 0, maximum = 0;
							std::memcpy(&minimum, tile->primary.data() + offset, sizeof(minimum));
							std::memcpy(&maximum, tile->primary.data() + offset + sizeof(minimum), sizeof(maximum));
							encoded_min = std::min(encoded_min, minimum);
							encoded_max = std::max(encoded_max, maximum);
							++ready_columns;
						}
					}
				peak_min = static_cast<double>(encoded_min) / 65535.0 * 2.0 - 1.0;
				peak_max = static_cast<double>(encoded_max) / 65535.0 * 2.0 - 1.0;
			}
			else if (waveform.columns) {
				ready_columns = waveform.ready_columns;
				for (auto const& column : *waveform.columns) {
					peak_min = std::min(peak_min, static_cast<double>(column.peak_min));
					peak_max = std::max(peak_max, static_cast<double>(column.peak_max));
				}
			}
			out << R"(,"video_has_audio":)" << (video.summary.has_audio ? "true" : "false")
				<< R"(,"audio_decoded_samples":)" << audio.decoded_samples << R"(,"audio_storage_kind":)" << Json(audio.storage_kind)
				<< R"(,"audio_waveform_ready_columns":)" << ready_columns << R"(,"audio_waveform_generation":)" << waveform_generation
				<< R"(,"audio_waveform_encoding":)" << Json(encoded_waveform ? "unorm16" : "float") << R"(,"audio_waveform_encoded_peak_min":)";
			if (encoded_waveform && ready_columns)
				out << encoded_min;
			else
				out << "null";
			out << R"(,"audio_waveform_encoded_peak_max":)";
			if (encoded_waveform && ready_columns)
				out << encoded_max;
			else
				out << "null";
			out << R"(,"audio_waveform_peak_min":)";
			if (ready_columns)
				out << peak_min;
			else
				out << "null";
			out << R"(,"audio_waveform_peak_max":)";
			if (ready_columns)
				out << peak_max;
			else
				out << "null";

			for (auto [command, field] : {std::pair{"audio/open/video", "audio_from_video_enabled"}, {"audio/open/blank", "audio_blank_enabled"}, {"audio/open/noise", "audio_noise_enabled"}}) {
				auto *item = workspace->MediaCommands().GetMenuItem(command);
				out << ',' << Json(field) << ':' << (item && item->GetEnabled() ? "true" : "false");
			}
			for (auto [type, field] : {std::pair{"Audio", "audio_recent"}, {"Video", "video_recent"}}) {
				out << ',' << Json(field) << ":[";
				auto const& paths = *config::mru->Get(type);
				for (std::size_t i = 0; i < paths.size(); ++i) {
					if (i)
						out << ',';
					out << Json(agi::fs::PathToString(paths[i]));
				}
				out << "]," << Json(std::string(field) + "_menu") << ":[";
				auto *recent = workspace->MediaCommands().GetRecentMenuButton(std::string(type));
				if (recent->GetSubMenuOpening()) {
					std::vector<GuiGraphicsComposition *> pending{recent->GetSubMenu()->GetBoundsComposition()};
					std::set<GuiButton *> seen;
					bool first_item = true;
					while (!pending.empty()) {
						auto *node = pending.back();
						pending.pop_back();
						if (auto *button = dynamic_cast<GuiButton *>(node->GetAssociatedControl()); button && Hosted(button) && seen.insert(button).second && button->GetText().Length()) {
							if (!first_item)
								out << ',';
							first_item = false;
							out << R"({"text":)" << Json(Narrow(button->GetText())) << R"(,"enabled":)" << (button->GetEnabled() ? "true" : "false") << '}';
						}
						for (auto *child : node->Children())
							pending.push_back(child);
					}
				}
				out << ']';
			}
		}
		if (audio_open_mode) {
			std::scoped_lock lock(pcm_evidence->mutex);
			out << R"(,"audio_pcm_read_blocks":)" << pcm_evidence->read_blocks << R"(,"audio_pcm_read_samples":)" << pcm_evidence->read_samples
				<< R"(,"audio_pcm_peak_min":)" << pcm_evidence->peak_min << R"(,"audio_pcm_peak_max":)" << pcm_evidence->peak_max
				<< R"(,"audio_pcm_wrong_thread":)" << (pcm_evidence->wrong_thread ? "true" : "false") << R"(,"audio_pcm_stops":)" << pcm_evidence->stops
				<< R"(,"audio_pcm_cancellations":)" << pcm_evidence->cancellations << R"(,"audio_pcm_first":)" << pcm_evidence->first
				<< R"(,"audio_pcm_count":)" << pcm_evidence->count << R"(,"audio_pcm_sample_rate":)" << pcm_evidence->sample_rate << R"(,"audio_pcm_total_samples":)" << pcm_evidence->total_samples;
		}

		if (dummy_mode) {
			auto color = OPT_GET("Colour/Video Dummy/Last Colour")->GetColor();
			auto draft_color = dummy ? dummy->GetColor() : color;
			auto *pattern = dummy_open ? dynamic_cast<GuiSelectableButton *>(dummy->GetControl("pattern")) : nullptr;
			out << R"(,"dummy_open":)" << (dummy && dummy->IsOpen() ? "true" : "false") << R"(,"dummy_color_open":)" << (dummy_color_open ? "true" : "false")
				<< R"(,"dummy_color":[)" << static_cast<int>(draft_color.r) << ',' << static_cast<int>(draft_color.g) << ',' << static_cast<int>(draft_color.b) << R"(],"dummy_pattern":)" << (pattern && pattern->GetSelected() ? "true" : "false")
				<< R"(,"dummy_options":{"width":)" << OPT_GET("Video/Dummy/Last/Width")->GetInt() << R"(,"height":)" << OPT_GET("Video/Dummy/Last/Height")->GetInt()
				<< R"(,"fps":)" << OPT_GET("Video/Dummy/FPS")->GetDouble() << R"(,"frames":)" << OPT_GET("Video/Dummy/Last/Length")->GetInt()
				<< R"(,"color":[)" << static_cast<int>(color.r) << ',' << static_cast<int>(color.g) << ',' << static_cast<int>(color.b) << R"(],"pattern":)" << (OPT_GET("Video/Dummy/Pattern")->GetBool() ? "true" : "false") << R"(},"controls":{)";
			bool first_control = true;
			for (auto const& [name, control] : dummy_controls) {
				if (!first_control)
					out << ',';
				first_control = false;
				out << Json(name) << R"(:{"text":)" << Json(Narrow(control->GetText())) << R"(,"enabled":)" << (control->GetEnabled() ? "true" : "false");
				if (auto *button = dynamic_cast<GuiSelectableButton *>(control))
					out << R"(,"selected":)" << (button->GetSelected() ? "true" : "false");
				out << '}';
			}
			out << '}';
		}
		if (aspect_test) {
			auto mode = workspace->Video().GetAspectMode();
			auto mode_text = mode == VideoAspectMode::Default ? "default" : mode == VideoAspectMode::Fullscreen ? "4:3"
																		: mode == VideoAspectMode::Widescreen   ? "16:9"
																		: mode == VideoAspectMode::Cinematic    ? "2.35"
																												: "custom";
			auto surface = workspace->Video().DebugSurfaceSnapshot();
			auto const& viewport = surface.viewport;
			out << R"(,"aspect_open":)" << (aspect && aspect->IsOpen() ? "true" : "false") << R"(,"aspect_mode":)" << Json(mode_text)
				<< R"(,"aspect_ratio":)" << workspace->Video().GetAspectRatio() << R"(,"detached":)" << (workspace->IsVideoDetached() ? "true" : "false")
				<< R"(,"surface_width":)" << surface.width << R"(,"surface_height":)" << surface.height
				<< R"(,"surface_viewport":{"x":)" << viewport.x << R"(,"y":)" << viewport.y << R"(,"width":)" << viewport.width << R"(,"height":)" << viewport.height << R"(},"aspect_menu":{"videoAspectMenu":)" << (aspect_menu->GetEnabled() ? "true" : "false");
			for (auto [name, command] : {std::pair{"aspectDefault", "video/ar/default"}, {"aspect43", "video/ar/full"}, {"aspect169", "video/ar/wide"}, {"aspect235", "video/ar/cinematic"}, {"aspectCustom", "video/ar/custom"}})
				out << ',' << Json(name) << ':' << (workspace->MediaCommands().GetMenuItem(command)->GetEnabled() ? "true" : "false");
			out << '}';
		}
		if (overscan_test) {
			auto surface = workspace->Video().DebugSurfaceSnapshot();
			auto *video_native = workspace->Video().GetWindow().GetNativeWindow();
			auto const native_client = video_native->GetClientSize();
			auto const canvas_bounds = workspace->Video().GetDisplayComposition()->GetGlobalBounds();
			auto const pixel_lt = video_native->Convert(canvas_bounds.LeftTop());
			auto const pixel_rb = video_native->Convert(canvas_bounds.RightBottom());
			out << R"(,"video_native_client":[)" << native_client.x.value << ',' << native_client.y.value << ']'
				<< R"(,"video_canvas_pixels":[)" << pixel_rb.x.value - pixel_lt.x.value << ',' << pixel_rb.y.value - pixel_lt.y.value << ']';
			auto *item = workspace->MediaCommands().GetMenuItem("video/show_overscan");
			out << R"(,"overscan_enabled":)" << (OPT_GET("Video/Overscan Mask")->GetBool() ? "true" : "false")
				<< R"(,"overscan_menu_selected":)" << (item->GetSelected() ? "true" : "false")
				<< R"(,"overscan_menu_enabled":)" << (item->GetEnabled() ? "true" : "false")
				<< R"(,"surface_present_count":)" << surface.present_count << R"(,"zoom":)" << workspace->Video().GetZoom()
				<< R"(,"playback_phase":)" << static_cast<int>(workspace->Playback().Snapshot().phase) << R"(,"surface_captures":)";
			Strings(out, surface_captures);
			for (GuiGraphicsComposition *node = workspace->Video().GetDisplayComposition(); node; node = node->GetParent()) {
				if (auto *scroll = dynamic_cast<GuiScrollContainer *>(node->GetAssociatedControl())) {
					out << R"(,"video_scroll_position":)" << scroll->GetVerticalScroll()->GetPosition()
						<< R"(,"video_scroll_horizontal":)" << scroll->GetHorizontalScroll()->GetPosition();
					break;
				}
			}
		}
		if (pan_test) {
			auto surface = workspace->Video().DebugSurfaceSnapshot();
			auto const& base = surface.base_viewport;
			auto const& transform = surface.content_transform;
			out << R"(,"surface_base_viewport":{"x":)" << base.x << R"(,"y":)" << base.y
				<< R"(,"width":)" << base.width << R"(,"height":)" << base.height
				<< R"(},"content_zoom":)" << transform.zoom << R"(,"content_pan_x":)" << transform.pan_x
				<< R"(,"content_pan_y":)" << transform.pan_y;
		}
		EbuExportSettings persisted_ebu("Subtitle Format/EBU STL");
		out << R"(,"ebu_open":)" << (ebu_open ? "true" : "false") << R"(,"ebu_preferences":[)"
			<< persisted_ebu.tv_standard << ',' << persisted_ebu.text_encoding << ',' << persisted_ebu.max_line_length << ','
			<< persisted_ebu.line_wrapping_mode << ',' << persisted_ebu.display_standard << ',' << persisted_ebu.inclusive_end_times << ','
			<< persisted_ebu.translate_alignments << ',' << static_cast<int>(persisted_ebu.timecode_offset.h) << ','
			<< static_cast<int>(persisted_ebu.timecode_offset.m) << ',' << static_cast<int>(persisted_ebu.timecode_offset.s) << ','
			<< static_cast<int>(persisted_ebu.timecode_offset.f) << R"(],"ebu_controls":{)";
		bool first_ebu = true;
		for (auto const& [name, control] : ebu_controls) {
			if (!first_ebu)
				out << ',';
			first_ebu = false;
			out << Json(name) << R"(:{"text":)" << Json(Narrow(control->GetText())) << R"(,"enabled":)" << (control->GetEnabled() ? "true" : "false");
			if (auto *button = dynamic_cast<GuiSelectableButton *>(control))
				out << R"(,"selected":)" << (button->GetSelected() ? "true" : "false");
			out << '}';
		}
		out << '}';
		out << R"(,"draft":)" << (workspace->Editor().HasDraft() ? "true" : "false") << R"(,"export_enabled":)" << (workspace->Editor().QueryCommand("tool/export").enabled ? "true" : "false") << R"(,"start_text":)" << Json(Narrow(workspace->Editor().GetStartEditor()->GetText()));
		out << R"(,"file_name_text":)" << Json(file_open ? Narrow(FileNameBox()->GetText()) : "") << ',';
		out << R"("file_directory":)" << Json(file_open && dialogs.file_model->GetSelectedFolder() ? Narrow(dialogs.file_model->GetSelectedFolder()->GetFullPath()) : "") << ',';
		auto const& video = workspace->Video().Snapshot();
		if (scenechange_mode) {
#ifdef WITH_SCENECHANGE
			if (video.loaded && video.scenechange_available && video.source_generation != scenechange_cache_generation) {
				scenechange_cache_path = scenechange::cache::GetFilename(video.path, "wwxd");
				scenechange_cache_generation = video.source_generation;
			}
#endif
			if (!video.loaded || !video.scenechange_available) {
				scenechange_cache_path.clear();
				scenechange_cache_generation = 0;
			}
			bool cache_exists = !scenechange_cache_path.empty() && agi::fs::FileExists(scenechange_cache_path);
			std::vector<int> disk_keys;
			int staging_count = 0;
			std::string cache_read_error;
			if (cache_exists) {
				try {
					disk_keys = agi::keyframe::Load(scenechange_cache_path);
				}
				catch (agi::Exception const& error) {
					cache_read_error = error.GetMessage();
				}
				catch (std::exception const& error) {
					cache_read_error = error.what();
				}
			}
			if (!scenechange_cache_path.empty()) {
				auto prefix = agi::fs::PathToString(scenechange_cache_path.filename()) + ".stage-";
				for (auto const& entry : std::filesystem::directory_iterator(scenechange_cache_path.parent_path()))
					if (agi::fs::PathToString(entry.path().filename()).starts_with(prefix))
						++staging_count;
			}
			auto *generate = workspace->MediaCommands().GetMenuItem("video/keyframes/generate");
			out << R"("scenechange_auto_generation":)" << workspace->GetAutomaticSceneChangeGeneration()
				<< R"(,"scenechange_auto_complete":)" << (workspace->IsAutomaticSceneChangeComplete() ? "true" : "false")
				<< R"(,"scenechange_confirmation_created":)" << dialogs.scenechange_confirmation_created
				<< R"(,"manual_override_count":)" << manual_override_count
				<< R"(,"scenechange_cache_read_error":)" << Json(cache_read_error) << ',';
			out << R"("scenechange_available":)" << (video.scenechange_available ? "true" : "false")
				<< R"(,"scenechange_menu_enabled":)" << (generate && generate->GetEnabled() ? "true" : "false")
				<< R"(,"scenechange_pending":)" << (video.scenechange_pending ? "true" : "false")
				<< R"(,"scenechange_outcome":)" << static_cast<int>(video.scenechange_outcome)
				<< R"(,"scenechange_error":)" << Json(video.scenechange_error)
				<< R"(,"scenechange_media_path":)" << Json(scenechange_media_path)
				<< R"(,"scenechange_cache_path":)" << Json(agi::fs::PathToString(scenechange_cache_path))
				<< R"(,"scenechange_cache_exists":)" << (cache_exists ? "true" : "false")
				<< R"(,"scenechange_staging_count":)" << staging_count
				<< R"(,"scenechange_confirmation_open":)" << (message_open && Narrow(dialogs.message->GetText()) == "Generate keyframes?" ? "true" : "false")
				<< R"(,"scenechange_progress_open":)" << (scenechange_open ? "true" : "false")
				<< R"(,"scenechange_progress_created":)" << scenechange_progress_created
				<< R"(,"scenechange_progress_determinate":)" << (scenechange_open && scenechange->GetProgress()->GetVisible() ? "true" : "false")
				<< R"(,"scenechange_progress_fraction":)";
			if (video.scenechange_progress.fraction)
				out << *video.scenechange_progress.fraction;
			else
				out << "null";
			out << R"(,"scenechange_scanner_events":)";
			Strings(out, scenechange_log->Events());
			out << R"(,"scenechange_cache_keys":[)";
			for (std::size_t i = 0; i < disk_keys.size(); ++i) {
				if (i)
					out << ',';
				out << disk_keys[i];
			}
			out << "],";
		}
		out << R"("timing_revision":)" << video.timing_revision << R"(,"timecodes_file":)" << Json(agi::fs::PathToString(video.timecodes_file))
			<< R"(,"keyframes_file":)" << Json(agi::fs::PathToString(video.keyframes_file)) << R"(,"timeline_loaded":)" << (video.summary.timecodes.IsLoaded() ? "true" : "false") << R"(,"keyframes":[)";
		for (std::size_t i = 0; i < video.summary.keyframes.size(); ++i) {
			if (i)
				out << ',';
			out << video.summary.keyframes[i];
		}
		out << R"(],"timeline_sample":[)";
		if (video.summary.timecodes.IsLoaded())
			for (int i = 0; i < 8; ++i) {
				if (i)
					out << ',';
				out << video.summary.timecodes.TimeAtFrame(i, agi::vfr::EXACT);
			}
		out << R"(],"draft_range":[)";
		if (auto range = workspace->Editor().GetTimingRange())
			out << range->first << ',' << range->second;
		out << R"(],"audio_keyframes":[)";
		auto const& audio_keyframes = workspace->Audio().Waveform().Snapshot().keyframes;
		for (std::size_t i = 0; i < audio_keyframes.size(); ++i) {
			if (i)
				out << ',';
			out << audio_keyframes[i];
		}
		out << R"(],"timeline_menu":{)";
		bool first_timing = true;
		for (auto name : {"timecode/open", "timecode/save", "timecode/close", "keyframe/open", "keyframe/save", "keyframe/close"}) {
			if (!first_timing)
				out << ',';
			first_timing = false;
			auto *item = workspace->MediaCommands().GetMenuItem(name);
			out << Json(name) << ':' << (item && item->GetEnabled() ? "true" : "false");
		}
		out << "},";
		out << R"("video_loaded":)" << (video.loaded ? "true" : "false") << R"(,"video_opening":)" << (video.opening ? "true" : "false")
			<< R"(,"video_width":)" << video.width << R"(,"video_height":)" << video.height << R"(,"displayed_frame":)" << video.displayed_frame
			<< R"(,"surface_drawn_frame":)" << workspace->Video().DebugSurfaceSnapshot().drawn_frame_number
			<< R"(,"video_gate_waiting":)" << (video_gate_waiting.load() ? "true" : "false")
			<< R"(,"video_generation":)" << video.source_generation << R"(,"video_vfr":)" << (video.summary.timecodes.IsVFR() ? "true" : "false")
			<< R"(,"video_fps":)" << (video.summary.timecodes.IsLoaded() ? video.summary.timecodes.FPS() : 0) << R"(,"video_frames":)" << video.frame_count
			<< R"(,"video_provider":)" << Json(video.selected_provider) << R"(,"video_pts":[)";
		for (int i = 0; i < video.frame_count && (!scenechange_mode || i < 8); ++i) {
			if (i)
				out << ',';
			out << video.summary.timecodes.TimeAtFrame(i, agi::vfr::EXACT);
		}
		out << "],";
		Document(out);
		auto links = document.GetTimelineFileReferences();
		out << R"(,"autoload_mode":)" << OPT_GET("App/Auto/Load Linked Files")->GetInt() << R"(,"document_timecodes":)" << Json(agi::fs::PathToString(links.timecodes)) << R"(,"document_keyframes":)" << Json(agi::fs::PathToString(links.keyframes));
		if (associated_media_mode) {
			auto media = document.GetMediaFileReferences();
			out << R"(,"document_audio":)" << Json(agi::fs::PathToString(media.audio)) << R"(,"document_video":)" << Json(agi::fs::PathToString(media.video))
				<< R"(,"associated_complete":)" << (workspace->IsAssociatedMediaComplete() ? "true" : "false")
				<< R"(,"video_aspect_mode":)" << static_cast<int>(workspace->Video().GetAspectMode())
				<< R"(,"video_aspect_ratio":)" << workspace->Video().GetAspectRatio() << R"(,"video_zoom":)" << workspace->Video().GetZoom()
				<< R"(,"requested_frame":)" << video.requested_frame
				<< R"(,"video_open_audio":)" << (OPT_GET("Video/Open Audio")->GetBool() ? "true" : "false");
		}
		out << R"(,"writer":)" << Json(dialog ? dialog->Output().writer : "") << R"(,"writer_fps":)" << (dialog && dialog->Output().fps.IsLoaded() ? dialog->Output().fps.FPS() : 0);
		auto writer_state = dialog ? dialog->Output().fps.GetState() : agi::vfr::Framerate{}.GetState();
		out << R"(,"writer_vfr":)" << (dialog && dialog->Output().fps.IsVFR() ? "true" : "false")
			<< R"(,"writer_numerator":)" << writer_state.numerator << R"(,"writer_denominator":)" << writer_state.denominator
			<< R"(,"writer_last":)" << writer_state.last << R"(,"writer_drop":)" << (writer_state.drop ? "true" : "false") << R"(,"writer_pts":[)";
		for (std::size_t i = 0; i < writer_state.timecodes.size(); ++i) {
			if (i)
				out << ',';
			out << writer_state.timecodes[i];
		}
		out << ']';
		out << R"(,"applied_filters":[)";
		if (dialog) {
			bool first = true;
			for (auto filter : dialog->AppliedFilters()) {
				if (!first)
					out << ',';
				first = false;
				out << Json(ExportFilterName(filter));
			}
		}
		out << ']';
		out << R"(,"export_filters":)" << Json(document.ReadOnlyFile()->Properties.export_filters) << R"(,"export_encoding":)" << Json(document.ReadOnlyFile()->Properties.export_encoding) << R"(,"errors":)";
		Strings(out, errors);
		if (form_open) {
			out << R"(,"encoding_choices":[)";
			auto *encodings = static_cast<GuiTextList *>(dialog->GetControl("encodings"));
			for (vint i = 0; i < encodings->GetItems().Count(); ++i) {
				if (i)
					out << ',';
				out << Json(Narrow(encodings->GetItems().Get(i)->GetText()));
			}
			out << ']';
			out << R"(,"controls":{)";
			bool first = true;
			for (auto name : {"input", "output", "variable", "constant", "reverse", "fromVideo", "accept", "cancel", "encoding", "up", "down"}) {
				if (!first)
					out << ',';
				first = false;
				auto *c = dialog->GetControl(name);
				out << Json(name) << R"(:{"text":)" << Json(Narrow(c->GetText())) << R"(,"enabled":)" << (c->GetEnabled() ? "true" : "false");
				if (auto *combo = dynamic_cast<GuiComboBoxListControl *>(c))
					out << R"(,"selected_index":)" << combo->GetSelectedIndex();
				if (auto *b = dynamic_cast<GuiSelectableButton *>(c))
					out << R"(,"selected":)" << (b->GetSelected() ? "true" : "false");
				out << '}';
			}
			out << R"(},"filters":[)";
			auto *list = static_cast<GuiTextList *>(dialog->GetControl("filters"));
			for (vint i = 0; i < list->GetItems().Count(); ++i) {
				if (i)
					out << ',';
				auto item = list->GetItems().Get(i);
				out << R"({"name":)" << Json(Narrow(item->GetText())) << R"(,"checked":)" << (item->GetChecked() ? "true" : "false") << '}';
			}
			out << ']';
		}
		out << R"(,"targets":{)";
		bool first = true;
		auto emit = [&](char const *name, GuiControl *c) {if(auto*w=Hosted(c)) {if(!first)out<<',';first=false;Target(out,name,*w,c->GetBoundsComposition());} };
		if (ready && message_open) {
			emit("message_ok", WindowButton(host, "OK"));
			emit("message_yes", WindowButton(host, "Yes"));
			emit("message_no", WindowButton(host, "No"));
			emit("message_cancel", WindowButton(host, "Cancel"));
		}
		else if (ready && file_open) {
			if (!dialogs.file_model->GetIsLoadingFiles()) {
				emit("fileName", FileNameBox());
				emit("fileSave", WindowButton(host, "Save"));
				emit("fileOpen", WindowButton(host, "Open"));
				emit("fileCancel", WindowButton(host, "Cancel"));
			}
		}
		else if (ready && ebu_open) {
			for (auto const& [name, control] : ebu_controls)
				emit(name.c_str(), control);
		}
		else if (ready && (dummy_open || aspect_open)) {
			for (auto const& [name, control] : dummy_controls) emit(name.c_str(), control);
		}
		else if (ready && choice_open) {
			emit("choiceAccept", choice->GetAcceptButton());
			emit("choiceCancel", choice->GetCancelButton());
			emit("choices", choice->GetChoices());
		}
		else if (ready && scenechange_open) {
			emit("sceneChangeCancel", scenechange->GetCancelButton());
			if (auto *close = CaptionClose(*scenechange->GetWindow())) {
				if (!first)
					out << ',';
				first = false;
				Target(out, "sceneChangeClose", host, close);
			}
		}
		else if (ready && preferences_open) {
			auto *pages = preferences->GetPageTree();
			for (vint index = 0; index < pages->GetItemProvider()->Count(); ++index) {
				if (auto *style = pages->GetArranger()->GetVisibleStyle(index)) {
					auto node = pages->GetNodeItemView()->RequestNode(index);
					auto data = pages->Nodes()->GetTreeViewData(node.Obj());
					auto tag = vl::reflection::description::UnboxValue<vint>(data->tag);
					auto const& page = PreferencesPreviewPages()[tag];
					if (std::string_view{page.id} == "general" || std::string_view{page.id} == "video") {
						if (!first)
							out << ',';
						first = false;
						Target(out, std::string_view{page.id} == "general" ? "prefGeneral" : "prefVideo", *preferences->GetWindow(), pages->GetArranger()->GetCallback()->GetItemBounds(style));
					}
				}
			}
			for (auto [name, field] : {std::pair{"prefLinked", "linkedFilePolicy"}, {"prefAudio", "videoOpenAudio"}, {"prefApply", "apply"}, {"prefAccept", "accept"}, {"prefCancel", "cancel"}}) {
				auto *control = preferences->GetControl(field);
				if (control->GetBoundsComposition()->GetEventuallyVisible())
					emit(name, control);
			}
			if (preferences_popup)
				emit("prefLinkedChoices", preferences_linked_list);
		}
		else if (ready && encoding_host) {
			for (vint i = 0; i < encoding_list->GetItems().Count(); ++i)
				if (Narrow(encoding_list->GetItems().Get(i)->GetText()) == "Unicode (UTF-16)") {
					auto *row = encoding_list->GetArranger()->GetVisibleStyle(i);
					Target(out, "encodingUtf16", host, row);
					first = false;
				}
		}
		else if (ready && form_open) {
			for (auto name : {"filters", "input", "output", "variable", "constant", "reverse", "fromVideo", "accept", "cancel", "up", "down", "all", "none", "encoding", "help"})
				emit(name, dialog->GetControl(name));
			if (!first)
				out << ',';
			first = false;
			Target(out, "windowClose", host, CaptionClose(host));
			auto *list = static_cast<GuiTextList *>(dialog->GetControl("filters"));
			for (int i = 0; i < 2; ++i)
				if (auto *item = list->GetArranger()->GetVisibleStyle(i)) {
					if (!first)
						out << ',';
					first = false;
					Target(out, i ? "filterSecond" : "filterFirst", host, item);
				}
		}
		else if (ready) {
			if (associated_media_mode) {
				emit("viewMenu", view_menu);
				if (view_menu_host)
					emit("openPreferences", workspace->MediaCommands().GetMenuItem("app/options"));
			}
			emit("startDraft", workspace->Editor().GetStartEditor());
			auto *file = dynamic_cast<GuiMenuButton *>(WindowButton(owner, "File"));
			emit("fileMenu", file);
			auto *video_menu = dynamic_cast<GuiMenuButton *>(WindowButton(owner, "Video"));
			emit("videoMenu", video_menu);
			if (video_menu && video_menu->GetSubMenuOpening()) {
				emit("videoOpen", WindowButton(*video_menu->GetSubMenu(), "Open Video..."));
				emit("videoClose", WindowButton(*video_menu->GetSubMenu(), "Close Video"));
				emit("dummyOpen", workspace->MediaCommands().GetMenuItem("video/open/dummy"));
				for (auto [name, command] : {std::pair{"timecodeOpen", "timecode/open"}, {"timecodeSave", "timecode/save"}, {"timecodeClose", "timecode/close"}, {"keyframeOpen", "keyframe/open"}, {"keyframeSave", "keyframe/save"}, {"keyframeClose", "keyframe/close"}})
					emit(name, workspace->MediaCommands().GetMenuItem(command));
				for (bool timecodes : {true, false}) {
					auto *recent = workspace->MediaCommands().GetRecentMenuButton(timecodes);
					emit(timecodes ? "timecodeRecent" : "keyframeRecent", recent);
					if (recent->GetSubMenuOpening()) {
						emit("recentEmpty", WindowButton(*recent->GetSubMenu(), "Empty"));
						emit("recentFirst", WindowButton(*recent->GetSubMenu(), timecodes ? "1 timeline-input.txt" : "1 keyframes-input.txt"));
					}
				}
			}
            if (aspect_test) {
                if (video_menu_button->GetSubMenuOpening()) {
                    emit("videoAspectMenu", aspect_menu);
                    emit("videoDetach", workspace->MediaCommands().GetMenuItem("video/detach"));
					if (overscan_test) {
						emit("videoOverscan", workspace->MediaCommands().GetMenuItem("video/show_overscan"));
						if (pan_test)
							emit("videoPanReset", workspace->MediaCommands().GetMenuItem("video/pan_reset"));
						emit("videoZoomMenu", zoom_menu);
					}
				}
				if (overscan_test && zoom_menu && zoom_menu->GetSubMenuOpening()) {
					emit("videoZoom200", workspace->MediaCommands().GetMenuItem("video/zoom/200"));
					if (pan_test)
						emit("videoZoom100", workspace->MediaCommands().GetMenuItem("video/zoom/100"));
				}
				if (aspect_menu->GetSubMenuOpening()) {
					for (auto [name, command] : {std::pair{"aspectDefault", "video/ar/default"}, {"aspect43", "video/ar/full"}, {"aspect169", "video/ar/wide"}, {"aspect235", "video/ar/cinematic"}, {"aspectCustom", "video/ar/custom"}})
						emit(name, workspace->MediaCommands().GetMenuItem(command));
				}
				if (workspace->Video().Snapshot().loaded && workspace->IsVideoVisible()) {
					if (!first)
						out << ',';
					first = false;
					Target(out, "videoCanvas", workspace->Video().GetWindow(), workspace->Video().GetDisplayComposition());
				}
			}
			if (overscan_test && workspace->Video().Snapshot().loaded) {
				emit("videoPlay", workspace->Video().GetButton(VideoAction::Play));
				emit("videoStop", workspace->Video().GetButton(VideoAction::Stop));
				emit("videoSeek", workspace->Video().GetSeekBar());
				for (GuiGraphicsComposition *node = workspace->Video().GetDisplayComposition(); node; node = node->GetParent()) {
					if (auto *scroll = dynamic_cast<GuiScrollContainer *>(node->GetAssociatedControl())) {
						emit("videoScroll", scroll->GetVerticalScroll());
						emit("videoScrollHorizontal", scroll->GetHorizontalScroll());
						break;
					}
				}
				if (context_host) {
					emit("videoSaveRendered", workspace->Video().GetContextButton(0));
					emit("videoSaveRaw", workspace->Video().GetContextButton(2));
					if (pan_test)
						emit("videoContextPanReset", workspace->Video().GetContextButton(5));
				}
			}
			if (media_recent_mode || audio_open_mode || associated_media_mode) {
				auto *audio_menu = workspace->MediaCommands().GetMenuButton(true);
				emit("audioMenu", audio_menu);
				if (audio_menu->GetSubMenuOpening()) {
					emit("audioOpen", workspace->MediaCommands().GetMenuItem("audio/open"));
					emit("audioClose", workspace->MediaCommands().GetMenuItem("audio/close"));
					emit("audioBlank", workspace->MediaCommands().GetMenuItem("audio/open/blank"));
					emit("audioNoise", workspace->MediaCommands().GetMenuItem("audio/open/noise"));
					emit("audioFromVideo", workspace->MediaCommands().GetMenuItem("audio/open/video"));
					emit("audioWaveformMode", workspace->MediaCommands().GetMenuItem("audio/view/waveform"));
				}
				emit("audioPlaySelection", workspace->Audio().GetButton(AudioAction::PlaySelection));
				emit("audioStop", workspace->Audio().GetButton(AudioAction::Stop));
				emit("audioWaveform", workspace->Audio().Waveform().GetControl());
				emit("audioDisplay", workspace->Audio().Waveform().GetControl());
				for (auto [type, prefix] : {std::pair{"Audio", "audioRecent"}, {"Video", "videoRecent"}}) {
					auto *recent = workspace->MediaCommands().GetRecentMenuButton(std::string(type));
					emit(prefix, recent);
					if (recent->GetSubMenuOpening()) {
						emit((std::string(prefix) + "Empty").c_str(), WindowButton(*recent->GetSubMenu(), "Empty"));
						auto const& paths = *config::mru->Get(type);
						for (std::size_t i = 0; i < paths.size(); ++i) {
							auto full = agi::fs::PathToString(paths[i]);
							auto label = std::to_string(i + 1) + " " + (full.starts_with('?') ? full : agi::fs::PathToString(paths[i].filename()));
							emit((std::string(prefix) + std::to_string(i)).c_str(), WindowButton(*recent->GetSubMenu(), label.c_str()));
						}
					}
				}
			}
			if (scenechange_mode)
				emit("videoSceneChangeGenerate", workspace->MediaCommands().GetMenuItem("video/keyframes/generate"));
			emit("frameMode", workspace->Editor().GetTimeModeButton(SubtitleTimeDisplayMode::Frame));
			if (file && file->GetSubMenuOpening()) {
				emit("export", WindowButton(*file->GetSubMenu(), "Export..."));
				emit("openSubtitle", workspace->MediaCommands().GetMenuItem("subtitle/open"));
				emit("saveSubtitleAs", workspace->MediaCommands().GetMenuItem("subtitle/save/as"));
			}
		}
		out << "}}";
		auto current = out.str();
		if (current != previous) {
			PublishObservation(sequence++, current);
			previous = std::move(current);
		}
	}

	public:
	void GlobalTimer() override {
		if (!running || observing)
			return;
		observing = true;
		auto finish = agi::make_scope_exit([this] { observing = false; });
		try {
			Observe();
		}
		catch (...) {
			fatal = ErrorText(std::current_exception());
			std::ofstream("fixture-result.txt") << "STATUS failed\n"
												<< fatal;
			owner.Close();
		}
	}
	void Run() {
		std::ifstream mode_file("fixture-mode.txt");
		std::string mode;
		mode_file >> mode;
		timeline_links_mode = mode == "timeline-links";
		associated_media_mode = mode == "associated-media";
		audio_open_mode = mode == "audio-open";
		pan_test = mode == "video-pan";
		overscan_test = mode == "video-overscan" || pan_test;
		aspect_test = mode == "video-aspect" || overscan_test;
		media_recent_mode = mode == "media-recent";
		scenechange_auto_mode = mode == "scenechange-auto";
		scenechange_mode = mode == "scenechange" || scenechange_auto_mode || associated_media_mode;
		if (scenechange_mode) {
			std::ifstream input("scenechange-video.txt");
			std::getline(input, scenechange_media_path);
			Require(!scenechange_media_path.empty(), "SceneChange fixture media path is missing");
		}
		dummy_mode = mode == "dummy-video" || aspect_test || media_recent_mode || scenechange_mode || audio_open_mode;
		timeline_mode = mode == "timeline" || timeline_links_mode;
		std::filesystem::create_directories("profile/user");
		std::filesystem::create_directories("profile/local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = CreateUiTimerHost([this](auto const& e) { fatal = ErrorText(e); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string failure;
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		if (audio_open_mode)
			OPT_SET("Audio/Spectrum")->SetBool(false);
		if (audio_open_mode || associated_media_mode)
			OPT_SET("Video/Open Audio")->SetBool(false);
		if (scenechange_mode) {
			OPT_SET("Video/Provider")->SetString("LsmasNative");
			OPT_SET("Provider/SceneChange/Backend")->SetString("wwxd");
			auto observer = std::make_unique<SceneChangeScanLog>();
			scenechange_log = observer.get();
			agi::log::log->Subscribe(std::move(observer));
		}
		document.Load("export-input.ass");
		document.SelectMouse(1);
		document.SelectMouse(3, {.ctrl = true});
		document.SetTextSelection({.insertion_point = 3, .selection_start = 1, .selection_end = 3});
		baseline_revision = document.Revision();
		owner.SetClientSize(Size(1100, 900));
		VideoSessionSourceFactory source_factory;
		if (timeline_links_mode || scenechange_auto_mode || associated_media_mode) {
			source_factory = [this](aegisub::media_open::MediaOpenRequest const& request, agi::BackgroundRunner *runner,
									std::shared_ptr<agi::SingleChoiceInteractionSink> choices) {
				auto source = VideoProviderFactory::GetProviderWithPreferred(request.path, request.color_matrix,
																			 request.preferred_provider.value_or(""), runner, std::move(choices));
				if (video_gate_closed.load()) {
					runner->Run([this](agi::ProgressSink *progress) {
						video_gate_waiting.store(true);
						auto clear = agi::make_scope_exit([this] { video_gate_waiting.store(false); });
						auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
						while (video_gate_closed.load()) {
							if (progress->IsCancelled())
								throw agi::UserCancelException("Gated video opening cancelled");
							if (std::chrono::steady_clock::now() >= deadline)
								throw std::runtime_error("Gated video opening exceeded its deadline");
							std::this_thread::sleep_for(std::chrono::milliseconds(10));
						}
					});
				}
				return source;
			};
		}
		AudioSessionPlayerFactory player_factory;
		if (audio_open_mode)
			player_factory = [evidence = pcm_evidence](agi::AudioProvider *source) { return std::make_unique<QuietPcmPlayer>(source, evidence); };

		workspace = std::make_unique<WorkspaceWindow>(owner, document, loader, CreateFileDialogService(owner, owner_activation.GetLifetime()), CreateInteractionSink(owner, owner_activation.GetLifetime()), [this](auto const& e) {
			errors.push_back(ErrorText(e));
			if (timeline_mode) {
				std::ofstream("timeline-errors.txt", std::ios::app) << errors.back() << '\n';
				CreateInteractionSink(owner, owner_activation.GetLifetime())->Request({.title = "Error", .message = errors.back(), .buttons = agi::InteractionButtons::Ok, .icon = agi::InteractionIcon::Error});
			} }, AudioSessionSourceFactory{}, std::move(player_factory), std::move(source_factory));
		if (!scenechange_auto_mode && !associated_media_mode)
			workspace->SetAutomaticSceneChangeEnabled(false);
		workspace->SetDisplayMode(audio_open_mode || associated_media_mode, audio_open_mode || associated_media_mode);
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) {
			TraceShutdown("owner_ready");
			DisposeWorkspace();
			TraceShutdown("workspace_disposed");
			owner_activation.Deactivate();
			loader.CancelAndWait();
			TraceShutdown("loader_joined");
			queue.Flush();
			TraceShutdown("queue_drained");
		});
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto uninstall = agi::make_scope_exit([this] {running=false;GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		GetApplication()->Run(&owner);
		TraceShutdown("application_returned");
		queue.Flush();
		Require(fatal.empty() && (timeline_mode ? errors.size() == (timeline_links_mode ? 1 : 2) : errors.empty()), "Media fixture reported unexpected errors");
		Require(!document.IsModified() && !document.CanUndo(), "Export changed owner history");
		std::ofstream("state.json") << previous;
		runtime.Shutdown();
		TraceShutdown("runtime_shutdown");
		std::ofstream("fixture-result.txt") << "STATUS passed\nscope=" << (timeline_mode ? "timeline_files_http" : "export_representative_http") << "\nnormal_exit=true\nowner_ebu_teardown=" << (teardown_ebu ? "true" : "false") << '\n';
	}
};
}
void GuiMain() {
	try {
		RequireIsolatedKeyDesktop();
		BOOL receives_input = TRUE;
		DWORD needed = 0;
		Require(GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_IO, &receives_input, static_cast<DWORD>(sizeof(receives_input)), &needed) != 0,
				"Cannot record private desktop input state");
		Require(!receives_input, "Private fixture desktop receives user input");
		std::ofstream("desktop-isolation.json") << R"({"query":"UOI_IO","receives_input":)" << (receives_input ? "true" : "false") << R"(,"global_input":false})";
		auto *plugin = AutomationFixturePlugin::instance;
		Require(plugin && GetCurrentController()->AutomationService() == &plugin->automation, "Owned native automation missing");
		std::ifstream transport("transport.txt");
		std::string mode;
		int port = 0;
		transport >> mode >> port;
		Require(mode == "http", "Export requires HTTP");
		windows::StartWindowsHttpAutomationService(L"Automation/AegisubColourFixture", port);
		auto stop = agi::make_scope_exit([] { windows::StopWindowsHttpAutomationService(); });
		Fixture fixture;
		fixture.Run();
	}
	catch (...) {
		std::ofstream("fixture-result.txt", std::ios::app) << "STATUS failed\n"
														   << ErrorText(std::current_exception());
	}
}
