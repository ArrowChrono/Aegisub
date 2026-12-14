# Embedded fonts in subtitle previews

Opening an ASS or SSA file does not opt its attachments into font registration. Keep serializing the `[Fonts]` section for renderers. A successful save and reload proves byte preservation only. External renderers may interpret the script independently.

## Source and lifetime

- Treat ASS and SSA attachments as untrusted document data. The application registers zero faces and decodes zero font bytes from these entries for preview, regardless of name, declared format, size or validity. This limit does not bound parsing, serialization or explicit extraction. Invalid fonts remain available for export.
- The native libass provider disables automatic extraction. MKV transient fonts are registered on its private library before renderer setup. ASS attachments never participate in a name collision. Leave matching between MKV faces and installed fonts to libass and its system provider. A family name alone cannot guarantee which face wins.
- Keep the undoable attachment list separate from the MKV transient set. The primary document compares transient sets by identity, emptiness or matching nonzero generation. The secondary session takes its own source's set and the style preview uses its window's document. Windows system font changes invalidate the catalog and request a provider reload.
- Replacing a track does not unregister fonts. Asynchronous initialization owns its fonts and shared state until completion. Destroy a loaded track before its renderer and library. A future opt-in would require separate source identities, per-document library replacement on content changes, explicit face selection rules, validation and resource budgets before registering any bytes.

## Backend limits

The bundled CSRI libass source also disables extraction. On Windows, activated CSRI providers share process font resources by generation. The final lease releases those resources after the provider closes its instance. This cannot guarantee isolation between windows, even with separate tracks. External CSRI plug-ins control their own parsing and matching. Preserve the input script and do not extend CSRI leases to ASS attachments.

## Windows provider comparison

At `51607e07a`, a RelWithDebInfo x64 probe used `SubtitlesProviderFactory`, `LoadSubtitles` and `DrawSubtitles` with two live libass providers, AAA at 500 ms on a zeroed 640 by 360 BGRA frame. One provider had no transient fonts. The other received the same fixture bytes through `TransientFontSet`. The table gives the first 16 SHA-256 digits of each complete frame. These values are local observations, unsuitable as cross-machine test expectations.

| Requested face | No attachment and ASS only | Transient registration |
| --- | --- | --- |
| Aegisub GDI Variant Fixture (`regular.ttf`) | ArialMT `0F20AE25746090D3` | AegisubGdiVariantFixture-Regular `2969EBA29349F87B` |
| Source Sans Pro (HarfBuzz `cff1_seac.otf`) | ArialMT `0F20AE25746090D3` | SourceSansPro-Regular `6CF543B21A1C3268` |

The first provider retained the fallback after attachment removal and after closing the second provider. Renderer reinitialization preserved each transient result. An empty event list produced a blank frame. A separate Windows run with two activated `CSRI/pf-xy-vsfilter_textsub` providers and the same generation logged one resource, two leases, one remaining lease and finally one removed resource. The bundled CSRI backend was inspected in source only. The libass comparison exercises provider isolation and reinitialization directly. It does not simulate a desktop font installation or prove the behavior of another backend.
