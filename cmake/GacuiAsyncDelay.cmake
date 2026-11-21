include_guard(GLOBAL)

# Release 1.5.2.0 snapshots and removes due delays before invoking ordinary
# callbacks. A callback entering the framework's own ShowModal/RunOneCycle loop
# then strands those delays on its outer stack. Claim each delay immediately
# before dispatch instead, just as the pinned runtime already does for tasks.
# Also retire delayed tooltip callbacks with their host/control lifetime, detach
# the shared popup's borrowed content before destroying either owner, and re-fit
# that popup to its content, which a window that only ever grows never does.
# References: Import/GacUI.cpp, SharedAsyncService::ExecuteAsyncTasks,
# GuiControlHost, GuiTooltip and FakeDialogServiceBase::ShowModalDialogAndDelete.
# Keep the submodule untouched; compile only a fingerprint-checked local copy.

function(_aegisub_gacui_replace_once variable before after)
    string(LENGTH "${${variable}}" original_length)
    string(LENGTH "${before}" snippet_length)
    string(REPLACE "${before}" "" without_snippet "${${variable}}")
    string(LENGTH "${without_snippet}" remaining_length)
    math(EXPR removed_length "${original_length} - ${remaining_length}")
    if(NOT removed_length EQUAL snippet_length)
        message(FATAL_ERROR
            "The pinned GacUI adaptation snippet did not match exactly once; review the adaptation")
    endif()
    string(REPLACE "${before}" "${after}" patched "${${variable}}")
    set("${variable}" "${patched}" PARENT_SCOPE)
endfunction()

