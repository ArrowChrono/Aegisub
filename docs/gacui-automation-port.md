# Automation host port boundary

## Current state

The Gac `am/meta` toolbar route and Automation menu remain disabled. The current
Gac main program deliberately sets `register_automation_script_factory = false`.
No Gac script manager, real Lua macro execution or dynamic Lua parameter form is
accepted by this checkpoint. A completed XML form alone will not change that.

The engine registry already exists in the shared core:
`automation/engine/automation_engine_registry.cpp`. It selects a supporting engine
and calls its real LoadScript implementation. Do not create another registry or a
Gac-specific script parser to populate a management list.

## Source-backed blockers

- `auto4_lua.cpp` implements LuaScript as the legacy Script subclass; the Lua engine
  constructs that same implementation. Registering it is not sufficient to remove
  its wx dependencies.
- `auto4_base.h/.cpp` mixes script metadata/collections with pending macro/filter
  publication, workspace ownership protection, wx dialogs and background runners.
- LuaCommand and LuaExportFilter use the wx command/filter contracts. Pending
  features publish through the existing command and export-filter registries.
- Lua subtitle completion, translation, clipboard, progress and script dialogs
  still carry wx-specific adapters. The current engine-neutral host API also
  references some legacy runner/dialog types.
- `CMakeLists.txt` keeps auto4, live-host and Lua debug implementation sources in
  the wx executable, while the engine registry is in core. A neutral header is not
  proof of a neutral concrete runtime.

Simply moving ScriptManager to AutomationScriptInstance would drop the existing
CommitPendingFeatures behavior: the instance interface does not expose that
contract. Loading only metadata while suppressing registered macros or filters
would create a different loader, not a port of the current behavior.

## Accepted incremental sequence

1. **Exp-first reference values.** Extract existing reference parsing/resolution
   and serialization and make wx LocalScriptManager consume it. Keep existence
   checks, script loading, diagnostics, file-open observation, feature publication
   and ASS property updates in the current host. This is a shared prerequisite,
   not working Gac Automation.
2. **Real runtime/host separation.** Isolate the existing Lua implementation and
   feature lifecycle from wx command/filter/UI adapters. Preserve include/options,
   loaded/failed/unknown state, activation/deactivation, workspace restrictions and
   asynchronous autoload generation/lifetime guards. Review the smallest boundary
   before changing it; no universal manager/task/transaction framework.
3. **Gac manager.** Project real global/local collections in XML/ez:Layout. Reuse
   file dialogs and notification services. Support actual Add/Remove/Reload and
   reference persistence before enabling its entry.
4. **Macro and parameter UI.** Integrate dynamic commands, selection/document
   context, script forms, progress/cancellation and atomic history publication.
   Validate representative real scripts and failure/Cancel/Undo behavior.

All shared implementation changes are performed in the exp main checkout and
imported independently after review and validation. Gac does not accumulate an
alternative implementation while waiting for those prerequisites.

## wx management contract to retain

The list shows G/L scope, Name, Filename and Description; failed scripts have an
error background. Selection is single. Remove is local-only; Reload applies to
selected global or local scripts. Add checks duplicates across both collections.
The ordinary toolbar action opens the manager; Ctrl rescans autoload; Ctrl+Shift
rescans autoload and reloads local scripts too. Lua Workspace remains a separate
capability rather than an extra nonfunctional Gac button.

Local references use `|` separators, trimmed tokens and `~`, `$`, `/` location
markers. Serialization compares candidate string lengths, with Automation Base
winning ties before subtitle-relative paths. Preserve actual code behavior, not
the old comment suggesting directory-prefix priority. Path::MakeRelative's empty
base and different-volume behavior are part of this compatibility boundary.

## Independent parallel settings audit

Only settings with real consumers and verified application timing should leave
gray preview state. Spectrum cache memory has an existing Gac option subscription
and cache-budget calculation; its UI may be enabled only for a build with Gac
Skia audio, independently of the wx Skia build switch. Backup, command-row and
FFmpegSource settings require additional host/lifecycle work; merely finding a
provider option read does not provide wx-equivalent reload behavior.

ZIP font collection remains intentionally deferred. ASSDraw integration is not
part of the Automation runtime split. Neither missing entry should be filled with
an empty manager or placeholder action to improve a toolbar count.
