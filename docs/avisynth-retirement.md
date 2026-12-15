# Opening projects that used AviSynth

Aegisub no longer runs AviSynth scripts or loads its plugins. Opening an `.avs` file as audio or video reports an unsupported format, including from recent files. A batch can still open other recognized files. A failed link leaves the subtitle document editable. Saving an ASS copy retains script references. Relative script paths are adjusted when the destination directory changes.

## Reconnect media

1. Keep the original ASS, script and configuration. If the script only selected a source, try the original media. For filters, cuts, frame-rate changes or audio conversion, render the script in a separate trusted environment. Check the output before replacing any links.
2. Open the replacement video and audio explicitly. FFMS2 and LsmasNative still handle ordinary media, including AVI. There is no AviSource, MPEG2Source, DSS2 or DirectShowSource fallback. Use the original stream or a render in place of a DGIndex `.d2v` project.
3. Check duration, frame rate, timecodes, keyframes, selected audio track and sync. Save to a new ASS file and reopen it before retiring the old copy.

An old `Avisynth` or `avs` preference falls back in normal provider order. Opening media does not change that preference. Choose a new provider in Preferences to change it permanently. The previous sample-rate and down-mixer settings do not change either decoder's downmix setting.

## Verification notes

The comparison uses revision `d00f6f748` with the Windows x64 RelWithDebInfo preset. The enabled control advertised AviSynth even when its runtime was unavailable. Both the C and C++ catalog checks failed on that build. Disabling the old option removed the catalog entry but still allowed a script path to reach media probing. The new tests check for an empty attempt list and an unsupported status. The ASS save test also caught a missing project section before the reference preservation change.

The media fixtures include a generated AVI with a Unicode filename, the repository's VFR Opus MKV, a two-track remux and a ten-frame MPEG-2 elementary stream. Both retained video decoders opened the stream and rejected its hand-authored DGIndex v16 project. The SDK has no interactive audio track chooser, so use the CLI track index for the two-track case.

FFMS2-only and LsmasNative-only Windows builds each selected their compiled decoder for AVI video and single-track MKV audio with the legacy `aVs` preference. Both rejected `.AVS` with status 5 and zero attempts. Both exported the same 58 Core symbols as the enabled and disabled controls. Reconfiguring an enabled cache with a missing header directory also passed the Core and host registry smoke tests.

### Acceptance on 2026-12-15

| Environment | Result |
| --- | --- |
| MSVC x64 RelWithDebInfo | The application, CLI help, Core link audit, registry, Core smoke tests and audio timeline passed. The full Google Test run passed 3,281 cases and skipped 20. |
| Windows clang-cl with the existing x64 release dependencies | CTest reported 3,303 cases, 20 skipped and zero failures. Changed-line clang-tidy checks found no new modernize or performance diagnostics. |
| WSLC Linux Clang, FFMS2 | The application built. With fixture setup, Google Test passed 3,002 cases and skipped 23. Core and registry checks passed. The separate font collector test still fails to link wxBase (tracked as `f3rb`). |
| Installed Windows SDK | External static and shared consumers passed. All 58 Core exports matched the baseline. |
| Windows portable ZIP | Clean and legacy caches each produced 1,325 files. Only the two retired DLLs disappeared from the baseline file list. The extracted build passed the CLI media checks. |

On both retained decoders, the first, last and middle frames and the return to frame zero matched across reopen. Keyframe lists matched ffprobe for the AVI and VFR MKV. Headless inspection selected the second audio track, reported fallback without a fabricated attempt, and returned 6 for script video and 7 for script audio.

An isolated Windows desktop exercised mixed startup files, both file pickers, recent-file commands, failed linked opens, editing, cross-directory Save As and reopening. The legacy preferences persisted. The process had no AviSynth module loaded at inspection. Reopening required separate non-media fixtures at the destination due to the existing manual Save As issue described in [the recovery test](../tests/gui-automation/autosave-references-native.md). The script media files stayed in their original directory. Drag and drop was checked through its shared batch loader and source inspection. Installer actions and macOS resources received static review only.

Remaining references serve specific purposes. The provider policy rejects scripts and the preference parser recognizes legacy names. Tests cover aliases, rejection and saved links. Package exclusions and installer cleanup guard upgrades. Obsolete translations and historical benchmark reports describe older versions. The unbuilt CSRI frontend belongs to the vendor tree.

## Deployment and rollback

Remove the obsolete arguments listed in the [build guide](build-clang.md). The SDK registration call remains idempotent until the host finalizes the process registry. Consumers should enumerate the available providers at runtime.

Upgrade and uninstall do not scan for scripts, system installations, custom runtime directories, plugins or indexes. The installer removes only Aegisub's old script association values. To roll back, restore the matching application and portable dependencies in a separate directory. Revert the source, build configuration, tests and package manifest together. Keep user configuration and project copies separate from the rollback.
