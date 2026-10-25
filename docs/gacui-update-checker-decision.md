# UI-08: bounded update-checker investigation

Source baseline: `85e7208ca` (2026-10-25). This is a read-only source investigation,
not an implemented checker or an endpoint availability/security assessment.
No network check, GUI/native run, download, installation, configuration write or
release-pipeline change was performed for this investigation.

## Existing behavior and real gap

- [wx app/updates](../src/command/app.cpp) calls `PerformVersionCheck(true)`.
  [CMake](../CMakeLists.txt) declares `WITH_UPDATE_CHECKER` inside the wx-host
  branch and adds `dialog_version_check.cpp` to `Aegisub`, not `AegisubGac`.
  Its configured defaults are `updates.aegisub.org` and `/trunk`.
  The inspected Gac acceptance configuration has wx host OFF and Gac host ON;
  an available wx checker is therefore not an existing Gac service.
- [wx startup](../src/gui_wx_runtime_entry_host.cpp) asks on first start whether
  future startup checks are wanted. The defaults are first-start true,
  automatic-check true and `Version/Next Check` zero in
  [default_config.json](../src/libresrc/default_config.json).
  Gac's startup preference remains a non-consumer preview; see
  [service preferences](gacui-service-preferences.md).
- [PerformVersionCheck / DoCheck](../src/dialog_version_check.cpp) distinguish
  manual from automatic: automatic checks respect the boolean and next-check
  time; manual checks bypass both. Manual no-update and errors are shown;
  automatic no-update and errors are silent, but found updates are shown.
  A process mutex admits one request; another request while busy is silently
  ignored. There is no exposed cancellation operation.
- After the attempt, a lifetime-guarded main-thread callback schedules the next
  check one hour later. The result dialog's reminder sets one week, and closing
  it stores its automatic-check checkbox. These are current wx mechanics, not
  a requirement to copy their interaction or timing into Gac.

## Version, transport and privacy inputs

The current request sends revision, official-release flag, OS short name, system
language and configured application language, plus the display version in its
User-Agent. It uses synchronous **plain HTTP**. The client accepts exactly six
pipe-separated response fields and uses `atoi(field[1]) > GetSVNRevision()`;
the unused fields are not channel validation. This is not a general semantic
version comparator or a validated metadata contract.

[version.cpp](../src/version.cpp) returns false for `GetIsOfficialRelease()` and
uses `BUILD_GIT_VERSION_NUMBER`, falling back to zero. The
[PowerShell version generator](../build/version.ps1) derives this number from
commit count after a historical SVN anchor; missing history can produce zero.
Its version label and `TAGGED_RELEASE` are different outputs. Thus neither an
arbitrary label comparison nor a revision count across unrelated branches can
establish that a package is a supported upgrade for this fork.

Before implementing a real request, decide the trusted metadata publisher and
schema, transport/authenticity policy, platform **and architecture**, supported
build channel, and a comparable release identity. Unknown/zero/development
identity must produce an explicit unsupported/unknown result, not a fabricated
"up to date" verdict. Decide which of the existing locale/OS fields are actually
needed and disclose that network boundary. Endpoint reachability, server schema,
HTTPS support and the appropriate release feed were intentionally not probed.

## Smallest proposed ownership boundary

**Recommendation, not an approved product contract:** one app-owned checker
operation with one in-flight request and an owned cancellation/deadline context;
the Gac host owns presentation and never lets a result borrow a retired window.
Reuse existing command identity, option store and normal persistence, rather
than creating another setting or flushing on every click.

- Reuse [Gac notification/interaction services](../src/ui/gacui/ui_services.cpp)
  and [entry activation / main queue](../src/ui/gacui/main.cpp). The existing
  weak lifetime protects result delivery, not the underlying socket.
- [AppRuntime](../src/app_runtime.cpp) owns shared dispatch; its
  [shutdown](../libaegisub/common/dispatch.cpp) joins workers. The current wx
  connect/read has no finite I/O bound. Copying that body into dispatch would
  not provide cancellation or bounded shutdown. A checker needs explicit
  connect/read/response limits and a terminal cancellation result before reuse.
- Idle -> Checking -> NoUpdate / UpdateAvailable / Error / Cancelled are
  operation states, bound to one request identity. Closing the presentation
  must not accidentally cancel a different request or display an old result.
  Host shutdown stops admission, cancels/joins its operation, then retires UI.
- Proposed busy behavior is to expose the existing in-flight operation rather
  than start a second request. Whether a manual request promotes an automatic
  request's silent policy is a user-visible decision, not settled by wx's mutex.

Parallel implementation can separate a small transport/metadata operation and
deterministic tests from Gac command/result presentation. Entry wiring, startup
scheduling, Preferences capability promotion and final shutdown integration
must have one owner. Do not extract a general updater framework first.

## Decisions and finite next acceptance

The next implementation needs decisions on feed/channel/version identity,
network disclosure and startup consent (including existing profiles whose
default boolean is already true), busy/manual promotion, automatic error policy,
and reminder cadence. Start with a manually invoked checker if those startup
semantics remain undecided; do not enable a startup preview without its consumer.

Use a deterministic local transport fixture, not a production endpoint, for
no-update/update, malformed or unsupported metadata, transport error, bounded
timeout, simultaneous manual/startup admission, cancellation and late completion
after host retirement. A later bounded GUI scenario should prove actual manual
input/result presentation, option policy, no automatic request after opt-out,
and normal shutdown with an in-flight check. No download/install behavior is
proposed. UI-08 remains missing; this document supplies decision material only.
