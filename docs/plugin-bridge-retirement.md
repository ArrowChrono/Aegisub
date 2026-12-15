# Upgrading after CoreCLR Plugin Bridge retirement

[exp-20261206](https://github.com/ArrowChrono/Aegisub/releases/tag/exp-20261206)
was the last Windows prerelease with the bridge before this change. Its portable
7z included the native [DependencyControl 0.1.0](https://github.com/MIRIMIRIM/AegisubBridge/releases/tag/dc-v0.1.0)
manifest and DLL. It contained neither the adapter nor the managed samples.
Third-party builds and overlays can differ.

## Before the first launch

1. Close all Aegisub instances. Extract the new portable package into a **new
   directory**. An in-place overlay leaves files from older releases behind.
2. Make an offline copy of the complete installation and profile trees, including
   hidden files. Record relative paths, missing items and file hashes. Do not
   follow symbolic links, junctions or other reparse points. Preserve any
   separately configured roots as separate trees.
3. Review scripts and custom search paths on a copy with a separate profile.
   Isolate untrusted autoload entries before opening a project. Normal Lua files
   installed by an old updater can still run. The default scan checks direct
   entries in `?user/automation/autoload` and `?data/automation/autoload`.
   A custom path may expose backups, staged scripts or old wrappers.

## Scripts and builds

Managed extensions and native NativeAOT plugins using the same host no longer
load. Their macros, query state, declarative UI, services, activation rollback
and package transactions are gone. Manifests are unsupported as scripts.
Directory watching, font ZIP export and SceneChange use independent runtimes.
The public CoreAPI SDK, LuaJIT, LuaLS and DAP remain available.

Calls to `aegisub.plugin.invoke` fail. Wrappers such as `l0.DependencyControl`
and Updater can fail during import or later use. Supply trusted local modules
or port the script to an independent implementation. There is no bundled
replacement for managed extensions or automatic installation and updates.
The implicit field lookup for `require("pkg.Export")` has also been removed,
even for unrelated Lua code. Use `require("pkg").Export` for a field or ship a
real submodule. Existing real submodules retain precedence.

Remove `WITH_PLUGIN_BRIDGE`, `AEGISUB_DOTNET_HOST_PACK_NATIVE_DIR` and
`AEGISUB_PLUGIN_BRIDGE_RUNTIME_DIR` from build commands. Old cache entries
cannot enable the host. Use a fresh output directory and inspect downstream
overlays for stale plugins. The .NET SDK is still needed for NativeAOT builds.

## Interrupted updates and rollback

The new host leaves old records in place. It does not replay transactions or
repair prior damage. Preserve all of the following during upgrade, uninstall
and rollback.

- `<exe>/plugins` and `?user/managed-plugins` including `plugins` and `staging`
- `?user/automation` including `autoload`, `include` and the entire
  `.dependency-control/staging/<transaction>/` tree with `.native-journal-v1`,
  `.native-backup` and staged payloads
- `?user/dependency-control`, `?user/config` and any locations selected by
  `AEGISUB_DEPENDENCY_CONTROL_AUTOMATION_ROOT`,
  `AEGISUB_DEPENDENCY_CONTROL_STATE_ROOT` or
  `AEGISUB_DEPENDENCY_CONTROL_LEGACY_CONFIG_ROOT`

Older recovery code can remove an already restored file on a second attempt,
or leave a new file in place after losing its backup. **Do not start an older
build against an unfinished transaction**, even with new installations disabled.
On the offline copy, compare each original destination with its journal entry,
staged payload and backup. Restore individual files manually only after the
owner confirms both source and destination. Leave uncertain or missing backups
untouched and look for an independent backup. For rollback, use a matching
older application and distribution together with an isolated known-good
profile. If isolation is impossible, suspend rollout and retain the evidence.
