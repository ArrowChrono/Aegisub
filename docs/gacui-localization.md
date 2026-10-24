# GacUI localization

## Language contract

`App/Language` is the sole persisted application-language selector. Catalog names
retain the existing gettext form (`en_US`, `zh_CN`, `sr_RS@latin`). The existing
runtime validates the configured catalog and falls back to `en_US` for an empty
or unsupported value under the GacUI configured-or-English startup policy.
English source text does not require a catalog. Missing translated entries fall
back individually to their source text.

Language selection applies on the next application start. Preferences Apply and
Cancel are ordinary settings transactions, not live UI-language reload commands.
An independently changed SDK locale must not rebuild windows, commit drafts,
reset the selected page, or change the gettext startup selection. At startup the
host synchronizes the SDK tag (`en-US`, `zh-CN`, `sr-Latn-RS`) from the application
selection; there is no second persisted SDK-language option.

The GacUI host installs a message-only Boost.Locale adapter into the existing
`TranslationContext`. It does not replace the process numeric locale. Worker
threads use the process default translation service unless explicitly overridden.
The adapter owns its locale; callbacks and resource delegates do not borrow a
window or a temporary localization-host object.

## Language selection entry

View → Language and the configurable `app/language` command open the existing
single-choice dialog. Its identifiers come from the same runtime catalog
inventory used at startup, including source-only `en_US`; no second catalog
scanner or option is introduced. The current `App/Language` value is preselected,
with English as the configured-or-English fallback, not the system preference.

The localized prompt explicitly says that the selection takes effect on the next
application start. Cancel leaves both the option and persisted configuration
unchanged. OK updates only the existing `App/Language` option; normal application
exit owns persistence. It does not reload gettext or the SDK locale, rebuild the
current document, apply body/timing edits, or alter the numeric locale. Existing
modal guards prevent another language command while the choice is pending.

The bounded `gacui_entry_language_selection_http_smoke` entry uses the real
`AegisubGac` executable, AutomationService/HTTP and the existing private-desktop
runner. Its fixed three-lifetime plan is English → Chinese → English on one
profile and document, with Cancel, dirty body/pending timing preservation,
configured shortcut and menu input, independent catalog and localized-text
oracles, startup SDK mapping, and complete typed configuration comparisons.
Raw serializer changes are recorded separately from semantic differences.
Worker/supervisor/CTest deadlines remain 300/310/325 seconds; this entry has no
internal scenario rerun. See the [automation boundaries](../.github/Memories/gacui-automation-boundaries.md)
for the common ownership, transport and evidence contract.

The standalone entry has passed on Windows RelWithDebInfo at 120 DPI: all three
processes exited normally on the same profile, and both semantic and serializer
configuration differences were empty after accounting for `App/Language`.
The observations verify English → Chinese → English gettext/SDK startup mapping,
unchanged `C` numeric locale, Cancel byte preservation, and unchanged dirty body/pending
timing, document identity and history. The five report case IDs begin with
`EntryLanguage`; their raw Controls, exact native-window mapping, configuration
comparisons, captures and exit receipts are retained below the build directory's
`artifacts/entry-language-selection` directory.

The first bounded invocation exposed a test-fixture startup-contract mismatch:
a command-line ASS document runs the two initialization progress windows plus
one document-adoption progress window. The scenario now requests the existing
exact three-window contract; it does not tolerate extra errors or change shared
startup defaults. The second invocation passed; the first failure remains
preserved. This standalone result does not replace acceptance after integration
with other work. All-language, RTL, font and system common-dialog translation
coverage remain outside this change.

### Validation provenance and limits

The standalone validation used an isolated RelWithDebInfo build. Its three
bounded build attempts are retained separately: the first reached its
900-second deadline with truncated output/binlog evidence; the second failed
with missing GacUI headers after a surviving submodule initializer changed the
checkout; the third built `AegisubGac` and `gacui-localization-smoke` successfully
after exact committed dependencies were restored. The complete third-attempt
binlog replays contain no errors. Its final Job cleanup terminated only a
remaining vcpkg telemetry process and its console host; the exact parent exit
timestamp was not separately recorded. The earlier failures are not relabeled
as successful builds.

