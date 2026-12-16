# Update discovery and consent

Decision proposal for `c3eb52f54` (plan baseline `323014eb1`). Keep the checker off by default. Leave the current opt-in build, settings and wire protocol intact until maintainers approve a feed and migration. Discovery ends at a user-activated release page. There is no download, install, publishing operation or change to the C ABI, CLI or Lua.

## What ships today

| Entry | Observed contract |
| --- | --- |
| [CMake](../CMakeLists.txt#L1750) | `WITH_UPDATE_CHECKER` defaults to OFF. ON adds `dialog_version_check.cpp` and private definitions for the server and path to `Aegisub`. |
| [Help](../src/command/app.cpp#L270) | Both default menu files name `app/updates`. Only ON [registers it](../src/command/app.cpp#L516). The [menu builder](../src/menu.cpp#L474) skips missing commands. [General preferences](../src/preferences.cpp#L432) always exposes the startup checkbox. |
| [Startup](../src/gui_wx_runtime_entry_host.cpp#L107) | Both default configurations start with `App/First Start=true`, `App/Auto/Check For Updates=true`, `Version/Next Check=0`. Both builds clear first start. Only ON asks on first start, sets auto only for Yes, attempts to flush and reports a save error. ON schedules a background check even after No. The worker checks auto and due time. The phase markers are unconditional. [Automation profiles](../src/main.cpp#L278) force both booleans false. |
| [Dispatch](../src/dialog_version_check.cpp#L358) | Manual checks bypass both gates. A process-wide try-lock drops overlapping attempts silently, including manual ones. Queued UI work and open dialogs outlive the lock. A later worker can enter before the timestamp write. |
| [Wire](../src/dialog_version_check.cpp#L286) | Asio TCP to `updates.aegisub.org` service `http`, HTTP/1.0 GET `/trunk?rev=…&rel=…&os=…&lang=…&aegilang=…` with long version in User-Agent. Only 200 succeeds. Headers are discarded. Each six-column pipe record with `atoi(column 2) > GetSVNRevision()` yields decoded URL, name and description from columns 4–6. Other widths are skipped. There is no channel check or URL allowlist. |
| [Presentation](../src/dialog_version_check.cpp#L338) | Manual shows results, no update or translated error. Background shows only matches. `MainAsyncIfAlive` guards delivery. The modeless window permits app exit and saves its checkbox on close. A match offers [remind in a week](../src/dialog_version_check.cpp#L154). |
| Timing | After lock release every attempted check, including a manual failure, queues a separate UI write of current Unix seconds plus 3,600. Skipped attempts do not. A reminder writes click time plus 604,800. A subsequent completion can shorten it. These timestamps gate a future startup, with no periodic timer. |

## Release authority

[CI](../.github/workflows/gha-ci.yml) handles `exp`, PRs and `exp-**` tags. The branch job checks `exp-` tags against the commit SHA to avoid a duplicate build. The Actions artifact `aegisub-win-x64-portable.zip` comes from `artifacts/win-portable/aegisub-portable.zip`. The tag job verifies the tag and publishes `aegisub-win-x64-portable.7z` as a **prerelease** after checking the portable contents, including absence of `Aegisub.Runtime.dll`. Local annotated tags `exp-20260613` and `exp-20261206` peel to `0cb375738` and `c0a85601a`. Neither a zip nor a date-shaped name establishes stable eligibility.

[PowerShell](../build/version.ps1#L104) and [shell](../build/version.sh#L90) derive revision from 6962 plus the count since `16cd907f`, with zero possible for unavailable history or zero count. The inspected checkout counts 3564 commits after the anchor. Both use exact `git describe` tags or a revision/branch/hash/time display string in ordinary Git builds. Forced and cached builds exist. Tag detection and installer parsing differ (PowerShell requires a full numeric triple, shell uses a substring pattern). An `exp-YYYYMMDD` tag alone leaves installer version `0.0.0`. [GetIsOfficialRelease](../src/version.cpp#L68) always returns false. Counts can diverge across branches and timestamps can change on rebuild.

| Source | Benefits | Cost and decision |
| --- | --- | --- |
| Maintainer HTTPS manifest | One small public document, independent ordering and channel policy, local selection, no account or API quota | **Preferred**, contingent on ownership of TLS, atomic publishing after asset checks, immutable numbering, rollback procedure and availability. A compromised publisher can mislead users. |
| GitHub Releases | Reuses existing publishing and release pages | Latest stable misses current prereleases. Listing requires pagination, ignoring drafts, explicit prerelease and asset checks, quota handling and a trusted mapping to build IDs. Release timestamps, tag names and API IDs alone do not encode compatibility or rebuild policy. Consider generating the manifest at publication. |
| Legacy six-column service | Existing custom deployments can keep working on their current builds | Cleartext, excessive metadata, no authenticated channel, platform or repack identity. Adding TLS alone leaves parser and ordering ambiguity. Never fall back to it on failure. |

### Proposed v1 document

One fixed HTTPS path per distributor serves all supported targets. Example with fictional data only.

```json
{
  "schema": 1,
  "publisher": "example",
  "releases": [
    {
      "channel": "preview",
      "target": "windows-x64-portable",
      "sequence": 42,
      "repack": 1,
      "commit": "0123456789abcdef0123456789abcdef01234567",
      "version": "Preview 42",
      "notes": "Improved subtitle layout."
    }
  ]
}
```

* Embed publisher, channel, target, sequence, repack and full source commit in the build from the same reviewed release record. Require an exact publisher and target match. A target includes platform, architecture, packaging and compatibility baseline. Separate incompatible builds into different targets. Only the publisher assigns a positive increasing sequence per target across both channels. The stable preference accepts stable releases only. Explicit preview opt-in accepts both channels. Keep this preference separate from the installed build's channel. A promotion gets a new sequence. Do not infer consent from a tag.
* Require exact JSON types, UTF-8, a known schema, bounded ASCII identifiers, `stable` or `preview`, a full lowercase 40-hex Git SHA and integers in the positive signed 32-bit range for sequence and zero through 2147483647 for repack. Reject duplicate keys, duplicate target/sequence/repack identities, conflicting commits or channels for a sequence, and invalid records as a whole. An empty array is valid. Ignore additive optional fields only. Require a nonempty display version (at most 128 characters). Optional `notes` is plain text up to 2,048 characters. Reject controls except line breaks in notes. Never interpret markup, accelerators or embedded links.
* Select the greatest eligible numeric `(sequence, repack)` strictly above the local pair. Same sequence requires the same commit and channel. Increase repack only for a deliberate packaging correction to the same release. Unchanged rebuilds stay equal. A source change requires a new sequence. Withdraw bad records and publish corrections at higher IDs. Never recommend a downgrade. Display labels have no ordering role.
* Construct the clickable page locally from the approved origin, the build's fixed target path and both validated numbers, e.g. `https://release.invalid/windows-x64-portable/42/1`. Accept no arbitrary server URL. Match the exact canonical HTTPS origin, default port and fixed path pattern, with no credentials, query or fragment. No redirects on feed fetch. Recheck the constructed target on click. Browser navigation beyond that page is outside the checker's control.

## Migration and privacy

| Input | Proposed treatment at an approved cutover |
| --- | --- |
| OFF or automation | No discovery service, scheduled request, or HTTP-specific runtime payload. Hide the inactive preference in OFF builds. Preserve saved values. |
| ON with an official release record | Manual available without auto consent. Ask once for automatic use of this publisher and policy. Persist explicit consent separately from first start. If saving fails, report it and keep auto off. |
| Existing booleans and `Version/Next Check` | Preserve false and future reminders. An old true can be the untouched OFF default. Require fresh consent before sending anything automatically. Never reset global first start. Changing publisher invalidates consent and cache. |
| Branch, fork, shallow or missing local identity | No comparison or automatic request. Manual explains the missing provenance locally. A fork may provide its own approved identity, feed and page origin. No guessing from revision zero, tag or build credit. |
| `UPDATE_CHECKER_SERVER` and `UPDATE_CHECKER_BASE_URL` | These quoted build settings select the host and path. Deprecate together at cutover. Require an explicit complete HTTPS feed and trusted page origin for custom builds. Diagnose old overrides at configure time rather than silently routing them to the official publisher. Keep legacy binaries on their existing protocol. |

Allow only GET, fixed path, required authority and protocol headers, constant product User-Agent, `Accept: application/json` and optionally a feed-wide `If-None-Match` validator. No query, body, cookies, credentials, referrer, language, OS, branch, version, client ID or analytics. Origin and proxy can still see network metadata including IP and timing. Do not log response text or proxy secrets. Avoid per-client validators. Start with no persistent cache.

## Proposed request lifecycle

1. Keep the scheduler, options, translation and dialog on the GUI thread. Before starting work, check the build, profile, identity, consent, time and in-flight state. Reserve one request until its main-thread completion. Attach a repeated manual request to that result and mark it interactive. A manual request may bypass local auto preferences and reminders, never a server rate limit.
2. Capture the application weak lifetime, request generation and immutable inputs before dispatch. Use platform TLS validation and system proxy policy, no automatic credential forwarding or redirects. Limit connect to 5 seconds and the entire operation including body to 15 seconds. Limit headers to 16 KiB and body to 64 KiB while reading, including unknown length. Disable compression, reject other encodings and require JSON on 200. On shutdown cancel outstanding I/O, invalidate the generation and drain workers before destroying their dependencies.
3. Validate a complete 200 before replacing the in-memory document and its validator. Key by publisher, endpoint and schema. Accept 304 only with that validated entry and re-evaluate eligibility locally. Honor `no-store`. On 429 or 503 honor a valid `Retry-After` (delta or HTTP date) as a separate earliest retry time. Use checked arithmetic and fall back to the hourly gate for absent or malformed values. Do not retry inside the request or silently switch origins.
4. Deliver with `MainAsyncIfAlive`. Ignore obsolete generations. Re-read auto consent and reminder state before background display. At completion write the maximum of the **current** next-check value, completion time plus one hour and the server deadline. A reminder also takes the maximum with click time plus one week. A later reminder suppresses an older automatic result even when it contains an update. Persist only an explicitly changed checkbox. Keep `_()` and `fmt_tl` for local strings. Map failures to translated categories without echoing arbitrary server content.

## Offline acceptance matrix

These are proposed acceptance criteria. The measurements below identify the subset exercised with real clients. Use a fake clock, a counted loopback transport, a controllable completion queue and a disposable profile. Start with stable Windows portable `(41, 0)`, enabled and due unless specified.

| Fixture or action | Expected request and outcome |
| --- | --- |
| OFF, automation, or missing provenance | Zero requests. No automatic prompt in OFF or automation. Unsupported manual provenance gets local guidance. |
| Auto off, no consent, or one second before due | Zero automatic requests. Manual may check once. At exact due time a consented startup may check once. |
| Empty array, equal 41 or older 40 | One request. Manual no-update message, background silent. |
| Stable 42 and preview 43 | One request. Stable sees 42, preview opt-in sees 43. Preview-only 43 gives stable no match. Ignore other targets. |
| Same commit 41 repack 1, repeated check after installing | Offer once, then equal. Changed commit under 41 or duplicate identity fails validation. |
| Invalid UTF-8, missing version, numeric string, overflow, wrong schema, truncated JSON or oversized response | Fail the whole request. Manual translated error, background silent, retain prior validated cache without displaying stale offers. |
| Invalid TLS, offline, proxy denial, timeout, 302 or 500 | One bounded attempt, no redirect or fallback. Same manual/background error split. |
| 200 with validator, then 304, then cold 304 | Reuse only the matching validated entry. Cold 304 is an error. Never treat it as an empty list. |
| 429 with 7,200 seconds at time T | Manual explains deferral, background silent. Both blocked until at least T + 7,200. |
| Double manual, or manual during startup fetch | One request, one interactive completion including failures. No second request while UI delivery is queued. |
| Close app before completion, or disable auto during fetch | Cancel on teardown. Late callback produces no UI or writes. Disabled automatic result does not display. |
| Reminder clicked at T while a second result is queued | At T + 1 retain at least T + 604,800. Do not display the queued automatic result. An ordinary completion without a reminder sets at least one hour. |
| Markup, ampersands, link-like notes or foreign link | Render notes literally. Only the locally constructed approved release page can open after a click. |

## Offline measurements on Windows x64

The following probes ran outside production targets, against local servers bound to `127.0.0.1` on ephemeral ports. They used fictional fields and never opened a browser. To reproduce the legacy side, compile the stream and parsing portion of `DoCheck` through construction of `results` with the project formatter, line iterator, charset and string codecs. Substitute the loopback host and port, `/fake`, revision 41, `rel=0`, fake OS and languages and a console result sink. Return HTTP/1.0 responses terminated by close. This isolates the real parser and transport from wx and dispatch.

For the candidate, publish two scratch copies of [Aegisub.Runtime](../managed/Aegisub.Runtime/Aegisub.Runtime.csproj) with .NET SDK 11.0.101, NativeAOT 11.0.1, `dotnet publish -c Release -r win-x64`, once per `NativeLib=Shared` and `Static`. Export an integer-returning no-op control or a single `HttpClient` call. For static linking use [the SDK host inputs](../cmake/NativeAotHost.targets) and the [project linker settings](../cmake/DirectoryWatch.cmake#L39). Call from a minimal `/O2 /MT` C host, loading the shared DLL on demand. Time from before load or static call to return using `QueryPerformanceCounter`. Each case used a fresh process. These single observations under concurrent build load include runtime initialization and test certificate loading, exclude process startup and are unsuitable for ranking speed.

| Host | Control bytes | With probe bytes | Control first call | First local TLS 200 |
| --- | ---: | ---: | ---: | ---: |
| EXE + shared DLL | 2,773,504 | 6,251,008 | 11.33 ms | 75.86 ms |
| Statically linked EXE | 2,805,760 | 6,283,264 | 1.52 ms | 197.42 ms |

Both added 3,477,504 uncompressed executable bytes, including the fixture logic. Installer size remains unmeasured. `dumpbin /dependents` added `CRYPT32`, `IPHLPAPI`, `ncrypt` and `WS2_32` in both variants. Other GUI components can already import these libraries. Neither control issued a request. No probe code enters the shipping runtime. If adopted, exclude the HTTP source and export at publish time in OFF builds and compare against the same host without the feature. A runtime toggle alone cannot remove reachable AOT code.

| Input | Legacy observation | Both NativeAOT probes |
| --- | --- | --- |
| Transport and trust | Plain HTTP with all five query fields and `Aegisub fake` | `SocketsHttpHandler` with cookies and automatic redirects off. Temporary private CA and IP SAN leaf accepted with process-local custom root trust. Default trust rejected that leaf before any GET. No OS trust changes. Revocation and certificate downloads disabled only for the private test chain. |
| Selection and links | `x\|42\|y\|http://example.invalid\|label\|txt` yielded one HTTP link. Revisions 40 and 41 yielded none. `bad` was skipped and `42oops` matched. | Fixture compared the body to a fixed expected URL, `https://release.invalid/item/42`. HTTP, lookalike suffix, userinfo and query variants failed. This check belongs to application policy. No JSON parser or browser tested. |
| Slow server | A one-second delayed 200 completed. No explicit deadline or cancellation in source. | Against a two-second stall, 500 ms timeout returned in 550–575 ms and token cancellation at 300 ms in 333–341 ms. |
| Size without Content-Length | A 65,537-byte description survived intact. | `MaxResponseContentBufferSize=65536` rejected a 65,537-byte body with `ConfigurationLimitExceeded`. |
| Redirect, proxy and failure | 302 and 503 were errors. A dead `HTTP_PROXY` did not prevent a direct connection. A closed loopback port produced a connection error. | 302 with relative Location produced one GET. 503 surfaced. Explicit loopback proxy returned 407 to CONNECT with no origin GET or direct fallback. System proxy discovery and authenticated proxy success remain untested. |
| Throttling and revalidation | 429 and 304 were generic status errors. | Read `Retry-After: 120` on 429. Sent the 200 ETag in `If-None-Match` and observed 304. Scheduling and validated cache reuse remain application responsibilities. |

### GUI build and startup checks

Built `Aegisub` in `RelWithDebInfo` using `cmake --preset static-aot-x64 -B <isolated-build> -DWITH_UPDATE_CHECKER=OFF` and then ON. The full builds used a private snapshot of installed static packages and staged SDK headers and libass. Only ON defined `WITH_UPDATE_CHECKER` and compiled `dialog_version_check.cpp`. The resulting EXEs measured 46,356,992 and 46,500,352 bytes respectively. This difference measures the existing checker, independently of the HttpClient experiments.

Launch each executable with a disposable portable `config.json`, `App/First Start=true`, language `en_US` and `Version/Next Check=2000000000` (future at test time). Inspect Help through the native menu, close normally and inspect saved settings. OFF skipped the question and omitted the command. ON showed the question and the command. Wait for the question before inspecting the menu in ON, since the frame can already be visible. Click the native button directly. Sending a generic No command to the dialog did not dismiss it. Choosing No cleared an initially true auto setting. Choosing Yes enabled an initially false setting. Both builds cleared first start and preserved the future deadline. No manual check against the production service was invoked.

A separate clean check used a private checkout of the manifest baseline and an empty installation directory. With the static preset, ON and `-DVCPKG_INSTALL_OPTIONS=--only-binarycaching;--no-downloads`, vcpkg restored all 111 packages from the local cache. MSBuild `ClCompile` compiled `src/dialog_version_check.cpp` in RelWithDebInfo without warnings or errors. This extra check covered that translation unit only. The shared vcpkg instance timed out waiting for a lock. The dynamic GUI preset could not restore libjpeg-turbo from the offline binary cache. The shared NativeAOT measurements above used a standalone host.

## Decision before rollout

Keep the current build policy. HttpClient addresses transport mechanics but adds measurable size, private interop, cancellation ownership and packaging work. It cannot retire Asio alone. Keep `boost-asio` in `vcpkg.json` until the checker, Discord presence, Automation debug service and their test doubles have all migrated. Verify removal from an empty dependency tree with every consumer enabled.

Maintainers must name the publisher and HTTPS origins, approve the stable/preview release process and numbering authority, define supported targets and fork migration, approve consent and proxy policy, and decide whether the host cost is acceptable. Before a production switch, run the complete host suite including `gtest-run`, exercise the matrix through the real GUI on supported platforms, check both package layouts and certificate stores, and verify OFF contains no additional HTTP payload. If any gate fails, keep discovery disabled. No cleartext fallback.
