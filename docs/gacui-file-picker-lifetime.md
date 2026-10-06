# GacUI file-picker callback lifetime adaptation

The Release 1.5.0.0 predefined file selector directly attaches two callbacks
to its external view model: SelectedFolderChanged and IsLoadingFilesChanged.
Both capture the FilePickerControlConstructor as a raw pointer. The returned
event tokens are discarded. The view model's asynchronous folder enumeration
retains the model and posts completion to the main thread, so closing and
deleting the picker does not necessarily end the model or its notifications.
Finalizing subscriptions alone does not detach these direct event handlers.

Normal HTTP trials exposed access violations during picker close/reopen.
A matching 6ac546ad EXE/PDB and WER minidump identify the chain:

FileDialogViewModel::RefreshFiles main-thread completion → raw file-picker
IsLoadingFilesChanged callback → GuiScrollView::SetViewPosition/GetViewPosition
→ access violation reading address 0x20.

A later matching 6ac54ab3 image/PDB maps fault RVA 0xAC910B to the same generated
callback's GetIsLoadingFiles virtual call. This is not TXT reader parsing or
the TXT options transaction.

## Narrow repair boundary

The existing fingerprint-checked build-local adaptation in
cmake/GacuiAsyncDelay.cmake gives only these two external-model callbacks a
FilePickerViewModelEvents GuiComponent. The picker owns the component before
event attachment; partial initialization therefore uses the same finalization
path. Component Detach explicitly removes both handlers and releases the
tokens/model before the control tree is destroyed.

The model's background work and normal notifications continue. No callback
is hidden behind a disposal guard, no strong reference retains the picker,
and no generic compiler, header ABI, parsing contract, or submodule is changed.
The upstream Release checkout and gitlink remain clean.

## Origin and maintenance

The loading-files callback was introduced in Release commit
[17636c02d1cc0b8dfd8ba892bbab262fa3aaa3ff](https://github.com/vczh-libraries/Release/commit/17636c02d1cc0b8dfd8ba892bbab262fa3aaa3ff).
The older selected-folder direct callback and asynchronous refresh machinery
were already present in
[f1a46d0fe15a0f33f715ebea18f3fb8393cf59ae](https://github.com/vczh-libraries/Release/commit/f1a46d0fe15a0f33f715ebea18f3fb8393cf59ae).
Aegisub imports the affected Release 1.5.0.0 pin through
5aac6279fa297d108be87f6989c35fdca2f99913.

Regeneration or SDK upgrade must review this adaptation instead of blindly
updating its fingerprint. The build-local replacement is matched exactly once
against the pinned source and does not modify the generated upstream files.

## Central validation

The normal RelWithDebInfo runtime, App and affected native/HTTP fixtures built.
The registered TXT HTTP scenario passed with normal exit and seven actual SDK
file-request entries/returns, including accepted files and cancellation/reopen.
The final options/draft/Manager pixels were reviewed. Five related native suites
and four existing Color/Style/Font/Manager HTTP regressions also passed.
A freshly rebuilt gtest-run and finite 180-second private-desktop gate reported
2825 cases, 2789 passes, 36 existing skips and zero failures/errors.

The TXT fixture delegates the stock SDK selector and uses actual HTTP input;
it does not return canned file-service answers. This validates the predefined
selector boundary, not the platform Win32 file dialog. Failed binaries,
symbols, matching dump, source identities and debugger logs remain in build-local
evidence. Success does not erase those incidents or prove all SDK event owners
are correctly managed; the adaptation remains limited to FilePicker's two events.
