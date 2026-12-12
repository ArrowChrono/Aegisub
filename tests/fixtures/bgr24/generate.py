"""Generate a small untagged BGR24 AVI and its reference raster."""

import argparse
from pathlib import Path
import subprocess


WIDTH, HEIGHT = 17, 12
RGB_COLORS = ((13, 87, 221), (255, 191, 3), (178, 42, 0), (61, 207, 129))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output_dir", type=Path)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    args = parser.parse_args()
    args.output_dir.mkdir(parents=True, exist_ok=True)

    # The odd width gives AVI one padding byte per row. Each frame and
    # quadrant has a distinct pattern for checking upload and row order.
    reference = bytearray()
    for frame in range(2):
        for y in range(HEIGHT):
            for x in range(WIDTH):
                quadrant = (2 if y >= HEIGHT // 2 else 0) + (1 if x >= WIDTH // 2 else 0)
                red, green, blue = RGB_COLORS[quadrant if frame == 0 else 3 - quadrant]
                reference.extend((blue, green, red))

    raster = args.output_dir / "source.bgr"
    raster.write_bytes(reference)
    avi = args.output_dir / "pattern.avi"
    ffmpeg = [args.ffmpeg, "-nostdin", "-hide_banner", "-loglevel", "error"]
    subprocess.run(ffmpeg + [
        "-y", "-f", "rawvideo", "-pixel_format", "bgr24", "-video_size", f"{WIDTH}x{HEIGHT}",
        "-framerate", "24000/1001", "-i", str(raster), "-c:v", "rawvideo", "-pix_fmt", "bgr24",
        "-threads", "1", str(avi),
    ], check=True, timeout=20)
    decoded = subprocess.check_output(ffmpeg + [
        "-i", str(avi), "-f", "rawvideo", "-pix_fmt", "bgr24", "pipe:1",
    ], timeout=20)
    if decoded != reference:
        raise RuntimeError("The AVI did not decode to the reference BGR24 bytes")


if __name__ == "__main__":
    main()
