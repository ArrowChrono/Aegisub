# Directory watch acceptance record

The GUI uses the .NET 11 NativeAOT directory watch service on all platforms. The maintainer selected it after the Windows comparison and deferred further Linux and macOS verification. Only the Windows scenarios listed here have been checked since retirement.

Baseline is 14c7f6343 (includes 977742011 and the f55w regression). Tests run in private temporary directories. An explicitly selected recursive inventory directory is a trusted tree. A subtitle path, the parent of a dropped file, and a common prefix of several sources give no permission to observe a tree. Never recursively watch a drive, share root or home directory. Directory links require separate coverage. No guarantee applies when every ancestor is inaccessible.

## Gates fixed before measuring the candidate

The following ceilings were set before the comparison. Compare fresh RelWithDebInfo x64 processes on the same host. Require no new move failures, no events from moved copies, one catch-up per burst, independent cancellation and no surviving subscriptions. Allow up to 10 MiB installed and 5 MiB compressed, 32 MiB incremental private bytes for the first subscription (including resident runtime), 100 ms cold subscribe, 500 ms quiet-path change or recovery and 1 s shutdown. At 100 distinct directories require fewer worker threads and handles than the original per-directory implementation, and no growth in live watchers after cancellation. The original cross-platform acceptance scope was narrowed to Windows for the switch.

## Windows x64 baseline

The historical `directory_watch_probe.windows_baseline` measured the original implementation. Without a watcher, creation, deletion, moving subs and replacing project succeeded. With the original Windows backend moving subs and deleting succeeded, moving project failed with Windows error 5. One subscription added 4 handles, 1 thread and 24 KiB private bytes (115 µs start, 185 µs stop). Both 100 subscriptions sharing a directory and 100 distinct directories added 400 handles and 100 threads, about 11.4 MiB private bytes. Stopping returned handles and threads to baseline in 8.6 ms. The original inventory implementation failed both new warning and isolated failure tests. The existing explicit rebind and healthy overflow cases passed.

## Reproduction

