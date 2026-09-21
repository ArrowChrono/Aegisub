#include "ui_services.h"
#include "row_clipboard.h"

#include "options.h"

#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>

#include <GacUI.h>
#include <GacUI.Windows.h>

#include <shlobj.h>

#include <array>
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
namespace {

using vl::presentation::GetCurrentController;
using vl::presentation::INativeDialogService;
using vl::presentation::controls::GuiWindow;
using Dialog = INativeDialogService;

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(
		reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

template <typename Callback>
auto Invoke(Callback&& callback) -> std::invoke_result_t<Callback> {
	if (GetCurrentController()->AsyncService()->IsInMainThread(nullptr))
		return std::forward<Callback>(callback)();
	return agi::ui::MainInvoke(std::forward<Callback>(callback));
}

Dialog::MessageBoxButtonsInput Buttons(agi::InteractionButtons buttons) {
	switch (buttons) {
		case agi::InteractionButtons::Ok: return Dialog::DisplayOK;
		case agi::InteractionButtons::OkCancel: return Dialog::DisplayOKCancel;
		case agi::InteractionButtons::YesNo: return Dialog::DisplayYesNo;
		case agi::InteractionButtons::YesNoCancel: return Dialog::DisplayYesNoCancel;
	}
	throw std::logic_error("Unknown interaction buttons");
}

Dialog::MessageBoxIcons Icon(agi::InteractionIcon icon) {
	switch (icon) {
		case agi::InteractionIcon::None: return Dialog::IconNone;
		case agi::InteractionIcon::Info: return Dialog::IconInformation;
		case agi::InteractionIcon::Warning: return Dialog::IconWarning;
		case agi::InteractionIcon::Error: return Dialog::IconError;
		case agi::InteractionIcon::Question: return Dialog::IconQuestion;
	}
	throw std::logic_error("Unknown interaction icon");
}

agi::InteractionResult Result(Dialog::MessageBoxButtonsOutput result) {
	switch (result) {
		case Dialog::SelectOK: return agi::InteractionResult::Ok;
		case Dialog::SelectCancel: return agi::InteractionResult::Cancel;
		case Dialog::SelectYes: return agi::InteractionResult::Yes;
		case Dialog::SelectNo: return agi::InteractionResult::No;
		default: throw std::logic_error("Unexpected native message box result");
	}
}

class NotificationSink final : public agi::NotificationSink {
	GuiWindow *window;
	agi::ui::WeakLifetime lifetime;

	void Show(std::string const& title, std::string const& message, Dialog::MessageBoxIcons icon) {
		Invoke([window = window, lifetime = lifetime, title, message, icon] {
			if (lifetime.expired())
				return;
			GetCurrentController()->DialogService()->ShowMessageBox(
				window->GetNativeWindow(), ToGac(message), ToGac(title),
				Dialog::DisplayOK, Dialog::DefaultFirst, icon);
		});
	}

	public:
	NotificationSink(GuiWindow& window, agi::ui::WeakLifetime lifetime)
		: window(&window), lifetime(std::move(lifetime)) {}

	void ShowInfo(std::string const& title, std::string const& message) override {
		Show(title, message, Dialog::IconInformation);
	}
	void ShowError(std::string const& title, std::string const& message) override {
		Show(title, message, Dialog::IconError);
	}
	void ShowWarning(std::string const& title, std::string const& message) override {
		Show(title, message, Dialog::IconWarning);
	}
};

class InteractionSink final : public agi::InteractionSink {
	GuiWindow *window;
	agi::ui::WeakLifetime lifetime;

	public:
	InteractionSink(GuiWindow& window, agi::ui::WeakLifetime lifetime)
		: window(&window), lifetime(std::move(lifetime)) {}

	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		return Invoke([window = window, lifetime = lifetime, request] {
			if (lifetime.expired())
				return agi::DefaultInteractionResult(request.buttons);
			return Result(GetCurrentController()->DialogService()->ShowMessageBox(
				window->GetNativeWindow(), ToGac(request.message), ToGac(request.title),
				Buttons(request.buttons), Dialog::DefaultFirst, Icon(request.icon)));
		});
	}
};

vl::WString ResolveDirectory(std::string const& option_name, std::string const& default_path) {
	auto path = default_path;
	if (path.empty() && !option_name.empty())
		path = OPT_GET(option_name)->GetString();
	if (!path.empty() && config::path)
		return vl::WString(config::path->Decode(path).c_str());
	return ToGac(path);
}

void UpdateDirectoryOption(std::string const& option_name, agi::fs::path const& filename) {
	if (filename.empty() || option_name.empty())
		return;
	OPT_SET(option_name)->SetString(config::path && !option_name.starts_with("Path/Last/") ? config::path->Encode(filename.parent_path()) : agi::fs::PathToString(filename.parent_path()));
}

int CALLBACK InitializeDirectoryPicker(HWND window, UINT message, LPARAM, LPARAM data) {
	if (message == BFFM_INITIALIZED && data)
		SendMessageW(window, BFFM_SETSELECTIONW, TRUE, data);
	return 0;
}

class FileDialogService final : public agi::FileDialogService {
	GuiWindow *window;
	agi::ui::WeakLifetime lifetime;

