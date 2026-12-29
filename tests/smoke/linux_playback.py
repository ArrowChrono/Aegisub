"""Check the Linux executable in a clean image with no system subtitle renderer."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def probe(app, clip, home, with_libass):
    home.mkdir()
    run = subprocess.run(
        [app, "headless", "probe", "playback", "--probe-video", clip,
         "--probe-video-provider", "YUV4MPEG", "--probe-skip-audio",
         "--probe-duration-ms", "650", "--probe-trace-dir", home / "trace"],
        cwd=home, env=dict(os.environ, HOME=str(home)),
        capture_output=True, text=True, timeout=20)
    fields = dict(line.split("=", 1) for line in run.stdout.splitlines() if "=" in line)
    if (run.returncode or fields.get("result") != "PASS"
            or fields.get("actual.video_provider") != "YUV4MPEG"
            or int(fields.get("summary.frame.delivered.total", 0)) <= 0):
        raise SystemExit(f"Playback exited {run.returncode}\n{run.stdout}\n{run.stderr}")

    messages = [json.loads(line)["message"]
                for log in (home / ".aegisub/log").glob("*.ndjson")
                for line in log.read_text(encoding="utf-8").splitlines()]
    activated = any(m.startswith("Activated subtitles provider: libass") for m in messages)
    warned = "[warning]" in run.stderr and "libass" in run.stderr
    if warned and ("runtimes" not in run.stderr or "Tried:" in run.stderr):
        raise SystemExit(f"Expected a concise runtime hint, got {run.stderr}")
    if activated != with_libass or warned == with_libass:
        raise SystemExit(f"Expected libass={with_libass}, got activated={activated}, "
                         f"warned={warned}\n{run.stderr}")
    print(f"libass={activated}, warned={warned}, frames={fields['summary.frame.delivered.total']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("aegisub", type=Path)
    parser.add_argument("libass", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        app = root / "aegisub"
        shutil.copy(args.aegisub, app)
        clip = root / "clip.y4m"
        frame = b"FRAME\n" + bytes([128]) * (64 * 48 * 3 // 2)
        clip.write_bytes(b"YUV4MPEG2 W64 H48 F24:1 Ip C420jpeg\n" + frame * 72)
        probe(app, clip, root / "missing", False)
        (root / "runtimes").mkdir()
        shutil.copy(args.libass, root / "runtimes/libass.so")
        probe(app, clip, root / "available", True)


if __name__ == "__main__":
    main()
