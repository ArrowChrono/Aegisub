# Secondary Bitmap Subtitle Decoder

## Scope

The decoder path exists only for the secondary subtitle strip. Primary ASS
editing and rendering continue to use `AssFile` and `SubtitlesProvider`
(libass/CSRI). Text secondary subtitles also continue to be imported into an
`AssFile`.

The supported bitmap codecs are HDMV PGS and DVD/VobSub. Aegisub supports:

- external `.sup` / `.pgs` files, parsed by Aegisub's lightweight SUP reader;
- external VobSub `.idx` files with a paired `.sub` MPEG-PS data file, parsed
  and packetized by Aegisub's VobSub reader;
- `S_HDMV/PGS` tracks in Matroska containers, demuxed by Aegisub's existing
  libmatroska backend;
- `S_VOBSUB` tracks in Matroska containers, with the IDX-style CodecPrivate
  header passed through to the decoder.

Other containers are not delegated to the decoder plugin and are out of scope.

## Responsibility boundary

Aegisub owns file access, Matroska scanning, track selection, content-encoding
removal, timestamps, source reload, target allocation, and display. It
normalizes supported sources into `SecondarySubtitlePacketStream` with
nanosecond timestamps and the stable codec ids `hdmv-pgs` or `dvd-subtitle`.
For external VobSub, `.idx` is the canonical user-facing path; Aegisub watches
both files and removes the `.sub` MPEG-PS/PES envelope before packet delivery.

The private secondary_subtitle_decoder adapter owns decoder selection and the
single-threaded session. Both backends build a random-access timeline from
borrowed packet data. PGS composition segments define the authored canvas.
DVD streams use the IDX size and palette, with video dimensions as a fallback.
The decoder overwrites the entire premultiplied BGRA8 overlay, including empty
frames. HDR and primary video composition are outside this contract.

## Windows x64

The [Windows dependency preparation](build-clang.md) stages the Kasane C header
and DLL before CMake configuration. The application and tests load the same
executable-relative `csri/kasane.dll` used by CSRI. Bitmap decoding accesses
`kasane_get_api` directly and works independently of the CSRI provider setting.
The adapter checks the returned table size, capabilities, function pointers and
codec support before offering a bitmap source.

The first render feeds the packets in decode order to a temporary stream builder.
After a successful finish, the session owns a track and renderer. Each query uses
nanoseconds and copies pixels with `write_bgra` before releasing the frame.
Flipped targets keep the allocation base and specify a last-row offset and
negative stride. The module remains loaded until the last session is released.

## Optional Ragbag plugin

Ragbag is still supported via `ragbag_subtitle_decoder_init_v1` in the
executable-relative `runtimes/` directory. The Windows portable package ships
Kasane only. A manually installed Ragbag plugin can handle missing or incompatible
Kasane runtimes and unsupported codecs. If Kasane reports an unsupported stream
variant during decoding, the adapter starts Ragbag from the first packet to
reconstruct palette and object state. Malformed streams surface as decode errors.
Initialization failures are retained until the source changes.

Builds without the Kasane SDK, including non-Windows builds, use Ragbag directly.
Without a compatible decoder only the affected bitmap sources are unavailable.
