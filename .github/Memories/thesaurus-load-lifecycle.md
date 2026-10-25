# Shared thesaurus load lifecycle

## Cancellation history

- `Thesaurus::OnLanguageChanged` cancels the previous request before resetting
  the dictionary or taking any early return. Empty language and missing complete
  idx/dat pairs invalidate pending publication just like a valid language switch.
  Moving cancellation after path validation lets an old result restore a
  dictionary under a disabled or missing-language setting.
- The stale-publication window originated in `dbf5af1d4914` when construction
  became asynchronous. `548fbd814` added cancellation after the early returns;
  `61ef27848` preserved that ordering while improving lifetime ownership.
  The authorized exp-first repair is `bd705c79d`, integrated into Gac as
  `a492495ba`. That cancellation repair did not itself authorize a readiness API.

## State and publication contract

- The separately approved API is `Thesaurus::State` with `Unavailable`, `Loading`
  and `Ready`, queried by `GetState()` and observed through the no-argument
  `AddStateChangedListener`. State reads, transitions and notifications belong to
  the UI thread. A signal is emitted only when the enum value changes;
  Loading-to-Loading language changes do not produce a duplicate state signal.
  Consumers must also observe the existing language option and reread current
  state on notification rather than assume every observer sees the same old edge
  under reentrancy.
- An empty language remains the disabled setting. Missing dictionary pairs and
  recognized construction failures are Unavailable; a current installed result
  is Ready. Ready does not certify every dictionary entry. Empty `Lookup` results
  or `GetLanguageList` membership cannot establish readiness; only Ready plus an
  empty query result represents no suggestions from the loaded dictionary.
- A worker captures resolved dictionary paths, its shared cancel token and the
  wrapper's weak UI lifetime. `MainAsyncIfAlive` receives the constructed
  `unique_ptr` by move, so the queued UI callback owns the result without borrowing
  the worker's stack or blocking the worker on a UI pump. The wrapper owns the
  current dictionary and strong UI activation lifetime. Success and failure
  publication both require the live lifetime, uncancelled token and current-token
  identity; retired requests cannot change the dictionary or state.
- The construction catch covers only the real dictionary constructor. Recognized
  failures are logged and publish Unavailable through the same guarded UI path.
  State-listener exceptions are not reclassified or swallowed as load failures.
  State notifications are the final action of their publication/transition path,
  after request ownership and state are established, permitting language-change
  reentrancy without restoring the superseded request.
- This asynchronous publication boundary belongs to the new Gac consumer/state
  contract. Its regression proves that a retired pending publication cannot make
  background shutdown depend on another UI pump; it is not a claim that an old
  wx application shutdown failure was reproduced. Language cancellation and
  object retirement remain separate guards, not Gac menu workarounds.
- `OnPathChanged` still only invalidates the language-list cache: no path hot
  reload, cancellation or new dictionary manager is introduced. A pending or
  installed dictionary retains its captured path until a later language reload
  or new wrapper construction resolves the then-current path.

## Source-bound shared test evidence

[The wrapper tests](../../tests/tests/thesaurus_loader.cpp) use real UTF-8 idx/dat
files, an invalid-encoding construction failure and a controlled main queue.
They cover UI-thread state transitions, no-result readiness, reentrant language
changes, stale success/failure, retired observers, Path cache-only behavior,
listener exception propagation and shutdown before pumping a retired callback.
Cleanup retires the owner, releases queued work and joins workers before restoring
global configuration or deleting temporary dictionaries.

The 2026-10-25 consumer evidence is retained under
`artifacts/gac-inline-thesaurus-20261025/consumer/`:

- `api-red-build.json` and its logs: expected compile failure for the missing
  state API, not a runtime test result.
- `publication-red.xml`: 22 tests, 21 passed and one failed,
  `ThesaurusLoaderTest.retired_pending_publication_does_not_block_background_shutdown`.
  The pre-pump shutdown assertion failed with synchronous publication; the process
  completed its bounded cleanup rather than timing out.
- `shared-focused.xml`: the same 22 tests passed after move-owned asynchronous
  publication, with zero failures, errors or skips.
- `full-cpp.xml`: 2,993 tests = 2,971 passed + 22 skipped, zero failures/errors,
  on Windows x64 RelWithDebInfo. These shared/unit results are not wx or Gac GUI
  acceptance. The original red records remain evidence, not erased by later green.
