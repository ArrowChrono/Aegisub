---
name: deslopify
description: Run a read-only simplification survey of Aegisub core, UI boundaries, optional backends, third-party dependencies, and tests against DESIGN.md and AGENTS.md, or implement maintainer-selected findings from a previous round.
---

# Deslopify

## Survey

Default to a **read-only survey** for simplification requests (including "look for another round") without modifying the working tree or creating report files:

1. **Establish and record the exact baseline**: Inspect `HEAD` (or the caller-specified revision/diff) **and** check `git status` for uncommitted edits, untracked drafts (such as local `DESIGN.md` or `AGENTS.md`), and relevant ignored files. Record the exact short SHA, branch/worktree, uncommitted/untracked norm files consulted, and surveyed slice at the top of the report.
2. **Single source of architectural truth**: Read `DESIGN.md`, `AGENTS.md`, recent commits, and relevant `.github/Memories/*.md` contracts before proposing changes. `DESIGN.md` (§2–§7) is the **sole authority** on module boundaries, retained vs. acceptance-gated vs. maintainer-approved retirement targets, decided vs. candidate Windows technologies, and external compatibility contracts (including C ABI, CLI JSON schemas, and published Lua APIs / compatibility modules such as `shape.lua`). Never duplicate or override `DESIGN.md` policy inside ad-hoc heuristics, and never propose premature deletion of gate-protected subsystems (such as Skia Audio/Grid) or unapproved preset-enabled targets (`CoreCLR`, `AviSynth`) as routine cleanups.

### Real Cost Reduction Bar

Step back from incremental commit history and evaluate the target slice as a whole. Every proposed finding **must** eliminate at least one concrete engineering cost:

- a duplicated business rule or domain invariant,
- an unnecessary ownership, lifetime, or indirection layer,
- an execution path or feature flag with zero remaining consumers,
- a duplicate or drifting mutable state source,
- a real build, packaging, or runtime distribution dependency,
- a measurable hot-path latency, allocation, or memory cost, or
- fragile test maintenance burden that provides no additional behavioral guarantee.

Purely reducing file count, line count, or class count—or moving historical `libaegisub` domain files without resolving a real dependency, duplication, or ownership defect—is **not** sufficient justification.

### Starting Lenses (Anchor One or Two Cohesive Slices Per Pass)

Pick a cohesive subsystem slice alongside all of its callers, CMake targets, and tests rather than skimming the whole repository superficially:

1. **Module Boundaries, State Ownership & `src/` Convergence (`DESIGN.md` §2, §6)**
   - Audit flat `src/` clusters for remaining UI leaks across the `libaegisub`/`aegisub_core` boundary (`wx*` types in headers, duplicated core logic in UI hosts) and opportunities to converge around `src/presentation/presentation_contract.h`.
   - Verify separation of the four state domains (document transactions, `SelectionController` state, view projection revisions, async request generations) so high-frequency selection or projection updates never leak into undo transactions or redundant full rescans.
   - Before proposing to inline a single-implementation interface or collapse a wrapper, verify whether it serves **platform isolation, Core/UI compile separation, public C ABI/SDK stability, test seam injection, or optional dependency containment**.
2. **C++ Core Guidelines: Ownership, RAII & Concurrency Hygiene (`DESIGN.md` §5)**
   - Flag gratuitous `std::shared_ptr` / `weak_ptr` where value members or `std::unique_ptr` + non-owning borrows (`T*`, `T&`, `std::span`, `std::string_view`) match actual ownership, as well as pre-C++20 ownership relics in touched slices (`scoped_ptr.h`, `make_unique.h`, manual handle release).
   - Check async tasks, callbacks, timers, and watchers against their actual resource model: tasks accessing host state or borrowed buffers (e.g., overlapped directory watchers) must cancel and drain/join before resource destruction, whereas self-contained background workers (e.g., async dictionary loaders) must revoke publication gates and cancel tokens without introducing blocking UI-thread joins or deadlocks.
   - Flag inheritance used solely for lifetime management, LSP-breaking overrides, duplicated cleanup across `return`/`catch`, fallible commit/flush/close operations left solely to destructors, and compound concurrent state lacking a coherent synchronization invariant.
   - Distinguish **legitimate exception boundaries** (C ABI entry points, thread roots, `noexcept` destructors/callbacks, Lua/plugin isolation converting exceptions to error codes or diagnostics) from **true error-masking slop** (silent `catch`, ignored operational errors, or phony recovery hiding broken state).
