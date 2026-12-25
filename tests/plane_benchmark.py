"""Run the opt-in Windows plane baseline from the repository root. See tests/README.md."""

import argparse
import csv
import ctypes
import hashlib
import json
import os
from pathlib import Path
import platform
import subprocess

import cv2
import numpy as np


BUILD = Path('build-dir/RelWithDebInfo')
EXE = BUILD / 'plane-benchmark.exe'
SEED = 20261223
SIZES = (24, 120, 300)
MODELS = ('translation', 'similarity', 'affine', 'homography')
CASES = ('fast', 'exposure', 'occlusion', 'perspective')
REAL_ROIS = {'long-gop-sign': (398, 199), 'long-gop-window': (120, 8)}
LIMIT = 1.0
CORNERS = np.array([[-31.5, -23.5], [31.5, -23.5], [31.5, 23.5], [-31.5, 23.5]])


def project(matrix):
    points = np.column_stack((CORNERS, np.ones(4))) @ matrix.T
    if not np.isfinite(points).all() or np.any(points[:, 2] <= 0):
        raise ValueError('Invalid projection of a successful track')
    return points[:, :2] / points[:, 2:]


def synthetic(path, case, count):
    # All clips have an unmodified seed. Transform pixel centers, not pixel edges.
    width, height = 320, 180
    center = np.array([[1., 0., 159.5], [0., 1., 89.5], [0., 0., 1.]])
    seed = np.random.default_rng(SEED).integers(0, 256, (height, width), np.uint8)
    texture = cv2.GaussianBlur(seed, (5, 5), 0.8)
    truth = []
    frames = []
    for i in range(count):
        t = i - count // 2
        wave = np.sin(t * 0.105)
        matrix = np.eye(3)
        matrix[0, 2] = 12 * (4 - abs((t + 4) % 16 - 8)) if case == 'fast' else 25 * wave
        if case == 'perspective':
            matrix[1, 0] = 0.18 * wave
            matrix[2, :2] = (0.006 * wave, -0.003 * wave)
        truth.append(project(matrix))
        frame = cv2.warpPerspective(texture, center @ matrix @ np.linalg.inv(center), (width, height),
                                    borderMode=cv2.BORDER_REFLECT)
        if case == 'exposure':
            frame = np.clip((frame.astype(float) - 128) * (1 + 0.45 * wave) + 128 + 42 * wave, 0, 255).astype(np.uint8)
        if case == 'occlusion' and 6 <= abs(t) % 30 < 11:
            x = round(159.5 + matrix[0, 2])
            frame[66:114, x - 8:x + 8] = 220
        frames.append(frame)
    subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-f', 'rawvideo', '-pix_fmt', 'gray',
                    '-video_size', '320x180', '-framerate', '25', '-i', '-', '-c:v', 'ffv1', '-g', '1',
                    '-threads', '1', '-fflags', '+bitexact', str(path)], input=np.stack(frames).tobytes(), check=True, timeout=30)
    np.save(path.with_suffix('.npy'), truth)
    return truth


def run(directory, name, *args):
    path = directory / (name + '.csv')
    with path.open('xb') as output, path.with_suffix('.log').open('xb') as log:
        subprocess.run([EXE, *args], stdout=output, stderr=log, check=True, timeout=240)
    with path.open(newline='', encoding='utf-8') as data:
        rows = list(csv.DictReader(data))
    if not rows:
        raise ValueError(f'Empty benchmark output in {path}')
    return rows


def stats(values):
    values = np.asarray(values, dtype=float)
    if not np.isfinite(values).all():
        raise ValueError('Non-finite measurement')
    return dict(mean=float(values.mean()), median=float(np.median(values)), p95=float(np.percentile(values, 95)))


def timings(rows, fields):
    return {name: stats([r[name] for r in rows]) for name in fields}


