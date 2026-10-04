"""Generate and independently validate the lossless, synthetic A/V workflow fixtures."""

import argparse
from fractions import Fraction
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import wave


WIDTH = 320
HEIGHT = 180
FPS = 25
FRAMES = 50
SAMPLE_RATE = 48000
SAMPLES = 96000


def run(command):
    return subprocess.run(command, check=True, capture_output=True, timeout=30)


def color(frame, replacement):
    if replacement:
        return 220 - 2 * frame, 160 - frame, 30 + 2 * frame
    return 20 + 3 * frame, 40 + 2 * frame, 80 + frame


def sample(index, replacement):
    value = ((index % 257) - 128) * 128
    return -value if replacement else value


def relative_directory(value, root):
    path = Path(value)
    if path.is_absolute() or not path.resolve().is_relative_to(root):
        raise ValueError("Output directories must be repository-relative")
    path.mkdir(parents=True, exist_ok=True)
    return path


def create_inputs(directory, name, replacement):
    raw = directory / (name + ".bgr0")
    with raw.open("wb") as stream:
        for frame in range(FRAMES):
            red, green, blue = color(frame, replacement)
            stream.write(bytes((blue, green, red, 0)) * (WIDTH * HEIGHT))
    pcm = directory / (name + ".wav")
    with wave.open(str(pcm), "wb") as stream:
        stream.setparams((1, 2, SAMPLE_RATE, 0, "NONE", "not compressed"))
        stream.writeframes(struct.pack("<" + str(SAMPLES) + "h", *(
            sample(index, replacement) for index in range(SAMPLES))))
    return raw, pcm


