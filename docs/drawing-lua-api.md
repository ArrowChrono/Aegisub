# Migrating scripts from the built-in Drawing API

Aegisub no longer preloads `aegisub.drawing`, `aegisub.shape` or `shape`.
This affects the entire module, including path objects, basic shapes, transforms,
measurements, boolean operations and outlines. Scripts that relied on the old
module setting `_G.shape` also need an external provider.

Install a compatible module on the Automation Lua search path before running
these scripts. Existing `require` calls work only if the provider exports the
same module names. Otherwise update the imports and calls to match the provider.
Without a provider, `require` fails with a module lookup error.

The planned standalone provider is `a3shape`. It is not bundled with Aegisub.
For porting, the previous API reference and tests are available at revision
`2d3c122504` in this repository. Aegisub still handles ASS drawings and vector
clips internally. Building with Skia audio does not restore the Lua modules.
