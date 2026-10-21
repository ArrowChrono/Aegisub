# Explicit charset intake fixtures

`source.ass`, `source.ssa`, and `source.srt` are authored UTF-8 literal content
oracles. `legacy-windows1252.ass` and `.ssa` encode their corresponding source as
Windows-1252 without a BOM. `utf16le-no-bom.srt` encodes `source.srt` as UTF-16LE
without a BOM; `utf8-bom.srt` has the same text encoded as UTF-8 with a BOM.
No converter output is used as the expected imported-text oracle.

Reproduce the encoded files from the repository root with PowerShell 7:

```powershell
[Text.Encoding]::RegisterProvider([Text.CodePagesEncodingProvider]::Instance)
$legacy = [Text.Encoding]::GetEncoding(1252, [Text.EncoderExceptionFallback]::new(), [Text.DecoderExceptionFallback]::new())
$utf16 = [Text.UnicodeEncoding]::new($false, $false, $true)
$utf8bom = [Text.UTF8Encoding]::new($true, $true)
$d = 'tests/fixtures/charset-intake'
foreach ($ext in @('ass', 'ssa')) {
    $text = [IO.File]::ReadAllText("$d/source.$ext")
    [IO.File]::WriteAllBytes("$d/legacy-windows1252.$ext", $legacy.GetBytes($text))
}
$text = [IO.File]::ReadAllText("$d/source.srt")
[IO.File]::WriteAllBytes("$d/utf16le-no-bom.srt", $utf16.GetBytes($text))
[IO.File]::WriteAllText("$d/utf8-bom.srt", $text, $utf8bom)
```

ASS and SSA each have four events, including a Comment, with literal French,
Spanish, and German text. Exact start/end milliseconds are `(1230,3450)`,
`(4560,6780)`, `(7890,9010)`, `(10120,11340)`. Their source files specify complete
styles, actor/layer-or-marked/margin/effect fields, and script metadata. ASS also
contains extradata ID 0, key `charset.key`, value `payload-café`, referenced by
its first event. The `{=0}` serialized reference prefix is not editable Text.

Both SRT encodings have four multilingual events with exact start/end
milliseconds `(125,1875)`, `(2345,4567)`, `(6789,8901)`, `(10013,11237)`.
Physical newlines become ASS `\N`; literal braces remain literal. This plain
SRT content remains natively savable; tests request ASS SaveAs explicitly to
preserve the original UTF-16 source. The chosen decoding does not create a remembered
encoding override for subsequent ordinary Open or Recent intake.

The intended explicit choices are `Western (Windows-1252)` and
`Unicode (UTF-16LE)`. `English (US-ASCII)` on either Windows-1252 fixture is a
strict conversion-error partition, not a claim that every incorrect charset
must fail: some wrong decodings legitimately produce different valid text.
