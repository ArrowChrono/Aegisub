#include "subtitle_properties_dialog.h"
#include "localization.h"
#include "translation_service.h"
#include "AegisubSubtitleProperties.h"
#include "ass_file.h"
#include "resolution_resampler.h"
#include <libaegisub/string_utils.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <algorithm>
#include <charconv>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class PropertiesWindow final : public generated::SubtitlePropertiesWindow {
	public:
	void FitClientSize(Size client_size) {
		auto *native = GetNativeWindow();
		if (!native)
			return;
		auto target = native->Convert(client_size);
		auto const rounded = native->Convert(target);
		if (rounded.x < client_size.x)
			++target.x.value;
		if (rounded.y < client_size.y)
			++target.y.value;
		if (native->GetClientSize() != target)
			native->SetClientSize(target);
	}
	void UpdateClientSizeAfterRendering(Size, Size client_size) override { FitClientSize(client_size); }
	void Moved() override {
		generated::SubtitlePropertiesWindow::Moved();
		auto const minimum = GetBoundsComposition()->GetCachedMinSize();
		auto const current = GetClientSize();
		if (current.x < minimum.x || current.y < minimum.y)
			FitClientSize(Size(std::max(current.x, minimum.x), std::max(current.y, minimum.y)));
	}
	using generated::SubtitlePropertiesWindow::accept;
	using generated::SubtitlePropertiesWindow::cancel;
	using generated::SubtitlePropertiesWindow::editing;
	using generated::SubtitlePropertiesWindow::effective;
	using generated::SubtitlePropertiesWindow::help;
	using generated::SubtitlePropertiesWindow::layoutVideo;
	using generated::SubtitlePropertiesWindow::layoutX;
	using generated::SubtitlePropertiesWindow::layoutY;
	using generated::SubtitlePropertiesWindow::matrix;
	using generated::SubtitlePropertiesWindow::matrixItems;
	using generated::SubtitlePropertiesWindow::originalScript;
	using generated::SubtitlePropertiesWindow::playVideo;
	using generated::SubtitlePropertiesWindow::playX;
	using generated::SubtitlePropertiesWindow::playY;
	using generated::SubtitlePropertiesWindow::scaleBorder;
	using generated::SubtitlePropertiesWindow::synchPoint;
	using generated::SubtitlePropertiesWindow::timing;
	using generated::SubtitlePropertiesWindow::title;
	using generated::SubtitlePropertiesWindow::translation;
	using generated::SubtitlePropertiesWindow::updatedBy;
	using generated::SubtitlePropertiesWindow::updateDetails;
	using generated::SubtitlePropertiesWindow::wrap;
	using generated::SubtitlePropertiesWindow::wrapItems;
};
vl::WString ToWide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}
std::string ToUtf8(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
constexpr std::array keys{"Title", "Original Script", "Original Translation", "Original Editing", "Original Timing", "Synch Point", "Script Updated By", "Update Details", "PlayResX", "PlayResY", "LayoutResX", "LayoutResY"};
bool ValidResolution(vl::WString const& text) {
	auto value = ToUtf8(text);
	int number = 0;
	auto const parsed = std::from_chars(value.data(), value.data() + value.size(), number);
	return !value.empty() && parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size() && number >= 0;
}
}
SubtitlePropertiesDialog::SubtitlePropertiesDialog(AssFile const& file, std::optional<std::pair<int, int>> video_resolution,
												   std::function<void(std::optional<SubtitleScriptProperties>)> completed)
	: video_resolution(video_resolution), completed(std::move(completed)) {
	auto layout = std::make_unique<PropertiesWindow>();
	BindLocalization(*layout);
	auto *native_layout = layout.get();
	fields = {layout->title, layout->originalScript, layout->translation, layout->editing, layout->timing, layout->synchPoint, layout->updatedBy, layout->updateDetails, layout->playX, layout->playY, layout->layoutX, layout->layoutY};
	for (std::size_t i = 0; i < fields.size(); ++i)
		fields[i]->SetText(ToWide(i < 8 ? file.GetScriptInfo(keys[i]) : std::to_string(file.GetScriptInfoAsInt(keys[i]))));
	wrap = layout->wrap;
	matrix = layout->matrix;
	scale_border = layout->scaleBorder;
	accept = layout->accept;
	cancel = layout->cancel;
	help = layout->help;
	from_video = {layout->playVideo, layout->layoutVideo};
	std::array wrap_names{Tr("0: Smart wrapping, top line is wider"), Tr("1: End-of-line word wrapping, only \\N breaks"), Tr("2: No word wrapping, both \\n and \\N break"), Tr("3: Smart wrapping, bottom line is wider")};
	for (auto name : wrap_names)
		layout->wrapItems->GetItems().Add(vl::Ptr(new list::TextItem(name)));
	wrap->SetSelectedIndex(file.GetScriptInfoAsInt("WrapStyle"));
	auto matrices = MatrixNames();
	for (auto const& name : matrices)
		layout->matrixItems->GetItems().Add(vl::Ptr(new list::TextItem(ToWide(name))));
	auto found = std::ranges::find(matrices, file.GetScriptInfo("YCbCr Matrix"));
	if (found != matrices.end())
		matrix->SetSelectedIndex(std::distance(matrices.begin(), found));
	else
		matrix->SetText(ToWide(file.GetScriptInfo("YCbCr Matrix")));
	scale_border->SetSelected(agi::util::strings::iequals(file.GetScriptInfo("ScaledBorderAndShadow"), "yes"));
	int width, height;
	auto type = file.GetResolutionType(ScriptResolutionType::PlayRes, width, height);
	layout->effective->SetText(ToWide(FormatTr("Current effective resolution: {} {} x {}", type == ScriptResolutionType::PlayRes ? "PlayRes" : type == ScriptResolutionType::LayoutRes ? "LayoutRes"
																																													   : _("Fallback"),
											   width, height)));
	for (std::size_t i = 0; i < from_video.size(); ++i) {
		from_video[i]->SetEnabled(video_resolution.has_value());
		Listen(from_video[i]->Clicked, [this, i](GuiGraphicsComposition *, GuiEventArgs&) {
			if (!this->video_resolution)
				return;
			fields[8 + i * 2]->SetText(vl::itow(this->video_resolution->first));
			fields[9 + i * 2]->SetText(vl::itow(this->video_resolution->second));
		});
	}
	for (std::size_t i = 8; i < fields.size(); ++i)
		Listen(fields[i]->TextChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { ValidateResolution(); });
	Listen(accept->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Accept(); });
	Listen(cancel->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Cancel(); });
	Listen(layout->help->Clicked, [](GuiGraphicsComposition *, GuiEventArgs&) { ShellExecuteW(nullptr, L"open", L"http://docs.aegisub.org/3.2/Properties/", nullptr, nullptr, SW_SHOWNORMAL); });
	window = std::move(layout);
	Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
		if (args.ctrl || args.shift || args.alt || args.osSuper)
			return;
		if (args.code == VKEY::KEY_ESCAPE) {
			args.handled = true;
			Cancel();
		}
		else if (args.code == VKEY::KEY_RETURN) {
			args.handled = true;
			Accept();
		}
	});
	ValidateResolution();
	window->ForceCalculateSizeImmediately();
	native_layout->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
}
SubtitlePropertiesDialog::~SubtitlePropertiesDialog() {
	activation.Deactivate();
	completed = {};
	bool const restore_focus = open || pending;
	if (open) {
		result.reset();
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	if (restore_focus && previous_focus)
		modal_owner->GetGraphicsHost()->SetFocus(previous_focus);
	for (auto& detach : disconnect)
		detach();
}

void SubtitlePropertiesDialog::Show(GuiWindow& owner) {
	modal_owner = &owner;
	previous_focus = owner.GetGraphicsHost()->GetFocusedComposition();
	open = true;
	auto const owner_bounds = owner.GetNativeWindow()->GetBounds();
	auto const size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(owner_bounds.Left() + (owner_bounds.Width() - size.x) / 2, owner_bounds.Top() + (owner_bounds.Height() - size.y) / 2));
	window->ShowModal(&owner, [this] {
		open = false;
		if (!activation.IsActive())
			return;
		pending = true;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			if (previous_focus)
				modal_owner->GetGraphicsHost()->SetFocus(previous_focus);
			auto finish = std::move(completed);
			auto selection = std::move(result);
			pending = false;
			if (finish)
				finish(std::move(selection));
		});
	});
	fields.front()->SetFocused();
}

void SubtitlePropertiesDialog::ValidateResolution() {
	accept->SetEnabled(std::all_of(fields.begin() + 8, fields.end(), [](auto *field) { return ValidResolution(field->GetText()); }));
}
void SubtitlePropertiesDialog::Accept() {
	if (!open || closing || !accept->GetEnabled())
		return;
	SubtitleScriptProperties properties;
	for (std::size_t i = 0; i < fields.size(); ++i)
		properties.emplace_back(keys[i], ToUtf8(fields[i]->GetText()));
	properties.emplace_back("WrapStyle", std::to_string(wrap->GetSelectedIndex()));
	properties.emplace_back("ScaledBorderAndShadow", scale_border->GetSelected() ? "yes" : "no");
	properties.emplace_back("YCbCr Matrix", ToUtf8(matrix->GetText()));
	result = std::move(properties);
	closing = true;
	window->Close();
}
void SubtitlePropertiesDialog::Cancel() {
	if (!open || closing)
		return;
	result.reset();
	closing = true;
	window->Close();
}
}
