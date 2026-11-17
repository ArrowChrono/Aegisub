# Preferences GacGen timeout investigation

## Scope and identity

This is the bounded follow-up to the [1.5.2.0 upgrade timeout](gacui-1.5.2.0-upgrade.md#verification-and-evidence),
not a replacement for its original failure record. No GUI was started.
Evidence is under `build-gacui/artifacts/gacgen-preferences-timeout-20261117/`
in the GAC worktree. `identity.json` preserves source/tool identities,
`events.jsonl` owns process lifecycles, and every sample retains its exact
input, stdout/stderr, telemetry, result and any CDB logs/minidumps.

- Application baseline: `d9c2112a4f29f619eebf1a0d26dd4c7cff087be3` plus the
  preserved pre-existing dirty worktree. `verification.json` identifies the final
  scoped patch; protected files are not part of that patch.
- SDK release `1.5.2.0`, gitlink/checkout
  `5216547295da106812809b3820039663bf0658ee`; matching `Reflection64.bin`
  and dependency `ScriptedResource.bin` files were copied with the compiler.
- Windows x64, VS18 MSVC `19.51.36263.0`, `RelWithDebInfo`, `/O2 /Ob1 /Zi /MD`;
  compiler flags were not changed. Ryzen 7 9700X, 8 cores / 16 logical CPUs,
  approximately 47 GiB physical memory. CDB `10.0.29617.1000` used matching
  private PDBs and the host-provided local symbol cache, without downloads.
- Authored Preferences XML SHA-256:
  `92495227d93ca00e6d6d25b1fde444b0d0bfd1866a4a73afefa35977488c9774`.
  The staged resource is byte-identical to the original failure input
  (SHA-256 `3408f917b3ce951420207c57a6aac744335d9df4eed3ce3254712a5e717a0b1e`).
  Dependency paths were rebound to retained copies; their binary identities did
  not change between variants.

## Bound and load conditions

The predeclared ledger permits at most 10 measurement allocations, with a fixed
UTC deadline of 12:43:26 on 2026-11-17. A generation retains the original runner's
300-second timeout and a 360-second outer safety bound. No counter or deadline
was reset. Each sample starts with absent, independent generated outputs;
this is output-cold, not a cleared OS file cache or a full dependency rebuild.

Idle means no other build process was present at preflight. Normal background
application activity was not controlled, so this is not a quiet-machine latency
benchmark. The loaded condition starts four real MSVC compilations, two each
of the pinned `GacUICompiler.cpp` and `VlppWorkflowCompiler.cpp`, with independent
objects/PDBs and the same optimization/debug settings. This is a bounded
compiler burst, not sustained saturation or an exact replay of the historical
whole-unit build. Telemetry records the actual compiler overlap and completion.
Available memory below 2048 MiB stops the experiment rather than forcing pressure.

The first idle/load pair of each variant permits CDB snapshots at 20, 60, 150
and 240 seconds if still running; the second pair has no debugger. Attach uses
`-pv` only for an executable/path/start-time/parent-verified child of this
measurement. Snapshots read stacks, save a minidump, detach, and record that the
target remains live. This pauses the owned target briefly; it is not a profiler
or an unperturbed timing. Sampling is approximately every five seconds.

## Measured results

All times are wall seconds for the retained runner sample. CPU is the last
sampled generator CPU time, not an invented post-exit total. Peaks are sampled
private memory, not a leak measurement.

| Variant / condition | Wall seconds | Runner exit | Last sampled CPU seconds | Peak private MiB |
| --- | ---: | ---: | ---: | ---: |
| Stock idle 1, with CDB | 300.237 | 1, timeout | 287.688 | 425.9 |
| Stock compiler load 1, with CDB | 144.393 | 0 | 117.297 | 444.3 |
| Stock idle 2, no debugger | 114.026 | 0 | 110.062 | 444.7 |
| Stock compiler load 2, no debugger | 145.021 | 0 | 125.500 | 458.9 |
| Fixed idle 1, with CDB | 50.806 | 0 | 44.812 | 377.4 |
| Fixed compiler load 1, with CDB | 77.839 | 0 | 57.281 | 568.1 |
| Fixed idle 2, no debugger | 46.996 | 0 | 45.656 | 568.0 |
| Fixed compiler load 2, no debugger | 70.900 | 0 | 52.250 | 357.1 |

The failed stock sample first reported pass 9 at 107.23 seconds and still
reported it at 299.44. The successful stock samples first reported pass 9 at
51.43–83.37 seconds and finished 60.60–64.61 seconds later. After the fix,
completion followed the last observed pass-8 sample within 4.48–9.30 seconds,
including RPC validation, C++ generation and final resource serialization.
These are polling bounds, not exclusive function timings. The four compiler
workers overlap the first approximately 41–49 seconds of loaded samples;
all 16 measured worker compilations exited 0. Peak memory did not consistently
decrease and no memory-performance improvement is claimed.

There were eight actual Preferences measurement generations and two additional
setup allocations with no generator launched; the ledger reached 10 without
resetting. `harness-failures.md` retains every harness failure: the initial UTC
comparison, a post-timeout CPU query, two compiler-environment setup failures,
and a verifier include-path error. The first timeout summary was reconstructed
from already-saved process events/telemetry after its summary writer failed;
its CPU field is explicitly sampled, and the raw timeout remains a failure.
No incomplete setup is counted as a generator pass.

## Located cause and owning fix

The new stock idle sample really timed out at 300 seconds with no success stamp.
At 150 and 240 seconds, both CDB stacks were inside
`Workflow_GenerateRpcMetadata -> Workflow_RecordModuleScriptPositions ->
WorkflowScriptPositionVisitor::Traverse -> Dictionary::Add ->
CallMoveAssignmentsOverlapped<ScriptPositionRecord>`. Main-thread CPU continued
to advance; the generator's sampled peak private memory was about 426 MiB,
with at least 5103 MiB available system memory. This was active CPU work,
not evidence of a deadlock or generator memory exhaustion. Earlier stacks
show semantic analysis in pass 8, distinguishing it from the long pass 9 map.

The SDK builds an AST-node-to-source-position sorted map unconditionally before
RPC validation and discards it at the end of pass 9. Every insertion can move
the remaining nontrivial records in a contiguous list, giving quadratic worst-case
construction. The map's consumer is `Workflow_TranslateErrors`, not successful
RPC validation. The fix moves that construction into the actual RPC error
branch, matching the existing `Workflow_GenerateAssembly` diagnostic pattern.
Validation still runs for every valid resource; error translation and common
map cleanup remain enabled.

[Compiler preparation](../cmake/GacuiCompiler.cmake) verifies the pinned source
fingerprint and both exact-once substitutions before writing a build-local
`GacUICompiler.cpp`. [The compiler target](../cmake/GacuiCodegen.cmake) compiles
that copy. Neither the SDK checkout, XML, optimizer flags, metadata, runtime,
resource-output validation nor the 300-second runner was modified.

Local release history attributes the unconditional call to import commit
`3a12a672903f13b1fa85ec2e0828e4801d846c99` (2026-08-22). The complete
`GacUICompiler.cpp` is identical in releases 1.5.1.2 and 1.5.2.0. This hotspot
predates the upgrade; that does not establish equal whole-generator throughput
between releases or explain every source of timing variation. No matched
old-release performance comparison was run.

## Verification

The actual `cmake --build build-gacui-1.5.2.0 --config RelWithDebInfo
--target AegisubGac --parallel 4` entry exited 0 in 210.628 seconds. All 45
resource stamps were written after that build started, and the real executable
linked successfully. `entry-build.log` and `build-stages.jsonl` retain the result.
This is fresh resource generation with warm dependencies, not a full clean
rebuild of every dependency. No entry retry was needed.

The full C++ suite used the existing wx-enabled `build-gacui-1.5.2.0-unit`
configuration and `test-aegisub` target, concurrently with entry verification,
not with the timed controls. It exited 0: 3260 reported, 3208 passed, 52 skipped,
zero failures/errors/disabled tests. `unit-results.xml` owns the exact
selection and skip records; `unit-summary.json` summarizes them. These units
do not load GacUI and are not proof of compiler or GUI behavior.

### Test-value evidence

The saved `task.patch` and its SHA-256 in `verification.json` bind the final
source/test/helper changes to the baseline above. Stock and fixed executable
identities are recorded separately; no source was reverted in the dirty
worktree to manufacture a counterfactual.

| Contract / case | Stock counterfactual | Correct implementation | Evidence and limit |
| --- | --- | --- | --- |
| Valid Preferences generation completes under the unchanged 300-second resource deadline | **Executed: detected**; idle 1 exited 1 with the timeout and repeated native stacks locating the redundant map. Three other stock runs passed; none is discarded. | Four bounded runs passed: two idle and two compiler-loaded, including an uninstrumented pair. | `summary.json`, per-sample inputs, telemetry, stdout/stderr and CDB logs/dumps. This identifies the valid-path bottleneck, not all future timeout causes. |
| Generated C++ remains unchanged for the same resource/dependency binaries | Successful stock idle 2 is the output reference. | All six generated C++ files in each of the four fixed samples are byte-identical to that reference. | Per-sample `output-comparison.json`; all four staged input XML files are also identical. |
| RPC validation still rejects an invalid attribute at its authored origin | Preservation check passed: `H0` at XML `(15, 1)`, runner exit 1, no stamp. | The identical fixture/check passed with the fixed compiler. | `rpc-diagnostics-stock/`, `rpc-diagnostics-fixed/`, and [the real-process check](../tests/smoke/gacui_codegen_diagnostics_smoke.cmake). This is preservation, not a claimed red performance test. |
| Unknown compiler sources do not silently receive the adaptation | Not applicable to the old compiler target. | Matching source accepted; an owned copy with an appended marker rejected with exit 1 before output. Built source equals the verified prepared copy. | `preparation-accepted.log`, `preparation-rejected.log`, and `compiler-only.patch`. |

The original upgrade failure and the new idle timeout remain failures.
No failed native sample was discarded or retried under the same identity.
The protected tracked-worktree patch is unchanged, the SDK checkout remains
clean at its pin, and no measured generator or CDB process remained live at
final ownership review.

## Residual limits

This fixes unnecessary diagnostic-map construction for valid resources, not the
SDK's generic sorted dictionary implementation. A very large invalid resource
can still pay that cost when precise diagnostics are needed. Pass 8 semantic
analysis remains substantial, and different CPU/memory pressure can still exceed
a wall-clock deadline. The finite matrix is not a universal no-timeout claim.
Other SDK releases, platforms, valid RPC interface generation, GUI/runtime
behavior and sustained/full cold-build saturation are not dynamically covered
by these measurements.