	template <typename Request>
	std::vector<agi::fs::path> SelectFiles(Request const& request,
										   Dialog::FileDialogTypes type, Dialog::FileDialogOptions options) {
		return Invoke([window = window, lifetime = lifetime, request, type, options] {
			std::vector<agi::fs::path> result;
			if (lifetime.expired())
				return result;
			vl::collections::List<vl::WString> selected;
			vl::vint filter_index = 0;
			// GacUI's OPENFILENAME adapter does not specify OFN_NOCHANGEDIR.
			// Keep relative resources/artifacts rooted at the caller's directory.
			auto directory = std::filesystem::current_path();
			auto restore_directory = agi::make_scope_exit([&] {
				// Preserve the original dialog exception during unwinding. The
				// ordinary return path below reports any restoration failure.
				std::error_code error;
				std::filesystem::current_path(directory, error);
			});
			bool accepted = GetCurrentController()->DialogService()->ShowFileDialog(
				window->GetNativeWindow(), selected, filter_index, type,
				ToGac(request.title), ToGac(request.default_filename),
				ResolveDirectory(request.option_name, request.default_path),
				ToGac(request.default_extension), ToGac(request.wildcard), options);
			std::filesystem::current_path(directory);
			restore_directory.release();
			if (accepted) {
				result.reserve(static_cast<std::size_t>(selected.Count()));
				for (vl::vint i = 0; i < selected.Count(); ++i)
					result.emplace_back(selected[i].Buffer());
				if (!result.empty())
					UpdateDirectoryOption(request.option_name, result.front());
			}
			return result;
		});
	}

	public:
	FileDialogService(GuiWindow& window, agi::ui::WeakLifetime lifetime)
		: window(&window), lifetime(std::move(lifetime)) {}

	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const& request) override {
		auto options = Dialog::FileDialogDereferenceLinks;
		if (request.must_exist)
			options = options | Dialog::FileDialogFileMustExist;
		auto paths = SelectFiles(request, Dialog::FileDialogOpen, options);
		return paths.empty() ? agi::fs::path{} : std::move(paths.front());
	}

	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const& request) override {
		auto options = Dialog::FileDialogDereferenceLinks | Dialog::FileDialogAllowMultipleSelection;
		if (request.must_exist)
			options = options | Dialog::FileDialogFileMustExist;
		return SelectFiles(request, Dialog::FileDialogOpen, options);
	}

	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const& request) override {
		auto options = Dialog::FileDialogDereferenceLinks;
		if (request.prompt_overwrite)
			options = options | Dialog::FileDialogPromptOverwriteFile;
		auto paths = SelectFiles(request, Dialog::FileDialogSave, options);
		return paths.empty() ? agi::fs::path{} : std::move(paths.front());
	}

	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const& request) override {
		return Invoke([window = window, lifetime = lifetime, request]() -> agi::fs::path {
			if (lifetime.expired())
				return {};
			auto title = ToGac(request.title);
			auto directory = ResolveDirectory({}, request.default_path);
			BROWSEINFOW info{};
			info.hwndOwner = vl::presentation::windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
			info.lpszTitle = title.Buffer();
			// GacUI initializes the UI thread as COM MTA. The classic picker is
			// supported there; BIF_USENEWUI and IFileDialog require an STA host.
			info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_EDITBOX;
			info.lpfn = InitializeDirectoryPicker;
			info.lParam = reinterpret_cast<LPARAM>(directory.Buffer());
			auto selected = SHBrowseForFolderW(&info);
			auto release = agi::make_scope_exit([&] { CoTaskMemFree(selected); });
			if (!selected)
				return {};
			std::array<wchar_t, 32768> path{};
			if (!SHGetPathFromIDListEx(selected, path.data(), static_cast<DWORD>(path.size()), GPFIDL_DEFAULT))
				throw std::runtime_error("Could not resolve the selected directory");
			return agi::fs::path{path.data()};
		});
	}
};

}

std::shared_ptr<agi::NotificationSink> CreateNotificationSink(GuiWindow& window, agi::ui::WeakLifetime lifetime) {
	return std::make_shared<NotificationSink>(window, std::move(lifetime));
}

std::shared_ptr<agi::InteractionSink> CreateInteractionSink(GuiWindow& window, agi::ui::WeakLifetime lifetime) {
	return std::make_shared<InteractionSink>(window, std::move(lifetime));
}

std::shared_ptr<agi::FileDialogService> CreateFileDialogService(GuiWindow& window, agi::ui::WeakLifetime lifetime) {
	return std::make_shared<FileDialogService>(window, std::move(lifetime));
}

std::shared_ptr<RowClipboard> CreateRowClipboard(GuiWindow& window, agi::ui::WeakLifetime lifetime) {
	auto *form = vl::presentation::windows::GetWindowsForm(window.GetNativeWindow());
	return CreateNativeRowClipboard(reinterpret_cast<std::uintptr_t>(form->GetWindowHandle()), std::move(lifetime));
}
}