3. **Backend Sprawl, Dead Flags & Retirement Readiness (`DESIGN.md` §3, §4)**
   - Audit CMake options, `#ifdef` branches, factory registrations, and runtime fallbacks for dead/unimplemented switches (e.g., `WITH_SKIA_SOFTWARE_VIDEO`, unreferenced Skia visual tool remnants) and clean isolation seams needed before maintainer-approved or validation-gated retirements (`CoreCLR`, `AviSynth`, `DirectSound`, legacy audio backends).
   - Keep candidate Windows modernizations (`DESIGN.md` §4) clearly labeled as architecture/experiment proposals rather than assuming unvalidated migrations are pre-approved.
4. **Dependency Diet Across All Build & SDK Consumers**
   - Dynamically inspect current `#include` usage, `CMakeLists.txt`, `vcpkg.json` (including `features`), feature-`OFF` configurations, CLI subcommands, `CMakeLists.smoke.txt`, `CMakeLists.test.txt`, and downstream package exports in `cmake/AegisubCoreCAPIConfig.cmake.in` (`Shared` and `Static` components) before claiming any Boost sublibrary or third-party package can be dropped or narrowed.
5. **Test Suite & Living-Doc Restraint (`DESIGN.md` §8)**
   - Flag white-box assertions coupled to private caches, internal buffer capacities, retry counts, or undocumented log strings where observable domain/ABI/Lua contracts belong; flag duplicate fixtures, redundant unit tests strictly subsumed by clearer contract tests, and stale process docs contradicting live code.
   - Protect genuine regression tests guarding `.github/Memories/` invariants and documented external contracts (including legacy Lua compatibility behaviors).

### Report Format

Open the report in the conversation with the inspected short SHA, branch/worktree, workspace dirty/untracked norm state, and exact slice surveyed.

Rank findings into three sections:
1. **Verified / Suspected Correctness & Contract Bugs** (explicitly distinguish verified vs. unverified).
2. **Straightforward Internal Simplifications, Dependency Diet & Test Cleanup** (bounded, behavior-preserving changes).
3. **Cross-Module Redesign, Approved-Retirement Prep & Boundary Proposals** (requiring maintainer decision).

For each finding, state:
- Exact file paths, line ranges, symbols, and call sites (plus relevant commits or `.github/Memories/` entries).
- Which concrete cost from the **Real Cost Reduction Bar** it removes, given the file's role.
- Proposed change and any C ABI, CLI, Lua script compatibility, ASS/project metadata, CMake package, or runtime behavior impact.
- The observable test, contract invariant, or paired benchmark that verifies correctness.

Include a concise **`Keep as-is`** list at the end for suspicious-looking abstractions or compatibility paths investigated during the pass and confirmed necessary (with 1-line evidence), so future rounds do not re-litigate them. An empty or short finding list is a valid result. Stop after reporting and wait for maintainer selection.

## Implement Selected Findings

Carry forward **only** the maintainer-selected items and their stated constraints:

1. **Focused changes**: Keep one coherent, reviewable change per selected item with no unrelated churn. Respect the user's git tracking and review-before-commit instructions (never stage, track ignored/untracked norm files, or commit unless authorized).
2. **Build, Static Analysis & Formatting (`AGENTS.md`)**:
   - Run commands from the repository root; respect existing `build-dir` configuration (`RelWithDebInfo` / configure preset `release-x64`, build preset `relwithdebinfo-x64`) without overwriting user CMake settings.
   - Build affected targets and run directly relevant tests; run full `test-aegisub` for shared core, CLI/C ABI, Lua contract, runtime boundary, or cross-module changes, **verifying in test output that `gtest-run` actually executed** (not an empty fallback target).
   - Format new C++ files with `.clang-format` (format only changed lines `--lines=` on existing files; never format generated files such as `src/lsmas_native_api.generated.h`).
   - Run `clang-tidy` against the standalone Ninja-generated `build-tidy` compile database for modified `.cpp` files and introduce zero new `modernize-` or `performance-` warnings.
   - Check modified C++ code against `DESIGN.md` §5 (ownership hierarchy, async teardown model, LSP, RAII vs. explicit fallible commit, exception boundary discipline, and concurrency invariants).
3. **Claim-Matched Verification & Single Source of Truth**:
   - For bug fixes, check existing contract/regression coverage first and extend or add a focused behavioral regression test proportionate to recurrence risk and deterministic reproduction cost.
   - For hot-path or performance claims, run paired before/after benchmarks on the same machine, configuration, and workload (never infer performance from build success or smoke runs).
   - Update `DESIGN.md` or `.github/Memories/` in the same change whenever an approved retirement or boundary shift alters a documented fact.
4. Report modified files, exact verification commands and results (distinguishing passed, failed, and not run), and any remaining boundaries.
