# GacUI font portability and variant audits

## Shared wx contract

`src/dialog_font_portability_audit.cpp` owns all three existing wx entries.
The GacUI host uses the same single dialog mechanism and initial filters:

| Command | Initial filter |
| --- | --- |
| `tool/font_portability_audit` | All findings |
| `tool/font_collector/normalize` | Family names |
| `tool/font_variant_audit` | Variants |

The File menu exposes Audit Font Portability beside Font Collector, matching
the wx default menu. The other two commands remain available through command
execution and configured hotkeys, without adding default menu entries. No font chooser
or font-selection backend is replaced. `font_portability_audit.xml` uses
`ez:Layout` and generated view-model properties for target-name availability,
explicit-override availability and Apply Selected availability.

Show offers All findings, Family names and Variants. Target names offers
Localized family names and English Win32 family names, initially following the
existing preference without changing it. Allow replacing explicit `\b/\i`
overrides remains unchecked initially. Switching target names or explicit
replacement rebuilds only the corresponding plan and safe selection; switching
Show preserves hidden selections, matching the wx dialog. Select Safe and Clear
operate only on the visible category. Review-only findings cannot be checked.
Apply Selected includes selected hidden findings, just as the shared wx dialog.

Findings retain the wx source locations, current/recommended family names,
classifications and review-only markers. Summary and selectable, read-only
Details retain scan counts, safety/selection counts, installed-family aliases,
match kind, requested ASS variant, physical role, suggested fix, human-readable
reason and rule code. There is no technical banner or extra status panel.
Unavailable catalog state remains visible and disables Apply Selected.

## Document and lifetime boundary

The dialog analyzes detached immutable style/event entries in an empty ASS
container and a shared catalog
snapshot. It calls the existing `BuildFontPortabilityAuditPlan`, name-plan and
variant-plan APIs; request-specific physical profiles come from a platform
resolver. No audit rules are duplicated or changed. Both shared scanners consume only
Styles and Events; copying dialogue bases avoids allocating global dialogue IDs
while opening or rebuilding the audit.

Entry rejects loading, invalid/incomplete editor input and pending timing drafts.
Apply repeats the draft/loading guard and passes the scan revision to the
`SubtitleDocument` adapter. Selected fixes are prepared by the existing shared
atomic audit API. A new resolver is used for Apply, rather than retaining a
scan-time request memo. A stale document or profile reports the existing error
and rebuilds the plan; no failed or cancelled operation creates a history entry.
Successful changes form one history transaction, allowing Undo and Redo through
the normal document history. Selection and dialogue identities remain stable.

Cancel, Escape and native Close dismiss the modal without changing the ASS,
its attachments, saved bytes or history. Owner destruction deactivates the
callback lifetime before closing the native window; the deferred completion
cannot call a destroyed editor. Modal completion restores owner focus through
the existing alive-only UI dispatch mechanism. Editor commands remain blocked
until that completion has retired.

## Validation status

Central integration built the production host and dedicated HTTP fixture in
RelWithDebInfo x64. The bounded inactive-desktop scenario passed on 2026-10-08,
including production File menu routing, names and real private-font variants,
stale Apply notification/rescan, multilevel Undo/Redo, timing gates, complete
literal document preservation and final saved output. Fresh original screenshots
were reviewed after correcting the independent header layout and resetting the
details viewport to the first line. See `docs/gacui-font-audit-native.md` for
reproduction and artifact coverage. The full C++ gate and related editor,
workspace and menu regressions passed; separate clang-tidy found no new owned
modernize/performance findings. Other DPI/minimum-size and accessibility checks
are not implied by this scenario.