def score(rows, truth, count):
    samples = {int(r['frame']): r for r in rows}
    seed = count // 2
    if len(samples) != len(rows) or not samples.keys() <= set(range(count)) or samples[seed]['status'] != '0':
        raise ValueError('Invalid trajectory or missing seed')
    ok = [i for i, r in samples.items() if i != seed and r['status'] == '0']
    result = dict(reported=len(ok), reads=int(rows[0]['reads']), steps=int(rows[0]['steps']),
                  stop=int(rows[0]['stop']), plan_status=int(rows[0]['plan_status']),
                  events=int(rows[0]['events']), outlines=int(rows[0]['outlines']))
    if truth is None:
        return result
    errors = []
    worst = []
    false_ok = []
    for i in ok:
        matrix = np.array([[float(samples[i][f'm{y}{x}']) for x in range(3)] for y in range(3)])
        delta = np.linalg.norm(project(matrix) - truth[i], axis=1)
        errors.extend(delta)
        worst.append(max(delta))
        if worst[-1] > LIMIT:
            false_ok.append(i)
    result.update(visible=count - 1, successful=len(ok) - len(false_ok), false_ok=false_ok,
                  missed=sorted(set(range(count)) - {seed} - set(ok)),
                  worst_corner_p95=float(np.percentile(worst, 95)) if worst else None,
                  corner_p95=float(np.percentile(errors, 95)) if errors else None)
    return result


def track(directory, real):
    for case in (*CASES, *REAL_ROIS):
        x, y = REAL_ROIS.get(case, (128, 66))
        for count in SIZES:
            path = real if case in REAL_ROIS else directory / f'{case}-{count}.mkv'
            truth = None if case in REAL_ROIS else synthetic(path, case, count)
            for model in MODELS:
                name = f'{case}-{count}-{model}'
                rows = run(directory, name, 'track', path, model, str(count), str(x), str(y))
                trials = [[r for r in rows if int(r['trial']) == i] for i in (1, 2, 3)]
                if sum(map(len, trials)) != len(rows) or not all(trials):
                    raise ValueError(f'Unexpected trial count in {name}')
                first = [trial[0] for trial in trials]
                result = timings(first, ('decode_crop_ms', 'registration_ms', 'analyze_ms', 'plan_and_projection_ms', 'total_ms'))
                result['peak_bytes'] = max(int(r['peak_bytes']) for r in first)
                result['trials'] = [score(t, truth, count) for t in trials]
                yield name, result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('name', help='New result directory under build-dir')
    parser.add_argument('--real', type=Path, default=Path('build-dir/plane-baseline/long-gop.mp4'))
    args = parser.parse_args()
    if Path(args.name).name != args.name or args.name in ('', '.', '..') or ':' in args.name:
        parser.error('Expected a single directory name')
    directory = Path('build-dir') / args.name
    directory.mkdir()
    cv2.setNumThreads(1)
    files = [EXE, BUILD / 'runtimes/lsmasnative.dll', BUILD / 'runtimes/ass.dll',
             Path(os.environ['WINDIR']) / 'Fonts/arial.ttf', args.real]
    api = ctypes.CDLL(str(files[1].resolve())).lsmas_get_api_version()
    metadata = dict(seed=SEED, limit_px=LIMIT, lsmas_api=f'{api >> 16}.{(api >> 8) & 255}.{api & 255}', opencv=cv2.__version__, numpy=np.__version__,
                    python=platform.python_version(), processor=platform.processor(), system=platform.platform(),
                    ffmpeg=subprocess.check_output(['ffmpeg', '-version'], text=True, timeout=5).splitlines()[0],
                    revision=subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True, timeout=5).strip(),
                    sha256={f.name: hashlib.sha256(f.read_bytes()).hexdigest() for f in files})
    (directory / 'environment.json').write_text(json.dumps(metadata, indent=2), encoding='utf-8')
    with (directory / 'summary.jsonl').open('x', encoding='utf-8') as report:
        def record(name, result):
            print(json.dumps(dict(case=name, **result), allow_nan=False), file=report, flush=True)

        static = run(directory, 'static', 'static')
        record('static', timings(static, ('solve_ms', 'mutation_ms')))
        plans = run(directory, 'plan', 'plan')
        for count in (100, 300):
            for mode in ('exact', 'compact'):
                rows = [r for r in plans if int(r['frames']) == count and r['mode'] == mode]
                for r in rows:
                    r['combined_ms'] = float(r['plan_ms']) + float(r['project_ms'])
                record(f'plan-{count}-{mode}', timings(rows, ('plan_ms', 'project_ms', 'combined_ms', 'plan_measures', 'project_measures', 'events')))
        record('output', dict(measurements=run(directory, 'output', 'output', directory)))
        for name, result in track(directory, args.real):
            record(name, result)
    print(directory)


if __name__ == '__main__':
    main()