Runtime preflight found that the existing optional libass staging hook had been
skipped because the isolated cache had no runtime path. The verified existing
`ass.dll` was staged into the established executable-adjacent `runtimes` layout
without changing source, cache or rebuilding. Source/destination hashes matched;
static direct/delay-import inspection covered the executable, its app-local
closure and this dynamically loaded runtime, with no unresolved file dependency.
Windows API-set contracts were classified separately rather than treated as
physical DLLs. The Chinese catalog's language, action and next-start messages
were also inspected directly before GUI execution.

`gacui_localization_smoke` passed independently of the GUI workflow. The initial
static-analysis setup failure and subsequent bounded 180-second clang-tidy
attempt are preserved; that timed-out attempt is not a static-analysis pass.
A later default-checks run completed `editor_window.cpp` but exposed missing
independent-build generated-header include paths for the other two consumers.
After mapping only the successful build's declared generated includes, the
remaining `workspace_layout.cpp` and `main.cpp` observer consumer completed with
exit zero within a separate 300-second bound. No product code was changed for
these analysis retries. Changed-line attribution found no new `modernize-*` or
`performance-*` diagnostics; four non-blocking readability diagnostics remain.
Full C++ unit tests and final multi-feature integration acceptance belong to the
batch's integration owner, not this standalone language result.
## Message ownership

XML owns static resource captions, headings, labels, buttons and tooltips.
Resource instances expose a localization delegate; native owners install the
same gettext adapter after construction. Explicit Workflow accessors avoid the
compiler's unsupported automatic function-property comparison. Preferences owns
its fixed navigation tree and localizes its constructor-only node labels before
showing it. Templates which display only user data do not need a delegate.

C++ owns dynamic status, validation, notifications, progress, file-dialog labels,
Undo descriptions and formatted reports. It translates complete templates at the
producer, then inserts unchanged data. `Tr`, `_`, `FormatTr` and deferred `N_`
labels all use the same catalog; no runtime translation dictionary is added.

Command IDs, provider IDs, option keys, persistent values, ASS syntax, font and
style names, user captions, script metadata, filenames, paths, wildcard patterns,
format IDs, technical units, brands and icon glyphs are not translated. Built-in
Export filter display names are translated only at the presentation boundary;
the filter identities used for preferences and matching remain stable. Arbitrary
provider/server/OS error payloads remain diagnostic data in their original
language; the host-owned surrounding message is translated, not the payload.
Known first-party Discord client status msgids are translated by the UI-specific
session adapter; the shared client still returns raw status and unknown transport
payloads fall back unchanged.
Developer probe-only surfaces are outside the shipping UI contract.
Bootstrap failures before a language service is available use English source text.
System-provided window chrome and common-dialog buttons follow the OS language;
the application owns their translated request titles, not those system captions.

## Resource coverage

All existing shipping resource pages have an explicit source boundary:

- Workspace, context menus and detached video; subtitle grid headers.
- Preferences, including former SDK backend captions/help and native choices.
- About, Align to Video, attachments, Automation manager/parameters, color picker.
- Dummy video, EBU options, Export, font collector/picker/portability audit.
- Karaoke copier, log viewer, resampling, scene-change progress.
- Search/replace/results, selection, shift times, single choice, spell checker.
- Style editor/manager/styling assistant, subtitle properties and text import.
- Timing processor, translation assistant, video aspect/details/jump.
- Native Paste Over and generic progress, and associated native message producers.

The integer spinner contains only arrow glyphs; the color swatch and grid-row
resources display data rather than fixed language text. Those three resources do
not need an otherwise unused localization delegate. Numeric choices and brand
headings intentionally keep their stable spelling.

## Catalog workflow

`po/make_pot.sh` remains the extraction entry point. It collects marked native
sources and decoded XML localization arguments through existing gettext and
xmlstarlet tooling. Plain-text XML output is essential: XML escaping is not part
of a gettext message identifier. The existing `po/aegisub.pot`, `po/LINGUAS` and
PO catalogs remain the only translation store. No source/code generator is added.

`WITH_TRANSLATION=OFF` disables catalog generation, not runtime catalog loading.
It does not delete catalogs already present in a reused build or supplied by
packaging. A clean build without any catalogs falls back to English.

GacUI catalog compilation uses msgfmt with source dependencies and stages the
same `aegisub.mo` domain in executable-adjacent `locale/<language>/LC_MESSAGES`.
Staging is an explicit build dependency, including PO-only incremental builds;
it must not depend on an executable relink or timestamp-only copy checks.
Installed packaging continues to use
the existing gettext catalog layout.
