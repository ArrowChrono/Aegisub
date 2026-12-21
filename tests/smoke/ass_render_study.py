"""Check and summarize the optional core smoke provider measurements."""

import argparse
from collections import defaultdict
import csv
import math
from pathlib import Path
from statistics import median


SAMPLES = {"marker", "moving", "static", "sign", "layout", "dialogue"}
TIMES = range(0, 1601, 40)


def summarize(path, reference):
    groups = defaultdict(list)
    with path.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            groups[row["provider"], row["sample"]].append(row)
    providers = {provider for provider, _ in groups}
    if (len(providers) != 2 or "libass" not in providers
            or not any(p.startswith("CSRI/") for p in providers)
            or set(groups) != {(p, s) for p in providers for s in SAMPLES}):
        raise ValueError(f"Incomplete provider or sample set in {path}")

    if reference and groups.keys() != reference.keys():
        raise ValueError(f"Provider or sample set differs from the first report in {path}")

    print(path)
    print("provider sample load_us first_us warm_p50_us warm_p95_us dx_px holds max_error_px")
    expected = [(n, ms) for n in range(4) for ms in TIMES]
    for (provider, sample), rows in groups.items():
        if [(int(r["pass"]), int(r["ms"])) for r in rows] != expected:
            raise ValueError(f"Missing or unordered frames for {provider} {sample}")
        load = float(rows[0]["load_us"])
        draw = [float(r["draw_us"]) for r in rows]
        centers = [float(r["x"]) for r in rows]
        if any(not math.isfinite(t) or t < 0 for t in [load, *draw]) or any(
                float(r["load_us"]) != load or int(r["mass"]) <= 0 or not 0 <= x < 640
                for r, x in zip(rows, centers)):
            raise ValueError(f"Invalid measurement for {provider} {sample}")
        # The ordered time grid is fixed above. Compare every pass against
        # the first pass of the first process, independent of timing noise.
        frames = [(int(r["mass"]), cx) for r, cx in zip(rows, centers)]
        baseline = reference.setdefault((provider, sample), frames[:len(TIMES)])
        for i, frame in enumerate(frames):
            if frame != baseline[i % len(TIMES)]:
                run, ms = expected[i]
                raise ValueError(f"Mass or centroid mismatch in {path} for {provider} {sample} pass {run} at {ms} ms")
        x = centers[:len(TIMES)]
        if sample in {"static", "layout", "dialogue"} and len(set(x)) != 1:
            raise ValueError(f"Static centroid drift for {provider} {sample}")
        warm = sorted(draw[len(TIMES):])
        p95 = warm[math.ceil(0.95 * len(warm)) - 1]
        holds = sum(a == b for a, b in zip(x, x[1:]))
        # A projected glyph centroid need not track its unprojected anchor.
        error = "-"
        if sample in {"marker", "moving"}:
            error = round(max(abs(cx - x[0] - ms / 400) for cx, ms in zip(x, TIMES)), 4)
        print(provider, sample, load, draw[0], median(warm), p95, round(x[-1] - x[0], 4), holds, error)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reports", nargs="+", type=Path)
    reference = {}
    for report in parser.parse_args().reports:
        summarize(report, reference)