Install SDK 11 and the NativeAOT prerequisites for the target architecture. Build `Aegisub` and `test-aegisub`. The default build stages the published shared library beside each executable. The [Linux vcpkg Release build](build-clang.md#builder-and-nativeaot) and the [experimental Windows static build](#experimental-windows-static-build) embed the same private ABI. Run `dotnet run --project managed/Aegisub.Runtime.Tests -c Release` for virtual time, fault injection and temporary-directory tests. Use an unprivileged account on Linux to exercise denial and restoration of read access. Run `gtest-run --gtest_filter=directory_watch*.*:watched_file.*:reload_external_changes_policy.*` for lifecycle and recovery. Use the [private desktop driver](../tests/gui-automation/font-usage-inventory-native.md) with `--watch-recovery` for GUI verification.

The former Windows backend, Boost.Asio IOCP comparison, and cold-process probes are available in commit `39db07f7f`. Results below refer to that comparison or to the earlier candidate builds indicated.

## Pre-retirement observations

Windows 11 x64, RelWithDebInfo with Plugin Bridge off, .NET SDK 11.0.101, Release NativeAOT. The portable ZIP contains a single 1,635,840-byte library (793,649 compressed) and no runtime PDB. Missing and mismatched versions failed the build-file packaging check. An OFF cache excluded the stale DLL. The installed component and test runner passed the four ABI and filesystem tests in an offline Windows Sandbox with app-local VC145 CRT files for the C++ runner. No .NET installation or provisioning was used. This checks the helper in a clean environment. An earlier portable CLI `--help` run exited successfully in a fresh offline sandbox. The private GUI host in a subsequent sandbox exited at startup with `0xC0000135`. The system dialog identified the missing `VCRUNTIME140_1.dll`. Both the default and candidate executables directly import the VC++ runtime. The portable package had those DLLs only under `LuaLS/bin`. GUI testing proceeded after copying those files beside the executable in the guest. This leaves clean GUI startup unresolved (task `q4vn`).

| Fresh process, consecutive layouts | Start | Stop | Handle increase | Additional threads |
| --- | ---: | ---: | ---: | ---: |
| Local, first subscription including load | 3.56 ms | 0.12 ms | 41 | 3 |
| Local, 100 shared | 2.32 ms | 1.14 ms | 11 | 0 |
| Local, 100 distinct | 8.88 ms | 2.58 ms | 108 | 0 |
| Recursive project, 100 shared | 5.71 ms | 1.30 ms | 8 | 0 |
| Recursive project, 100 distinct | 7.41 ms | 1.20 ms | 8 | 0 |

Single-run snapshots after the remount fix, relative to the preceding stop or initial sample. Private bytes grew from 10,260,480 to 11,812,864 at the first subscribe and measured 11,837,440 after the first stop. At the end 17,915,904 bytes, 224 handles and 26 threads remained against initial 168 handles and 20 threads. This includes resident runtime and pooled resources. Controlled cancellation returned the physical watcher count to zero. First implementation took 1.78 s to release 100 recursive subscriptions because every cancellation probed every remaining directory. The corrected implementation retains unchanged coverage and has a regression check for redundant probes.

## Experimental Windows static build

`static-aot-x64` uses the static CRT and libraries, selects the [Windows ICU overlay](../cmake/vcpkg-ports/README.md) and links the runtime into the GUI and integration test hosts. Keep the default host triplet for build tools. The release-only target triplet has no Debug CRT libraries. Use Release or RelWithDebInfo. Targeting RS3 headers does not establish compatibility with Windows 10 build 16299.

```powershell
cmake --preset static-aot-x64
cmake --build build-dir/static-aot --config RelWithDebInfo --target Aegisub test-aegisub-all --parallel
dotnet run --project managed/Aegisub.Runtime.Tests -c Release
```

Static hosting depends on .NET SDK implementation details outside the supported NativeAOT shared-library contract. After SDK upgrades, publish from a clean tree. Compare the generated `watch/win-x64/<configuration>/host.rsp` with the SDK's native link inputs. Check the DLL bootstrapper, workstation GC, compression and system libraries, excluding the DLL entry stub. Verify `aegisub_watch_get_api` and `aegisub_zip_get_api` in the archive. Check that `aegisub_discord_get_api` is present only when `WITH_DISCORD_PRESENCE` is enabled. Check that `scenechange_provider_get_api` follows `WITH_SCENECHANGE`. For distribution with WWXD, retain the exact SceneChangeSharp source identified in the Windows notices, the matching Aegisub source, and the build scripts and toolchain inputs for the combined binary. Before distributing a static build, verify GPL compatibility of all linked components and provide complete corresponding source with the binaries. Investigate any CRT or duplicate symbol diagnostic before proceeding. Repeat the native recovery tests and ZIP tests without a runtime DLL, run the private desktop recovery scenario and exercise both SceneChange providers through shutdown. Retain the shared runtime configuration if the host contract changes.

For the Windows x64 application package, see [portable staging and release checks](windows-static-package.md).

## Windows C++ and NativeAOT comparison

Three fresh processes per implementation ran the same x64 RelWithDebInfo test executable with Plugin Bridge off. The order rotated each round. The table gives medians. The first subscription includes lazy driver creation. Subsequent resource deltas are relative to the preceding cancellation. The original baseline measures a physical watcher per request and has no group recovery. Both candidates use the same service, temporary paths, group requests, dispatch and measurement code.

| Measurement | Original C++ | C++ with Asio and IOCP | .NET 11 NativeAOT |
| --- | ---: | ---: | ---: |
| First subscription | 0.244 ms | 1.028 ms | 3.874 ms |
| First private memory increase | 108 KiB | 268 KiB | 1,868 KiB |
| First additional handles / threads | 4 / 1 | 14 / 2 | 42 / 4 |
| 100 shared, subscribe / cancel | 5.737 / 9.405 ms | 5.835 / 3.500 ms | 2.765 / 1.584 ms |
| 100 shared, additional handles / threads | 400 / 100 | 9 / 0 | 9 / 0 |
| 100 distinct, subscribe / cancel | 6.439 / 10.151 ms | 11.251 / 6.217 ms | 9.098 / 2.280 ms |
| 100 distinct, additional handles / threads | 400 / 100 | 108 / 0 | 108 / 0 |
| 100 distinct under a recursive project, subscribe / cancel | N/A | 10.158 / 3.274 ms | 5.893 / 1.287 ms |
| Same recursive project, additional handles / threads | N/A | 8 / 0 | 8 / 0 |
| Service shutdown after all cancellations | N/A | 0.233 ms | 0.017 ms |

Cold subscription ranges were 0.239–0.307 ms, 0.986–1.091 ms and 3.527–3.890 ms respectively. The 100-directory registration ranges overlap. C++ cancellation took 4.989–6.589 ms compared with 2.124–2.534 ms for NativeAOT. The C++ driver uses one application worker and serializes synchronous subscription changes on it. The thread column counts the entire process, including framework threads. Both candidates returned the 108 additional handles on cancellation. Shutdown left median process deltas of 15 handles and 0 threads for C++ and 56 handles and 6 threads for NativeAOT. These snapshots include process-wide resources. NativeAOT stays loaded.

Three consecutive service lifetimes in one test process left 183, 183 and 183 handles with C++ and 224, 225 and 226 with NativeAOT. To distinguish process growth from retained directory coverage, a standalone probe linked the same driver objects. Each of seven rounds subscribed and cancelled 100 shared and 100 distinct targets in both layouts. An exclusive directory open first detected an active watch. After shutdown and 500 ms, exclusive opens succeeded on the test root, project and all 100 children in every round for both drivers. Post-close handle counts stayed at 146 for C++ and 176 for NativeAOT. C++ private memory ranged from 2.04 to 2.36 MiB. NativeAOT grew from 9.36 MiB in round one to 19.89 MiB in round three, then varied between 19.91 and 21.10 MiB. The cause of the small handle increase in the test runner was not isolated. These bounded probes found no retained directory locks.

The shared recovery tests verified independent cancellation, nested delivery, early writes, later writes, moved-copy filtering, project replacement and queued shutdown. In the full suite local recovery took 156 and 154 ms for C++, 156 and 155 ms for NativeAOT. An exclusive handle blocked one directory in a two-directory inventory. Each service diagnosed the blocked path, delivered a healthy sibling change, recovered after release without a rename, and reported a subsequent write. The candidate test run passed 3,217 tests and skipped 38. The OFF build excluded both candidate drivers and passed all nine selected watcher tests. The C++ comparison has no GUI deployment, non-Windows implementation or separate virtual-clock suite.

## Windows move boundaries

| Open handles or subscriptions | Move subs | Move project |
| --- | --- | --- |
| No watch | Succeeded | Succeeded |
| Original C++, C++ comparison or NativeAOT, local | Succeeded | Access denied (5) |
| C++ comparison or NativeAOT, explicit recursive project | Succeeded | Succeeded |

A separate sandbox probe opened a single directory with `CreateFileW` and read, write and delete sharing. It issued no notification requests. With only project open the move succeeded. With only subs open Windows refused to move project. Closing that handle immediately allowed the move. An extra parent watch cannot change the sharing consequences of the child handle. A refused move leaves the path unchanged and gives recovery no replacement to bind. This matches the original backend. The accepted boundary for ordinary subtitles is the containing directory. An explicit recursive scope must still permit moving the whole project.

With an explicitly recursive inventory and a subtitle sharing that tree, replacing the project led to one inventory update and one subtitle callback. Local directory recovery took 153 ms in both rounds of the Windows suite after the remount fix. Writes to the moved copy and sibling noise did not trigger a reload.

## Where the .NET library stops

The [adapter](../managed/Aegisub.Runtime/FileSource.cs) uses the .NET 11 `FileSystemWatcher` library. NativeAOT compiles that code into the helper. Hosting CoreCLR would change deployment and startup. The application still has to decide which logical paths to retain and when to request a disk check.

- [Windows](https://github.com/dotnet/runtime/blob/v11.0.1/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.Windows.cs#L241) handles asynchronous completion, cancellation, buffer overflow and rename parsing. A watcher can stay enabled after its volume disappears without delivering any further events.
- [Linux](https://github.com/dotnet/runtime/blob/v11.0.1/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.Linux.cs#L259) registers inotify watches and reports registration failures through `Error`. The adapter captures an error delivered during startup as a failed open. The same bounded retry policy applies to exceptions from any platform. The service never registers an inotify watch itself.
- [Linux root moves](https://github.com/dotnet/runtime/blob/v11.0.1/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.Linux.cs#L661) and [macOS root changes](https://github.com/dotnet/runtime/blob/v11.0.1/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.OSX.cs#L442) can reach the adapter through `Error`. A missing-root exception and a parent rename are both structural hints. The first can rebind coverage, and group debounce combines both into one catch-up. No ordering of the two streams is required.

## Windows volume loss

An offline Windows Sandbox attached a private 96 MiB NTFS virtual disk, subscribed to a file, verified a write, detached the disk and confirmed that the path became inaccessible. Reattaching the same disk restored the path and drive letter. No ancestor was observable during the outage. Two runs lost subsequent writes even after retrying the same subscription. The second run also showed that cancelling and subscribing again worked and that the drive letter pointed at a different device.

Two additional offline runs used the unmodified .NET 11.0.1 `FileSystemWatcher` on CoreCLR with dynamic compilation enabled, without the Aegisub service. Each received the initial write. After remount the watcher still reported `EnableRaisingEvents == true` and no error. An append and another append after setting the property to `true` each went unreported for 2.5 seconds. Setting it to `false` then `true` restored notification for a fresh append in both runs. Unconditionally restarting every watcher on ordinary subscription changes would rebuild healthy shared coverage and still require the application to schedule catch-up.

On initial root binding the Windows adapter now captures the current drive mapping with [QueryDosDeviceW](https://learn.microsoft.com/windows/win32/api/fileapi/nf-fileapi-querydosdevicew). A new or updated subscription checks that mapping before reusing coverage. A change takes the existing root replacement path for every subscriber on the affected drive. The controlled two-consumer test failed before the fix. It verifies stable mapping reuse, one catch-up per consumer, rejection of stale callbacks and later writes. Both runs with the corrected installed DLL received one catch-up on explicit retry and one later write. Reattaching the volume alone produced no notification. There is no polling, and the device check cannot detect a remount with an identical mapping or a lost UNC session.

The IOCP comparison recovered on explicit retry in two further offline volume runs. The installed NativeAOT helper did so in one additional run. All three produced one catch-up, reported an independent later write and passed cancellation followed by resubscription. None recovered from the remount alone.

## Noise and kernel overflow

A separate process used the private ABI directly. It wrote the target once, then created 500 unrelated files beside it and 500 under a sibling directory. Delivery took 166 ms locally and 167 ms under a scoped tree on Windows, and 152–153 ms locally on Linux. The write streams lasted 8.46 s, 7.87 s and 1.15–1.35 s respectively. Each run received one change during the stream and one for a later target write, with no extra callback during the 400 ms observation after cancellation.

In the Windows sandbox a probe paused its own subscribed child and created 2,048 long-named unrelated files beside an unchanged target. A single unrelated control file generated no callback. After the burst the installed DLL delivered one catch-up 187 ms after resume and a later target write in 172 ms. A write after cancellation was ignored. This exercises real buffer pressure. The ABI reports a dirty group and does not expose the underlying Windows overflow code or a rebind count. The controlled tests distinguish overflow from terminal errors.

A second Windows probe linked the optimized driver objects and repeated the 1,000 unrelated writes in separate processes. The first local and recursive deliveries took 155 and 158 ms for C++ and 165 and 152 ms for NativeAOT during streams lasting over 7.7 s. Continuous inventory writes for about 1.66 s produced a first delivery at 1,002 and 1,003 ms respectively, then one trailing delivery. Each case delivered a subsequent independent change and ignored writes after cancellation. In the offline paused-child test both implementations caught up in 188 ms after 2,048 unrelated files. The next write arrived in 203 ms for C++ and 188 ms for NativeAOT.

In an offline Ubuntu container, the parent paused its own subscribed child, created 17,408 unrelated files in the watched directory against a 16,384-event inotify queue, wrote the target after saturation, then resumed the child. The runtime reported “Too many changes at once”. Each run produced one catch-up. It took 1.57 s after resuming under concurrent build load, 170 ms in the unprivileged repeat and 162 ms with the final installed runtime. The next quiet write took 151 ms in all three runs. This is a real kernel overflow, separate from the 500 ms quiet-path budget. The probe left the system limits unchanged.

For 100 distinct Linux subscriptions the process used 104 inotify watches and four file descriptors including standard streams. Adding the last 99 subscriptions took 18.5 ms and cancelling them took 21.0 ms in the first run, then 3.7 ms and 8.2 ms under the unprivileged build account. After final cancellation and close there were zero inotify watches and three descriptors. The process still had seven threads, up from three at the first subscription. Limits were 190,697 watches, 128 instances and 10,240 open descriptors. These measurements cover the ABI consumer under load.

## Linux failure cases

- The initial NativeAOT probe saw 13 diagnostics in about 4 ms while a group included a directory with mode 000. Each notice incorrectly reported that coverage was available. In [.NET 11 on Linux](https://github.com/dotnet/runtime/blob/v11.0.1/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.Linux.cs#L259), registration failure can reach the error handler before enabling events returns. The adapter now treats that as a failed open, so the service applies its finite retry schedule. The new test failed before the fix. With access denied, the fixed service reported partial coverage and delivered the healthy file change. Restoring access produced a catch-up and a later catalog write was delivered. The installed ABI probe also received separate writes to both `.sub` and `.SUB`.
- A later full CTest run failed `directory_watch_native.inventory_and_subtitle_share_a_tree_then_shutdown` despite earlier passes. When the watched root reported its own move before its parent, the service delivered an immediate error followed by the debounced change. The virtual clock reproduced the premature notice. Linux and macOS use [DirectoryNotFoundException for a moved or deleted root](https://github.com/dotnet/runtime/blob/v11.0.1/src/libraries/System.IO.FileSystem.Watcher/src/System/IO/FileSystemWatcher.cs). The adapter now routes that signal through directory entry recovery, retiring the old bindings and combining it with the parent's change. Other terminal I/O failures retain their diagnostic.

## Verification before retirement

- The default gtest-run passed 3,240 with 38 skips. The Plugin Bridge OFF candidate passed 3,212 with 38 skips. Skips include unavailable optional media providers and platform-specific cases. The core, fontcollector API, CLI help, fontcollector command and independently built installed CoreAPI consumer passed. The default build had no watch DLL. All 20 inventory CLI process cases passed. The installed SDK exports contain no watch or .NET dependency.
- The packaged Windows GUI passed repeated private-desktop runs with real reload and overwrite prompts. Rejecting both kept the unsaved editor and the new disk contents independently. Accepting a later reload showed the later text. The inventory showed one use, then two after another replacement, and two on reopen. Initial driver attempts failed to read Task Dialog content or invoke its buttons via the original methods, then used a raw family name instead of the localized display name. The final checks use UI Automation text, verified native button handles and the existing CLI display-name lookup. This recovery mode leaves clipboard and session fonts untouched.
- In the offline guest the strict interaction run reached the posted F5 case and timed out waiting for a control transition. The [driver guide](../tests/gui-automation/font-usage-inventory-native.md#L282) documents the wx keyboard-hook limitation. The explicit background-supported run passed 393 checks on the final package with the guest-local CRT. It verified clipboard fragments and complete lists, eight root removal and restoration cycles, later writes and automatic refresh after four actual session font registrations and four removals. No registrations remained. The separate recovery run passed 22 checks. The interaction result still reports 12 blocked records and `full_acceptance=false`, including foreground input, tooltip timing and visual checks.
- A separate foreground probe used Sandbox keyboard input with the inventory active. F5 replaced both native fields with the same expected values. With the root moved away, F5 replaced the unavailable status control while keeping the error visible. Restoring the directory restored the one-use row, and adding a second file produced two uses. With an unsaved edit in the main window, F5 again replaced the two fields, retained the two-use result and left the editor dirty with the edit still absent on disk. The simulated Ctrl+Z did not clear the change. Invoking the observed Edit menu undo command restored the original text and clean title. These checks are independent of the strict background driver.
- In a separate private-desktop run, the driver sent three `WM_FONTCHANGE` messages to the test window after reopening the inventory. CDB recorded one debounce, one catalog invalidation, one scan, one completion and one watcher shutdown. The two-use row remained correct. This covers the notification path with an unchanged font set.
- With dummy video, the secondary strip enabled and an external SRT, CDB on the optimized Windows build observed exactly two calls each to `ReloadExternalSubtitlesAfterChange`, `RefreshProviderAfterExternalReload` and `AsyncVideoProvider::LoadSubtitles`. One followed directory replacement with an early write, one followed the later write. Editing the moved copy produced no additional call. Initial shutdown attempts timed out at the fixture's unsaved-changes dialog. In both corrected runs, declining that prompt reached `file_watch::Shutdown` once and the process exited normally. The debugger can affect timing.
- Two additional portable GUI traces used the same dummy video. Changing the SRT style catalog and replacing the subtitle directory in one burst produced one catalog load and one in-place provider reload. Atomically replacing only the catalog produced one more of each. For a VobSub fixture built from the packet-stream tests, replacing the directory with both files and later rewriting just the companion each triggered one packet-stream read, one provider rebuild and one call to the bitmap provider factory. Neither moved copy triggered a third reload. These traces check reload dispatch and provider construction. They do not check rendered pixels.
- Linux x64 passed the self-contained managed tests and a separate optimized C++ consumer of the SDK 11.0.101 NativeAOT library in an offline Ubuntu 24.04 container. The first deployment attempt expected a filename without the Unix lib prefix. CMake now uses the platform prefix. The consumer exercised absent ancestors, replacing the entire project, old-copy and sibling noise, atomic save, deletion, recreation and cancellation. The shared library was staged beside the consumer.
- The full Linux x64 candidate also built and installed using Clang 18, RelWithDebInfo and the .NET 11 SDK in Ubuntu 24.04 with Plugin Bridge, LSMASH and SceneChange disabled. The first archive contained CRLF resource manifests, so the build used a fresh LF archive. The install target built the shared API libraries missing from the initial executable-only build. The installed `bin` contained `aegisub` and `libAegisub.Runtime.so` (2,061,304 bytes). `ldd` found all dependencies and `aegisub --help` exited successfully. The test runner staged alongside the installed application exercises one subscription contract test and three native runtime tests. Both runs against the final installed runtime passed, with 150 ms recovery in all four directory replacements. No graphical display was available for interactive Linux GUI acceptance.
- Linux CTest first stopped at `lagi_acs.CheckFileReadExReadDenied` under root, which could read the denied fixture. After the root-move fix, the full suite as the repository’s unprivileged build user passed 2,941 Google Tests and the fixture setup, with 23 skipped and zero failures.
- SMB share loss was skipped. The offline guest could create a temporary local share but could not access it using localhost, the loopback IP or its own machine name. External networking remained disabled.
- Further macOS and Linux verification was deferred at the user's request. The Linux measurements above precede the Windows remount fix. Live FSEvents remains unverified. Controlled tests cover FSEvents loss flags and root failure.

## Windows verification after retirement

Windows x64, RelWithDebInfo, SDK 11.0.101. Both existing build directories published the service regardless of the former option in their caches. The managed tests passed with controlled time and the real Windows filesystem. The missing-service test initially caught the old inventory fallback. After removal, both consumers reported unavailability and all 96 focused C++ tests passed.

| Check | Result |
| --- | --- |
| Full Google Test run with Plugin Bridge | 3,234 passed, 38 skipped |
| Full Google Test run without Plugin Bridge | 3,201 passed, 38 skipped |
| Core and fontcollector APIs, CLI help and fontcollector smoke tests | Passed, including a separate CLI copy without the watch library |
| Inventory CLI | 20 process cases passed |
| CoreAPI installation | No watch library or exported watch dependency. An independent C/C++ consumer built and ran against the installed SDK |
| Native integration with Plugin Bridge off | Five tests passed twice locally and twice in a fresh offline Windows Sandbox with app-local VC++ runtime files, before adding any GUI test tools |

The default CMake install matched the GUI and library in the build directory. The portable ZIP with Plugin Bridge off contained one `Aegisub.Runtime.dll` (1,635,840 bytes, 793,646 compressed) and no runtime PDB. The executable and DLL matched the build by SHA-256, and the DLL matched the installed component. The portable build rules rejected missing and wrong-version DLLs and accepted the matching DLL without a CMake cache. The file version alone does not distinguish different builds of the same version.

The offline guest ran the packaged GUI with the VC++ runtime copied from `LuaLS/bin` beside the executable in the guest only. The recovery run passed all 22 checks, including preserving unsaved edits and the recovered file when declining reload and overwrite. The supported interaction run passed 393 checks, including eight root replacement cycles and four session font registrations and removals with none outstanding. Twelve records remained blocked and `full_acceptance` was false. The separate foreground observations above predate retirement. Clean ZIP startup still depends on the VC++ runtime (task `q4vn`). No additional Linux, macOS or SMB validation was performed.

## Maintenance and release decision

The maintainer chose NativeAOT as the sole GUI implementation. This removes the Windows and wx directory backends, their separate consumer-side timers and the experimental IOCP driver. The shared C++ subscription service still owns delivery and cancellation. The managed service owns physical watches, recovery and timing. Platform I/O stays in FileSystemWatcher.

Both candidates met the measured Windows recovery and scaling goals. The C++ comparison had lower cold-start overhead. NativeAOT cancelled large groups faster and avoids maintaining separate I/O implementations for other platforms. Its private ABI, resident library, SDK and per-architecture releases remain maintenance costs. The experiment did not establish a net reduction in maintenance hours.

Build and deploy the GUI and its runtime together. A missing or incompatible library reports an error to the subscriber. Rollback requires a complete earlier release.
