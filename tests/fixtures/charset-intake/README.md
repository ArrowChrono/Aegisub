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

## TXT and MicroDVD explicit decoding

`source.txt`, `source-no-header.sub`, and `source-embedded.sub` are additional
UTF-8 authored oracles. Their `legacy-windows1252` variants have no BOM; their
`utf8-bom` twins contain the same text with a UTF-8 BOM. Reproduce them using the
same strict `$legacy` and `$utf8bom` encoders above:

```powershell
foreach ($names in @(
    @('source.txt', 'legacy-windows1252.txt', 'utf8-bom.txt'),
    @('source-no-header.sub', 'legacy-windows1252-no-header.sub', 'utf8-bom-no-header.sub'),
    @('source-embedded.sub', 'legacy-windows1252-embedded.sub', 'utf8-bom-embedded.sub')
)) {
    $text = [IO.File]::ReadAllText("$d/$($names[0])")
    [IO.File]::WriteAllBytes("$d/$($names[1])", $legacy.GetBytes($text))
    [IO.File]::WriteAllText("$d/$($names[2])", $text, $utf8bom)
}
```

TXT's last line intentionally has no trailing newline. With actor separator
`=`, comment prefix `!!`, and Include Blank enabled, its eight imported rows are:

| Text | Actor | Comment |
| --- | --- | --- |
| `prologue café €` followed by two spaces | empty | false |
| `“été” français` followed by two spaces | `Narrateur` | false |
| `continued español niño` | `Narrateur` | false |
| `review = literal Grüße` | empty | true |
| empty | empty | true |
| empty | empty | true |
| `acción` | `Second` | false |
| `café tail without actor` | `Second` | false |

Every TXT event is untimed (0/0 milliseconds), layer 0, style Default, with
empty effect and zero margins. Disabling Include Blank skips the physically
empty fifth line but retains the whitespace-only sixth line as a comment.
Alternative `:` / `#` / false values are used as cancellation/default-state
witnesses, not as aliases for the primary import settings.

Both MicroDVD sources contain four literal events. Physical `|` becomes ASS
`\N`; `{y:i}` remains literal text. `source-embedded.sub` adds a leading 25 FPS
header. Exact start/end milliseconds for that header (or selected 25 FPS) are
`(980,1980)`, `(1980,2980)`, `(2980,3980)`, `(3980,4980)`.
For an owned current-video snapshot of 20 FPS, the headerless source instead
imports `(1225,2475)`, `(2475,3725)`, `(3725,4975)`, `(4975,6225)`.
All MicroDVD events are Dialogue, layer 0, style Default, with empty actor and
effect and zero margins. The source headers and four texts are literal in the
corresponding UTF-8 `.sub` files; no parser output supplies the expected values.