function(aegisub_prepare_gacui_windows source output)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" _gacui_patched)
    string(REPLACE "\r\n" "\n" _gacui_patched "${_gacui_patched}")
    string(SHA256 source_sha256 "${_gacui_patched}")
    if(NOT source_sha256 STREQUAL "7dde8c85c2f1ce4c2fe804ae9c066ed840e9cc85f354daed56cb8e3d549fd87a")
        message(FATAL_ERROR
            "The pinned GacUI Windows source fingerprint changed; review the Windows adaptations before updating the runtime")
    endif()

    set(before [=[
				NativeSize Convert(Size value)override
				{
					return NativeSize(value.x * dpiX / 96, value.y * dpiY / 96);
				}
]=])
    set(after [=[
				NativeSize Convert(Size value)override
				{
					auto scaleExtent = [](vint extent, vint dpi)
					{
						auto scaled = extent * dpi;
						return scaled / 96 + (scaled % 96 > 0 ? 1 : 0);
					};
					return NativeSize(scaleExtent(value.x, dpiX), scaleExtent(value.y, dpiY));
				}
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    # Combo boxes construct hidden native menus and repeatedly apply their frame
    # properties. Avoid sending SWP_FRAMECHANGED for an unchanged menu style.
    set(before [=[
				bool								customFrameMode = false;
]=])
    set(after [=[
				bool								customFrameMode = false;
				Nullable<bool>							lastAppliedCustomFrameMode;
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
				void InternalSetStyle(LONG_PTR style)
				{
					SetWindowLongPtr(handle, GWL_STYLE, style);
					SetWindowPos(handle, 0, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
				}
]=])
    set(after [=[
				void InternalSetStyle(LONG_PTR style)
				{
					auto frameMode = customFrameMode;
					auto* nativeHandle = handle;
					// The native calls can synchronously dispatch messages that destroy this window.
					auto disposed = flagDisposed;
					lastAppliedCustomFrameMode.Reset();
					SetWindowLongPtr(nativeHandle, GWL_STYLE, style);
					if (!*disposed.Obj() && SetWindowPos(nativeHandle, nullptr, 0, 0, 0, 0,
						SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED) != 0 && !*disposed.Obj())
					{
						lastAppliedCustomFrameMode = frameMode;
					}
				}
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
				void SetStyle(LONG_PTR style, bool available)
				{
					if (available)
					{
						InternalSetStyle(TurnOnStyle(InternalGetStyle(), style));
					}
					else
					{
						InternalSetStyle(TurnOffStyle(InternalGetStyle(), style));
					}
				}
]=])
    set(after [=[
				void SetStyle(LONG_PTR style, bool available)
				{
					auto current = InternalGetStyle();
					auto requested = available ? TurnOnStyle(current, style) : TurnOffStyle(current, style);
					// Changing custom frame mode still requires WM_NCCALCSIZE, even with identical style bits.
					if (windowMode == INativeWindow::Menu && requested == current
						&& lastAppliedCustomFrameMode && lastAppliedCustomFrameMode.Value() == customFrameMode
						&& IsWindowVisible(handle) == 0)
					{
						return;
					}
					InternalSetStyle(requested);
				}
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    # AMD vGPU can return E_OUTOFMEMORY for the first D3D11 hardware device
    # until the WGL driver has a current context. Retry there before selecting WARP.
    _aegisub_gacui_replace_once(_gacui_patched [[#include "GacUI.Windows.h"]] [=[
#include "GacUI.Windows.h"
#include "wgl_context.h"]=])
    set(before [=[
					HRESULT hr = D3D11CreateDevice(
						nullptr,
						driverType,
						nullptr,
						flags,
						featureLevels,
						sizeof(featureLevels) / sizeof(*featureLevels),
						D3D11_SDK_VERSION,
						&device,
						nullptr,
						nullptr);
]=])
    set(after [=[
					auto createDevice = [&] {
						return D3D11CreateDevice(nullptr, driverType, nullptr, flags, featureLevels,
							sizeof(featureLevels) / sizeof(*featureLevels), D3D11_SDK_VERSION,
							&device, nullptr, nullptr);
					};
					HRESULT hr = createDevice();
					if (hr == E_OUTOFMEMORY && driverType == D3D_DRIVER_TYPE_HARDWARE && !device && !wglGetCurrentContext())
					{
						aegisub::gacui::WglContext context;
						if (!context.Create() && wglMakeCurrent(context.Dc(), context.Handle()))
							hr = createDevice();
					}
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    get_filename_component(output_directory "${output}" DIRECTORY)
    file(MAKE_DIRECTORY "${output_directory}")
    set(template "${output}.in")
    file(WRITE "${template}" "${_gacui_patched}")
    configure_file("${template}" "${output}" COPYONLY)
endfunction()

function(aegisub_prepare_gacui_windows_paths source output)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" _gacui_patched)
    string(REPLACE "\r\n" "\n" _gacui_patched "${_gacui_patched}")
    string(SHA256 source_sha256 "${_gacui_patched}")
    if(NOT source_sha256 STREQUAL "22c3826fa4a09bee10827ac5195f0a347f60a53f106f8b9c80c7ece95383a56d")
        message(FATAL_ERROR
            "The pinned VlppOS Windows source fingerprint changed; review the path adaptation before updating the runtime")
    endif()

    set(before [=[
				if (fullPath != L"")
				{
					if (fullPath.Length() < 2 || fullPath[1] != L':')
					{
						wchar_t buffer[MAX_PATH + 1] = { 0 };
						auto result = GetCurrentDirectory(sizeof(buffer) / sizeof(*buffer), buffer);
						if (result > MAX_PATH + 1 || result == 0)
						{
							throw ArgumentException(L"Failed to call GetCurrentDirectory.", L"vl::filesystem::FilePath::Initialize", L"");
						}
						fullPath = WString(buffer) + L"\\" + fullPath;
					}
					{
						wchar_t buffer[MAX_PATH + 1] = { 0 };
						if (fullPath.Length() == 2 && fullPath[1] == L':')
						{
							fullPath += L"\\";
						}
						auto result = GetFullPathName(fullPath.Buffer(), sizeof(buffer) / sizeof(*buffer), buffer, NULL);
						if (result > MAX_PATH + 1 || result == 0)
						{
							throw ArgumentException(L"The path is illegal.", L"vl::filesystem::FilePath::FilePath", L"_filePath");
						}

						{
							wchar_t shortPath[MAX_PATH + 1];
							wchar_t longPath[MAX_PATH + 1];
							if (GetShortPathName(buffer, shortPath, MAX_PATH) > 0)
							{
								if (GetLongPathName(shortPath, longPath, MAX_PATH) > 0)
								{
									memcpy(buffer, longPath, sizeof(buffer));
								}
							}
						}
						fullPath = buffer;
					}
				}
]=])
    set(after [=[
				if (fullPath != L"")
				{
					if (fullPath.Length() < 2 || fullPath[1] != L':')
					{
						auto bufferSize = GetCurrentDirectory(0, nullptr);
						Array<wchar_t> buffer(bufferSize);
						auto result = bufferSize ? GetCurrentDirectory(bufferSize, &buffer[0]) : 0;
						if (result == 0 || result >= bufferSize)
						{
							throw ArgumentException(L"Failed to call GetCurrentDirectory.", L"vl::filesystem::FilePath::Initialize", L"");
						}
						fullPath = WString::CopyFrom(&buffer[0], result) + L"\\" + fullPath;
					}
					{
						if (fullPath.Length() == 2 && fullPath[1] == L':')
						{
							fullPath += L"\\";
						}
						auto bufferSize = GetFullPathName(fullPath.Buffer(), 0, nullptr, nullptr);
						Array<wchar_t> buffer(bufferSize);
						auto result = bufferSize ? GetFullPathName(fullPath.Buffer(), bufferSize, &buffer[0], nullptr) : 0;
						if (result == 0 || result >= bufferSize)
						{
							throw ArgumentException(L"The path is illegal.", L"vl::filesystem::FilePath::FilePath", L"_filePath");
						}
						fullPath = WString::CopyFrom(&buffer[0], result);

						auto shortSize = GetShortPathName(fullPath.Buffer(), nullptr, 0);
						if (shortSize > 0)
						{
							Array<wchar_t> shortPath(shortSize);
							auto shortLength = GetShortPathName(fullPath.Buffer(), &shortPath[0], shortSize);
							if (shortLength >= shortSize)
							{
								throw ArgumentException(L"Failed to call GetShortPathName.", L"vl::filesystem::FilePath::Initialize", L"");
							}
							if (shortLength > 0)
							{
								auto longSize = GetLongPathName(&shortPath[0], nullptr, 0);
								if (longSize > 0)
								{
									Array<wchar_t> longPath(longSize);
									auto longLength = GetLongPathName(&shortPath[0], &longPath[0], longSize);
									if (longLength >= longSize)
									{
										throw ArgumentException(L"Failed to call GetLongPathName.", L"vl::filesystem::FilePath::Initialize", L"");
									}
									if (longLength > 0)
									{
										fullPath = WString::CopyFrom(&longPath[0], longLength);
									}
								}
							}
						}
					}
				}
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")
    get_filename_component(output_directory "${output}" DIRECTORY)
    file(MAKE_DIRECTORY "${output_directory}")
    set(template "${output}.in")
    file(WRITE "${template}" "${_gacui_patched}")
    configure_file("${template}" "${output}" COPYONLY)
endfunction()

function(aegisub_prepare_gacui_async_delay source output)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" _gacui_patched)
    # Git checkout line-ending policy must not change the pinned fingerprint.
    string(REPLACE "\r\n" "\n" _gacui_patched "${_gacui_patched}")
    string(SHA256 source_sha256 "${_gacui_patched}")
    if(NOT source_sha256 STREQUAL "dc458f7f7ce698fa1566b31dab1d9e0d57e3b35678fc4067f6ddb2ed3e8105f9")
        message(FATAL_ERROR
            "The pinned GacUI source fingerprint changed; review GacuiAsyncDelay.cmake before updating the runtime")
    endif()

    # Rooted and drive-relative input still needs Windows path composition:
    # https://github.com/vczh-libraries/GacUI/issues/119
    set(before [=[
#include "GacUI.h"
]=])
    set(after [=[
#include <filesystem>
#include "GacUI.h"
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
					selectedPaths.Select([wd](auto path)
					{
						return filesystem::FilePath::IsAbsolutePath(path) ? filesystem::FilePath(path) : wd / path;
					})
]=])
    set(after [=[
					selectedPaths.Select([wd](auto path)
					{
						auto directory = std::filesystem::path(wd.GetFullPath().Buffer());
						// FilePath trims drive-root separators: https://github.com/vczh-libraries/GacUI/issues/119
						if (directory.has_root_name() && !directory.has_root_directory() && directory.relative_path().empty())
						{
							directory /= L"\\";
						}
						auto resolved = directory / std::filesystem::path(path.Buffer());
						return filesystem::FilePath(resolved.c_str());
					})
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
						item->status=INativeDelay::Executing;
						executableDelayItems.Add(item);
						delayItems.RemoveAt(i);
]=])
    set(after [=[
						// Leave unstarted delays pending for nested modal loops.
						executableDelayItems.Add(item);
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
			for (auto item : executableDelayItems)
			{
				if(item->executeInMainThread)
]=])
    set(after [=[
			for (auto item : executableDelayItems)
			{
				bool execute = false;
				SPIN_LOCK(taskListLock)
				{
					// Another callback may already have executed, cancelled or
					// delayed this snapshot entry while running a nested loop.
					if (item->status == INativeDelay::Pending &&
						DateTime::UtcTime() >= item->executeUtcTime &&
						delayItems.Remove(item.Obj()))
					{
						item->status = INativeDelay::Executing;
						execute = true;
					}
				}
				if (!execute) continue;
				if(item->executeInMainThread)
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")


    # Tooltip delays borrow a host/control, but the pinned runtime neither
    # cancels them on destruction nor retains its mouse-leave close delay.
    # Preserve the framework's own disposal flags for independently removed
    # controls and retire all host-owned timers before releasing its tree.
    set(before [=[
							GetApplication()->DelayExecuteInMainThread([=]()
							{
								currentOwner->CloseTooltip();
							}, TooltipDelayCloseTime);
]=])
    set(after [=[
							auto flag = currentOwner->GetDisposedFlag();
							tooltipCloseDelay = GetApplication()->DelayExecuteInMainThread([currentOwner, flag]()
							{
								if (!flag->IsDisposed()) currentOwner->CloseTooltip();
							}, TooltipDelayCloseTime);
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
						tooltipOpenDelay = GetApplication()->DelayExecuteInMainThread([this]()
						{
							GuiControl* owner = GetTooltipOwner(tooltipLocation);
							if (owner)
							{
								Point offset = owner->GetBoundsComposition()->GetGlobalBounds().LeftTop();
								Point p(tooltipLocation.x - offset.x, tooltipLocation.y - offset.y + 24);
								owner->DisplayTooltip(p);
								tooltipOpenDelay = 0;

								tooltipCloseDelay = GetApplication()->DelayExecuteInMainThread([this, owner]()
								{
									owner->CloseTooltip();
								}, TooltipDelayLifeTime);
							}
						}, TooltipDelayOpenTime);
]=])
    set(after [=[
						tooltipOpenDelay = GetApplication()->DelayExecuteInMainThread([this, flag = GetDisposedFlag()]()
						{
							if (flag->IsDisposed()) return;
							tooltipOpenDelay = 0;
							GuiControl* owner = GetTooltipOwner(tooltipLocation);
							if (owner)
							{
								auto ownerFlag = owner->GetDisposedFlag();
								Point offset = owner->GetBoundsComposition()->GetGlobalBounds().LeftTop();
								Point p(tooltipLocation.x - offset.x, tooltipLocation.y - offset.y + 24);
								owner->DisplayTooltip(p);
								if (flag->IsDisposed() || ownerFlag->IsDisposed()) return;

								tooltipCloseDelay = GetApplication()->DelayExecuteInMainThread([owner, ownerFlag]()
								{
									if (!ownerFlag->IsDisposed()) owner->CloseTooltip();
								}, TooltipDelayLifeTime);
							}
						}, TooltipDelayOpenTime);
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
			GuiControlHost::~GuiControlHost()
			{
				FinalizeInstanceRecursively(this);
]=])
    set(after [=[
			GuiControlHost::~GuiControlHost()
			{
				if (tooltipOpenDelay)
				{
					tooltipOpenDelay->Cancel();
					tooltipOpenDelay = 0;
				}
				if (tooltipCloseDelay)
				{
					tooltipCloseDelay->Cancel();
					tooltipCloseDelay = 0;
				}
				FinalizeInstanceRecursively(this);
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
			void GuiApplication::RegisterPopupClosed(GuiPopup* popup)
			{
				openingPopups.Remove(popup);
			}
]=])
    set(after [=[
			void GuiApplication::RegisterPopupClosed(GuiPopup* popup)
			{
				openingPopups.Remove(popup);
				if (popup == sharedTooltipControl)
				{
					sharedTooltipOwner = nullptr;
					sharedTooltipHovering = false;
					sharedTooltipClosing = false;
				}
			}
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    # Native destruction can bypass Closed. Retire popup registration and
    # detach tooltip content while the logical controls are still alive.
    # https://github.com/vczh-libraries/GacUI/issues/119
    set(before [=[
					if (auto nativeWindow = window->GetNativeWindow())
					{
						windowMap.Add(nativeWindow, window);
					}
]=])
    set(after [=[
					if (auto nativeWindow = window->GetNativeWindow())
					{
						windowMap.Add(nativeWindow, window);
					}
					else if (auto popup = dynamic_cast<GuiPopup*>(window))
					{
						RegisterPopupClosed(popup);
						popup->popupType = -1;
						popup->hasPopupOwner = false;
						popup->closingForOwner = false;
						if (auto tooltip = dynamic_cast<GuiTooltip*>(popup))
						{
							tooltip->SetTemporaryContentControl(nullptr);
						}
					}
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
			GuiWindow::~GuiWindow()
			{
				GetApplication()->CloseOwnedPopups(GetNativeWindow());
]=])
    set(after [=[
			GuiWindow::~GuiWindow()
			{
				// Native teardown precedes the base destructor: https://github.com/vczh-libraries/GacUI/issues/119
				if (tooltipOpenDelay)
				{
					tooltipOpenDelay->Cancel();
					tooltipOpenDelay = 0;
				}
				if (tooltipCloseDelay)
				{
					tooltipCloseDelay->Cancel();
					tooltipCloseDelay = 0;
				}
				GetApplication()->CloseOwnedPopups(GetNativeWindow());
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
			GuiTooltip::~GuiTooltip()
			{
				GetCurrentController()->CallbackService()->UninstallListener(this);
]=])
    set(after [=[
			GuiTooltip::~GuiTooltip()
			{
				// The originating control owns this content even when another
				// window replaces the application's shared native tooltip.
				SetTemporaryContentControl(nullptr);
				GetCurrentController()->CallbackService()->UninstallListener(this);
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    # The shared popup is reused by every tooltip of a window, but a window only
    # ever grows: the render pass keeps max(current bounds, content minimum).
    # Re-applying the current size therefore leaves a longer help text's box
    # around after a shorter one replaces it, so re-fit to the content instead.
    set(before [=[
			void GuiTooltip::GlobalTimer()
			{
				SetClientSize(GetClientSize());
			}
]=])
    set(after [=[
			void GuiTooltip::GlobalTimer()
			{
				auto size = containerComposition->GetCachedMinSize();
				auto const preferred = containerComposition->GetPreferredMinSize();
				if (size.x < preferred.x) size.x = preferred.x;
				if (size.y < preferred.y) size.y = preferred.y;
				if (size != GetClientSize()) SetClientSize(size);
			}
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
				if (sharedTooltipOwnerWindow != ownerWindow)
				{
					delete sharedTooltipControl;
]=])
    set(after [=[
				// UnregisterWindow invalidates the owner-specific template cache.
				// The same live owner also needs a new tooltip after native destruction.
				if (sharedTooltipOwnerWindow != ownerWindow ||
					(sharedTooltipControl && !sharedTooltipControl->GetNativeWindow()))
				{
					delete sharedTooltipControl;
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
			void GuiComboBoxListControl::SetSelectedIndex(vint value)
			{
				if (selectedIndex != value)
				{
					if (0 <= value && value < containedListControl->GetItemProvider()->Count())
					{
						DisplaySelectedContent(value);
					}
				}
				GetSubMenu()->Hide();
			}

]=])
    set(after [=[
			void GuiComboBoxListControl::SetSelectedIndex(vint value)
			{
				if (value == -1) containedListControl->ClearSelection();
				if (selectedIndex != value)
				{
					if (value == -1 || (0 <= value && value < containedListControl->GetItemProvider()->Count()))
					{
						DisplaySelectedContent(value);
					}
				}
				GetSubMenu()->Hide();
			}

]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
				case VKEY::KEY_RETURN:
					if (!arguments.autoRepeatKeyDown)
					{
						DisplaySelectedContent(containedListControl->GetSelectedItemIndex());
						GetSubMenu()->Hide();
						arguments.handled = true;
					}
					break;
]=])
    set(after [=[
				case VKEY::KEY_RETURN:
					if (!arguments.autoRepeatKeyDown)
					{
						auto index = containedListControl->GetSelectedItemIndex();
						if (index >= 0) DisplaySelectedContent(index);
						GetSubMenu()->Hide();
						arguments.handled = true;
					}
					break;
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
		{
			auto __vwsn_event_handler_ = vl::Func(::vl_workflow_global::__vwsnf50_GuiFakeDialogServiceUI_gaclib_controls_FilePickerControlConstructor___vwsn_gaclib_controls_FilePickerControl_Initialize_(this));
			::vl::__vwsn::EventAttach(::vl::__vwsn::This(this->__vwsn_precompile_30.Obj())->SelectedFolderChanged, __vwsn_event_handler_);
		}
		{
			auto __vwsn_event_handler_ = vl::Func(::vl_workflow_global::__vwsnf51_GuiFakeDialogServiceUI_gaclib_controls_FilePickerControlConstructor___vwsn_gaclib_controls_FilePickerControl_Initialize_(this));
			::vl::__vwsn::EventAttach(::vl::__vwsn::This(this->__vwsn_precompile_30.Obj())->FileOperationsChanged, __vwsn_event_handler_);
		}
		{
			auto __vwsn_event_handler_ = vl::Func(::vl_workflow_global::__vwsnf52_GuiFakeDialogServiceUI_gaclib_controls_FilePickerControlConstructor___vwsn_gaclib_controls_FilePickerControl_Initialize_(this));
			::vl::__vwsn::EventAttach(::vl::__vwsn::This(this->__vwsn_precompile_30.Obj())->IsLoadingFilesChanged, __vwsn_event_handler_);
		}
]=])
    set(after [=[
		{
			class FilePickerViewModelEvents final : public ::vl::presentation::controls::GuiComponent
			{
				::vl::Ptr<::vl::presentation::IFileDialogViewModel> viewModel;
			public:
				::vl::Ptr<::vl::reflection::description::IEventHandler> selectedFolderHandler;
				::vl::Ptr<::vl::reflection::description::IEventHandler> fileOperationsHandler;
				::vl::Ptr<::vl::reflection::description::IEventHandler> loadingFilesHandler;

				explicit FilePickerViewModelEvents(::vl::Ptr<::vl::presentation::IFileDialogViewModel> const& model)
					:viewModel(model)
				{
				}

				void Detach(::vl::presentation::controls::GuiInstanceRootObject*) override
				{
					::vl::__vwsn::EventDetach(viewModel->SelectedFolderChanged, selectedFolderHandler);
					::vl::__vwsn::EventDetach(viewModel->FileOperationsChanged, fileOperationsHandler);
					::vl::__vwsn::EventDetach(viewModel->IsLoadingFilesChanged, loadingFilesHandler);
					selectedFolderHandler = nullptr;
					fileOperationsHandler = nullptr;
					loadingFilesHandler = nullptr;
					viewModel = nullptr;
				}
			};

			auto events = new FilePickerViewModelEvents(this->__vwsn_precompile_30);
			this->self->AddComponent(events);
			events->selectedFolderHandler = ::vl::__vwsn::EventAttach(this->__vwsn_precompile_30->SelectedFolderChanged,
				vl::Func(::vl_workflow_global::__vwsnf50_GuiFakeDialogServiceUI_gaclib_controls_FilePickerControlConstructor___vwsn_gaclib_controls_FilePickerControl_Initialize_(this)));
			events->fileOperationsHandler = ::vl::__vwsn::EventAttach(this->__vwsn_precompile_30->FileOperationsChanged,
				vl::Func(::vl_workflow_global::__vwsnf51_GuiFakeDialogServiceUI_gaclib_controls_FilePickerControlConstructor___vwsn_gaclib_controls_FilePickerControl_Initialize_(this)));
			events->loadingFilesHandler = ::vl::__vwsn::EventAttach(this->__vwsn_precompile_30->IsLoadingFilesChanged,
				vl::Func(::vl_workflow_global::__vwsnf52_GuiFakeDialogServiceUI_gaclib_controls_FilePickerControlConstructor___vwsn_gaclib_controls_FilePickerControl_Initialize_(this)));
		}
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")

    set(before [=[
			void GuiGraphicsHost::KeyDown(const NativeWindowKeyInfo& info)
			{
				if (altActionManager->KeyDown(info)) { return; }
				if (tabActionManager->KeyDown(info, focusedComposition)) { return; }
				if(shortcutKeyManager && shortcutKeyManager->Execute(info)) { return; }
]=])
    set(after [=[
			void GuiGraphicsHost::KeyDown(const NativeWindowKeyInfo& info)
			{
				bool shortcutChecked = false;
				if (info.alt && shortcutKeyManager)
				{
					shortcutChecked = true;
					auto flag = controlHost->GetDisposedFlag();
					if (shortcutKeyManager->Execute(info))
					{
						if (!flag->IsDisposed()) altActionManager->CloseAltHost();
						return;
					}
					if (flag->IsDisposed()) return;
				}
				if (altActionManager->KeyDown(info)) { return; }
				if (tabActionManager->KeyDown(info, focusedComposition)) { return; }
				if(!shortcutChecked && shortcutKeyManager && shortcutKeyManager->Execute(info)) { return; }
]=])
    _aegisub_gacui_replace_once(_gacui_patched "${before}" "${after}")
    get_filename_component(output_directory "${output}" DIRECTORY)
    file(MAKE_DIRECTORY "${output_directory}")
    # configure_file preserves the C++ output timestamp when content is equal.
    # A build-local copy also supports the project's CMake 3.16 floor without
    # interpreting source contents or adding a newline to the generated file.
    set(template "${output}.in")
    file(WRITE "${template}" "${_gacui_patched}")
    configure_file("${template}" "${output}" COPYONLY)
endfunction()
