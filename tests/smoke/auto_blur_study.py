"""Run after perspective_libass_render.auto_blur_layers with AEGISUB_BLUR_STUDY set."""
import argparse
import json
import tempfile
from pathlib import Path
import subprocess


def profile(pixels):
    if len(pixels) != 640 * 360 * 4:
        raise ValueError('expected 640x360 BGRA')
    row = pixels[180 * 640 * 4:181 * 640 * 4]
    # White fill and neutral outline on black. All color channels are equal.
    alpha = row[3::4]
    light = row[0::4]

    def width(values, start, end, low, high):
        def crossing(level):
            for x in range(start, end):
                a, b = values[x:x+2]
                if a < level <= b:
                    return x + (level-a)/(b-a)
            raise ValueError(f'no edge at {level} in {start}..{end}')
        return crossing(high) - crossing(low)

    outer = width(alpha, 140, 193, 25.5, 229.5)
    inner = width(light, 187, 230, 83.1, 235.9)
    return outer, inner, sum(alpha), sum(light)


def inspect_frame(args, path, ms, reverse):
    with tempfile.TemporaryDirectory(dir=args.folder) as temp:
        capture = Path(temp) / 'frame'
        result = subprocess.run([
            args.inspect, 'frame', path.with_suffix('.ass'), '--dll', args.dll.resolve(),
            '--output', '640x360', '--storage', '640x360', '--time-ms', str(ms),
            '--include', 'source,effective,coverage', '--save', 'a8,bgra',
            '--out-dir', capture, '--json'], check=True, timeout=30, capture_output=True)
        report = json.loads(result.stdout)
        frame, = report['frames']
        context = report['context']
        if any(context[key] != [640, 360] for key in ('output', 'storage', 'layout_res')):
            raise ValueError(context)
        if frame['active_ids'] != ([1, 0] if reverse else [0, 1]):
            raise ValueError('unexpected paint order')
        path.with_suffix('.inspect.json').write_bytes(result.stdout)
        expected = {0: 4, 150: 2.5, 300: 1, 900: 1, 1350: 2.5, 1500: 4}[ms]
        masks = {}
        for detail in frame['details']:
            event = detail['id']
            run, = detail['lines'][0]['runs']
            style = run['effective']
            if (style['blur'] != expected or style['shadow'] != [0, 0]
                    or style['outline'] != ([0, 0] if event else [24, 24])
                    or style['colors']['primary']['paint_opacity'] != (255 if event else 0)):
                raise ValueError((ms, event, style))
            alpha = detail['source_alpha']
            x, y, w, h = alpha['bounds_px']
            mask = (capture / alpha['a8_file']).read_bytes()
            if len(mask) != w*h or len(mask)-mask.count(0) != alpha['count_ge']:
                raise ValueError('inconsistent source alpha')
            masks[event] = (alpha['bounds_px'], mask)
        if set(masks) != {0, 1}:
            raise ValueError('missing layer')
        return (capture / frame['bgra_file']).read_bytes(), masks


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path)
    parser.add_argument('inspect', type=Path)
    parser.add_argument('dll', type=Path)
    parser.add_argument('--render-frames', type=Path)
    args = parser.parse_args()
    print('640x360 LayoutRes 640x360, widths in storage pixels (10-90%)')
    for renderer in ('Kasane', 'libass'):
        def render(name, ms):
            path = args.folder / f'{name}{ms}'
            if renderer == 'libass':
                return path.with_suffix('.bgra').read_bytes(), None
            pixels, masks = inspect_frame(args, path, ms, name == 'reverse')
            if args.render_frames:
                with tempfile.TemporaryDirectory(dir=args.folder) as output:
                    subprocess.run([args.render_frames, path.with_suffix('.ass'), '--width', '640',
                                    '--height', '360', '--time-ms', str(ms), '--out-dir', output],
                                   check=True, timeout=30, stdout=subprocess.DEVNULL)
                    if (Path(output) / f'frame_{ms}ms.bgra').read_bytes() != pixels:
                        raise ValueError('render_frames disagrees with kasane-inspect')
            return pixels, masks

        widths = {}
        for ms in (0, 150, 300, 900, 1350, 1500):
            actual, masks = render('animated', ms)
            reference, control = render('static', ms)
            reverse, _ = render('reverse', ms)
            if actual != reference or masks != control or actual == reverse:
                raise ValueError(f'{renderer} at {ms} ms failed static or order control')
            outer, inner, alpha, light = profile(actual)
            widths[ms] = outer, inner
            print(f'{renderer} {ms:4} ms outer={outer:.3f} inner={inner:.3f} '
                  f'row alpha={alpha} luminance={light}')
        for index in range(2):
            if not widths[0][index] > widths[150][index] > widths[300][index]:
                raise ValueError(f'{renderer} non-monotone edge width')


if __name__ == '__main__':
    main()
