# Spelling and thesaurus retirement

Windows, Linux and macOS no longer offer full-script spell checking, live
underlines, suggestions, automatic or batch replacements, personal word
editing, dictionary language and directory settings, or thesaurus lookup and
replacement. The old dialog could apply a replacement to a different subtitle
after switching lines. The dialog and its write path have been removed.
Double-click selection, ASS highlighting and the standard editing and split
commands remain available. No text is sent to a replacement service.

The menu and toolbar command `subtitle/spellcheck` and its macOS defaults
`Ctrl-:` and `Ctrl-;` (Command on macOS) are retired. Old bindings no longer
claim keys. Existing dictionary settings and bindings are saved as inactive
profile data. Lua scripts can still resolve `?dictionary` with
`aegisub.decode_path`. Resolving the path does not load a dictionary.

Before upgrading, close Aegisub and back up your profile, including
`config.json` and `hotkey.json`, and any portable or custom dictionary folders.
Keep personal `user_*.dic` files and matching `.aff`/`.dic` and `.idx`/`.dat` pairs.
The new version leaves these files in place. To roll back, install the entire
previous package in a separate directory and restore the pre-upgrade profile
copy. Keep DLLs from different versions separate. Avoid using the old dialog
for replacements after a line change.

Packagers can drop `WITH_HUNSPELL` and the development package. We no longer
ship dictionary bundles, standalone Windows dictionary installers, the
Hunspell backend, the macOS system checker integration or the source utility
`tools/repack-thes-dict.cpp`. External builds that use this utility can keep
its source from the previous release. The public C ABI is unchanged.
