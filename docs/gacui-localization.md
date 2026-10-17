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
