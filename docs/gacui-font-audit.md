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
snapshot. Initial analysis, target-language changes, explicit-override option
changes and a failed Apply rescan all use one `BuildPlan()` boundary calling
the shared `BuildFontPortabilityAuditPlan`. The GUI does not reconstruct safety
from a family-name match or a lower-level candidate plan. Request-specific
physical profiles come from a platform resolver owned by that synchronous
operation. No audit rules are duplicated or changed. Both shared scanners consume only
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

Changing one category rebuilds its safe plan and selection through that same
combined entry, while retaining the other category's plan and manual selection.
The shared name preflight uses no selected variant fixes, and variant analysis
does not depend on the target naming language. The final shared Apply still
validates the complete selected set before changing any live entry; per-item
safe status is not a replacement for that final gate.

Cancel, Escape and native Close dismiss the modal without changing the ASS,
its attachments, saved bytes or history. Owner destruction deactivates the
callback lifetime before closing the native window; the deferred completion
cannot call a destroyed editor. Modal completion restores owner focus through
the existing alive-only UI dispatch mechanism. Editor commands remain blocked
until that completion has retired.

## Safety integration correction

`a27d12aed` introduced full font-selection preservation and adapted the wx
name-target rebuild. The merge `a953b8c9e` imported that policy but retained the
Gac metadata-only rebuild from `be05eb91e` and its old eight-name native oracle.
Initial analysis already used the combined entry; a subsequent language change
could incorrectly turn review-only candidates back into selected safe fixes.
This was a GUI orchestration mismatch, not a separate font catalog or lost
shared data. The final Apply gate remained in place; the observed regression
was the incorrect displayed/selected plan, not a demonstrated unsafe write.

Both name and variant details now translate the shared
`font_state_preservation_unproven` reason using the existing wx explanation,
while retaining the exact rule code. The conservative native fixture has three
safe name changes, not eight, and one default safe variant pin, not two.
The unresolved `AbsentStyle` event blocks any style mutation; font transforms
and unproven raw vertical-name selections remain report-only. These are
fixture-specific outcomes of shared safety rules, not GUI special cases.

## Validation status

The 2026-10-20 safety correction passed all thirteen exact native GUI cases in
19.55 seconds with normal exit zero. The language-target regression first
failed at the individual unsafe finding, then passed with the unified entry;
the first-open policy was not changed to make eight candidates safe. Real
checklist and Details observations cover both target languages, cross-category
selection retention, explicit permission, stale Apply/rebuild, complete literal
Undo/Redo and the actual Editor Save command. Five original audit captures and
the stale notification capture were inspected. See the
[current native record](gacui-font-audit-native.md) for exact case names, all four
attempts and the evidence index.

The five related collector/style-editor/font-picker/workspace/editor GUI tests
passed serially. Ordinary and automation-enabled Gac builds passed, and changed
C++ translation units completed separate clang-tidy with no owned
modernize/performance warnings. The configured shared C++ suite produced 2936
cases: 2914 passed, 22 configuration skips, zero failures in its accepted XML.
This does not erase an earlier, pre-edit failure in
`lagi_audio_display.spectrum_analysis_cache_visible_miss_preempts_remaining_prefetch_batch`:
that unrelated audio scheduling failure remains recorded. Its cause was unknown
at the time of this Font Audit acceptance; the separate
[cache preemption investigation](audio-known-issues.md#legacy-cache-preemption-test-synchronization-2026-10-20)
subsequently reproduced and corrected the test synchronization defect without
changing production cache behavior. An invalid direct-test invocation without the
required generated-fixture working directory is also preserved and excluded
from accepted evidence. The shared test binary/dependencies are unchanged by
the Font Audit correction.

The following older result is historical, not a renewal of its eight-name
oracle. Central integration built the production host and dedicated HTTP fixture in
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