def validate(ffmpeg, ffprobe, output, directory, replacement, ordinal=0, multitrack=False):
    probe = json.loads(run([
        ffprobe, "-v", "error", "-count_frames", "-show_entries",
        "stream=index,codec_name,codec_type,width,height,pix_fmt,r_frame_rate,"
        "nb_read_frames,sample_fmt,sample_rate,channels,start_time:format=duration",
        "-of", "json", str(output),
    ]).stdout)
    video = [stream for stream in probe["streams"] if stream["codec_type"] == "video"]
    audio = [stream for stream in probe["streams"] if stream["codec_type"] == "audio"]
    expected_tracks = 2 if multitrack else 1
    if len(probe["streams"]) != 2 * expected_tracks or len(video) != expected_tracks or len(audio) != expected_tracks:
        raise ValueError("Fixture has an unexpected number of video/audio streams")
    if multitrack and [stream["codec_type"] for stream in probe["streams"]] != ["video", "audio", "video", "audio"]:
        raise ValueError("Multitrack fixture must interleave video and audio stream indices")
    video, audio = video[ordinal], audio[ordinal]
    if (video["codec_name"], video["pix_fmt"], video["width"], video["height"],
            video["r_frame_rate"], int(video["nb_read_frames"])) != (
            "ffv1", "bgr0", WIDTH, HEIGHT, "25/1", FRAMES):
        raise ValueError("Unexpected lossless video metadata")
    if (audio["codec_name"], audio["sample_fmt"], int(audio["sample_rate"]),
            audio["channels"]) != ("flac", "s16", SAMPLE_RATE, 1):
        raise ValueError("Unexpected lossless audio metadata")
    if float(probe["format"]["duration"]) != 2.0 or any(
            float(stream["start_time"]) != 0 for stream in (video, audio)):
        raise ValueError("Fixture streams must share the exact zero-based two-second timeline")
    timestamps = json.loads(run([
        ffprobe, "-v", "error", "-select_streams", f"v:{ordinal}", "-show_entries",
        "frame=best_effort_timestamp_time,key_frame", "-of", "json", str(output),
    ]).stdout)["frames"]
    if len(timestamps) != FRAMES or any(
            Fraction(frame["best_effort_timestamp_time"]) != Fraction(index, FPS)
            or frame["key_frame"] != 1 for index, frame in enumerate(timestamps)):
        raise ValueError("Decoded frames must be intra frames at exact 40 ms intervals")

    pixels = directory / (output.stem + f"-{ordinal}-decoded.bgra")
    run([ffmpeg, "-nostdin", "-hide_banner", "-loglevel", "error", "-y", "-i", str(output),
         "-map", f"0:v:{ordinal}", "-an", "-pix_fmt", "bgra", "-f", "rawvideo", str(pixels)])
    frame_bytes = WIDTH * HEIGHT * 4
    if pixels.stat().st_size != FRAMES * frame_bytes:
        raise ValueError("Decoded video byte count does not match all 50 frames")
    with pixels.open("rb") as stream:
        for frame in range(FRAMES):
            # Derive the expected bytes from the contract, not the encoder input
            # or a previously decoded frame. Check every pixel and alpha byte.
            if replacement:
                red, green, blue = 220 - 2 * frame, 160 - frame, 30 + 2 * frame
            else:
                red, green, blue = 20 + 3 * frame, 40 + 2 * frame, 80 + frame
            expected = bytes((blue, green, red, 255)) * (WIDTH * HEIGHT)
            if stream.read(frame_bytes) != expected:
                raise ValueError(f"Decoded pixels differ from the formula at frame {frame}")
        if stream.read(1):
            raise ValueError("Unexpected trailing decoded video bytes")

    pcm = directory / (output.stem + f"-{ordinal}-decoded.s16")
    run([ffmpeg, "-nostdin", "-hide_banner", "-loglevel", "error", "-y", "-i", str(output),
         "-map", f"0:a:{ordinal}", "-vn", "-c:a", "pcm_s16le", "-f", "s16le", str(pcm)])
    data = pcm.read_bytes()
    if len(data) != SAMPLES * 2:
        raise ValueError("Decoded PCM does not contain exactly 96000 samples")
    for index, (actual,) in enumerate(struct.iter_unpack("<h", data)):
        expected = ((index % 257) - 128) * 128
        if replacement:
            expected = -expected
        if actual != expected:
            raise ValueError(f"Decoded PCM differs from the formula at sample {index}")

    return {
        "file": output.name,
        "track_ordinal": ordinal,
        "video_stream_index": video["index"],
        "audio_stream_index": audio["index"],
        "bytes": output.stat().st_size,
        "sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
        "probe": probe,
        "verified_frames": FRAMES,
        "video_timestamps": "all 50 intra frames at 40 ms intervals from zero",
        "verified_pixels": FRAMES * WIDTH * HEIGHT,
        "verified_pcm_samples": SAMPLES,
        "pixel_comparison": "exact BGRA, including alpha 255",
        "pcm_comparison": "exact signed 16-bit formula",
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--multitrack-only", action="store_true")
    parser.add_argument("--ffprobe", default="ffprobe")
    parser.add_argument("--output-dir", default="tests/fixtures/media-workflow")
    parser.add_argument("--artifacts-dir", default="build-dir/artifacts/gacui-media-workflow/fixtures")
    args = parser.parse_args()
    root = Path.cwd().resolve()
    if not (root / "CMakeLists.txt").is_file():
        raise ValueError("Run this generator from the repository root")
    output = relative_directory(args.output_dir, root)
    artifacts = relative_directory(args.artifacts_dir, root)
    results = {
        "ffmpeg": run([args.ffmpeg, "-version"]).stdout.decode().splitlines()[0],
        "ffprobe": run([args.ffprobe, "-version"]).stdout.decode().splitlines()[0],
        "fixtures": [],
    }
    with tempfile.TemporaryDirectory(prefix="lossless-av-", dir=artifacts) as temporary:
        working = Path(temporary).resolve().relative_to(root)
        for name, replacement in (() if args.multitrack_only else (("primary", False), ("replacement", True))):
            raw, pcm = create_inputs(working, name, replacement)
            target = output / (name + ".mkv")
            run([
                args.ffmpeg, "-nostdin", "-hide_banner", "-loglevel", "error", "-y",
                "-f", "rawvideo", "-pixel_format", "bgr0", "-video_size", "320x180",
                "-framerate", str(FPS), "-i", str(raw), "-i", str(pcm),
                "-map", "0:v:0", "-map", "1:a:0", "-c:v", "ffv1", "-level", "3",
                "-g", "1", "-pix_fmt", "bgr0", "-c:a", "flac", "-sample_fmt", "s16",
                "-fflags", "+bitexact", "-flags:v", "+bitexact", "-flags:a", "+bitexact",
                "-map_metadata", "-1", str(target),
            ])
            results["fixtures"].append(validate(args.ffmpeg, args.ffprobe, target, working, replacement))
        target = output / "multitrack.mkv"
        run([
            args.ffmpeg, "-nostdin", "-hide_banner", "-loglevel", "error", "-y",
            "-i", str(output / "primary.mkv"), "-i", str(output / "replacement.mkv"),
            "-map", "0:v:0", "-map", "0:a:0", "-map", "1:v:0", "-map", "1:a:0",
            "-c", "copy", "-map_metadata", "-1", "-fflags", "+bitexact",
            "-metadata:s:v:0", "title=Primary video", "-metadata:s:a:0", "title=Primary audio",
            "-metadata:s:v:1", "title=Replacement video", "-metadata:s:a:1", "title=Replacement audio",
            str(target),
        ])
        for ordinal in range(2):
            results["fixtures"].append(validate(
                args.ffmpeg, args.ffprobe, target, working, bool(ordinal), ordinal, True))
    report = artifacts / "validation.json"
    report.write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(results, indent=2))


if __name__ == "__main__":
    main()
