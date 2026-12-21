"""Verify the saved 6G evidence from the repository root. See docs/ass-language-acceptance.md."""

import collections
import csv
import json
from pathlib import Path
import re
import shutil
from tempfile import TemporaryDirectory

if not __debug__:
    raise SystemExit('Evidence checks require Python assertions. Remove -O or PYTHONOPTIMIZE.')

BASE = Path('build-dir')
MACRO = BASE / 'artifacts/6g-macro1'


def script_rows(path):
    return [line for line in Path(path).read_text(encoding='utf-8-sig').splitlines()
            if line.startswith(('PlayRes', 'ScaledBorderAndShadow:', 'Style:', 'Dialogue:'))]


def dialogue_rows(path):
    return [line for line in Path(path).read_text(encoding='utf-8-sig').splitlines()
            if line.startswith('Dialogue:')]


def check_input(source, macro):
    # The renderer read the original path even when checking a copied document.
    reads = [line.strip() for line in source.splitlines() if line.strip().startswith('read(reloaded,')]
    assert reads == [f'read(reloaded, "{macro.as_posix()}/reset.ass");'], 'macro input path'


def check_macro(macro):
    data = json.loads((macro / 'result.json').read_text(encoding='utf-8'))
    assert data['success'] and not data['failure']
    assert len(data['cases']) == 35 and data['passed_checks'] == 245, (len(data['cases']), data['passed_checks'])
    checks = {c['id']: c['passed'] for case in data['cases'] if case['id'] == 'language_reset_edit'
              for c in case['checks']}
    assert set(checks) == {'reset_macro_completed', 'reset_saved_and_reopened', 'reset_one_undo'} and all(checks.values())
    results = [c['passed'] for case in data['cases'] for c in case['checks']]
    assert len(results) == 245 and all(results)
    macro_rows = script_rows(macro / 'reset.ass')
    assert len(macro_rows) == 9, len(macro_rows)
    assert dialogue_rows(macro / 'reset.ass') == [
        r'Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,{\rAlt\bord9\bord}A{\bord8}B{\bord}C',
        r'Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,,ABC',
        r'Dialogue: 0,0:00:02.00,0:00:03.00,Default,,0,0,0,,{\rAlt2}XYZ'], 'macro dialogue'
    return macro_rows


# Frozen 6G controls, independent of the files produced by the renderer harness.
EXPECTED_FORMS = set("""
    blur bord alpha xbord ybord 1a 2a 3a 4a c 1c 2c 3c 4c
    r fs fn fe b i u s be blend rnd rndx rndy rndz rnds
    xblur yblur fshp fsvp frs z ortho fsp fscx fscy fsc frx fry
    frz fr fax fay shad xshad yshad k K kf ko kt p pbo q an a
    t/1 t/2 t/3 t/4 move/4 move/6 fad/2 fad/7 fade/2 fade/7
    clip/1 clip/2 clip/4 iclip/1 iclip/2 iclip/4 pos/2 pos/3 org/2 org/4 org/6
    moves3/6 moves3/8 moves4/8 moves4/10 mover/8 mover/10 movevc/2 movevc/4 movevc/6
    jitter/4 jitter/5 jitter/6 distort/6 lua/*
    1img/1 1img/3 2img/1 2img/3 3img/1 3img/3 4img/1 4img/3
    1vc/4 2vc/4 3vc/4 4vc/4 1va/4 2va/4 3va/4 4va/4
""".split())

# 25 fps, alternating 33/50 ms frames and the event boundaries on both sides.
FRAME_TIMES = (set(range(0, 3000, 40)) | set(range(0, 3000, 83)) | set(range(33, 3000, 83))
               | {0, 1, 500, 999, 1000, 1001, 1500, 1999, 2000, 2001, 2500, 2999, 3000, 3001})
FRAME_GRID = {(ms, background) for ms in FRAME_TIMES for background in (0, 255)}

FORM_COUNTS = {
    'libass': {'exact': 63, 'compatible': 13, 'ignored': 25, 'invalid': 9},
    'pf': {'exact': 63, 'compatible': 13, 'ignored': 25, 'invalid': 9},
    'mod': {'exact': 103, 'compatible': 6, 'unsupported': 1},
}
IMPACT_COUNTS = {
    'libass': {'known': 101, 'invalid': 9},
    'pf': {'known': 101, 'invalid': 9},
    'mod': {'known': 108, 'unsupported': 2},
}


def check_forms(root, kind):
    with (root / 'forms.tsv').open(encoding='utf-8', newline='') as stream:
        rows = list(csv.DictReader(stream, delimiter='\t'))
    assert len(rows) == len(EXPECTED_FORMS) == 110 and {r['form'] for r in rows} == EXPECTED_FORMS, 'form set'
    assert collections.Counter(r['binding'] for r in rows) == FORM_COUNTS[kind], 'form binding'
    assert collections.Counter(r['impact'] for r in rows) == IMPACT_COUNTS[kind], root
    mod = kind == 'mod'
    for r in rows:
        t = r['input'].encode()
        b, n = int(r['start']), int(r['length'])
        name = r['form'].split('/')[0]
        src = t[b:b + n].decode()
        assert src.startswith('\\' + name), (r['form'], src, t)
        assert None not in r and b + n <= len(t)
        if r['binding'] in ('exact', 'compatible'):
            assert r['ranges'], (name, src)
        if name in ('fsp', 'be', 'fe', 'frx', 'fry', 'fax', 'fay', 'fshp', 'fsvp', 'frs'):
            assert b == t.rfind(('\\' + name).encode()), (name, src)
        if r['form'] == 'pos/3':
            assert 'pos(320,100)' in r['input']
        if r['form'] in ('movevc/4', 'movevc/6'):
            assert r['bound'] == ('movevc' if mod else 'move')
            assert (':4294967296:' if mod else ':536870912:') in r['ranges'] and ':point:' in r['ranges'], r
        if r['form'] == 't/2':
            assert r['ms'] == '1000'
        if r['form'] == '2c':
            assert r['input'].startswith('{\\k100}')
    if kind == 'mod':
        unknown = {r['form']: r['impact'] for r in rows if r['impact'] != 'known'}
        assert unknown == {'lua/*': 'unsupported', 'pos/3': 'unsupported'}, unknown
        assert ':unsupported_renderer_script;' in next(r for r in rows if r['form'] == 'lua/*')['ranges']
        assert ':mod_position_projection;' in next(r for r in rows if r['form'] == 'pos/3')['ranges']


def check_frames(root, kind):
    with (root / 'frames.csv').open(encoding='utf-8', newline='') as stream:
        rows = list(csv.DictReader(stream))
    assert len(rows) == len(FRAME_GRID) == 314, root
    assert {(int(r['ms']), int(r['background'])) for r in rows} == FRAME_GRID, 'frame grid'
    names = {'libass': {'libass'}, 'pf': {'CSRI/pf-xy-vsfilter_textsub'}, 'mod': {'CSRI/vsfiltermod_textsub'}}
    assert set(r['provider'] for r in rows) == names[kind], (root, set(r['provider'] for r in rows))
    for r in rows:
        ms = int(r['ms'])
        rejected = int(r['negative_bytes'])
        changed = int(r['changed_bytes'])
        assert (rejected != 0) == (ms < 3000), (root, r)
        assert (changed != 0) == (1000 <= ms < 2000), 'frame window'


def dialogue_fields(path):
    return [row.split(',', 9) for row in dialogue_rows(path)]


def saved_lines(root, name):
    return [line.split(',', 9)[-1] for line in dialogue_rows(root / (name + '.ass'))]


def check_saved(root):
    assert len(list(root.glob('*.ass'))) == 48, root
    cases = Path('tests/support/ass_language_cases.h').read_text(encoding='utf-8').split('PropertyCase Properties[] = {', 1)[1].split('};', 1)[0]
    values = dict(re.findall(r'\.name = "([a-z0-9]+)", \.value = "([^"]+)"', cases))
    assert len(values) == 22
    extras = {
        'local-blur': r'A{\blur3}B{\blur0}C',
        'border-source': r'{\bord3\xbord5}ABC',
        'border-both': r'{\bord3\xbord3}ABC',
        'border-x': r'{\bord2\xbord3}ABC',
        'keep-position': r'A{\an7\pos(80,80)}B{\an3}C',
        'adopt-position': r'A{\an7\pos(500,300)}B{\an3}C',
        'blur-window': r'{\blur0\t(200,1000,2,\blur8)}ABC',
    }
    for name, expected in extras.items():
        assert saved_lines(root, name) == [expected], name
    files = list(root.glob('property-*.ass'))
    assert len(files) == 22, (root, len(files))
    for file in files:
        name = file.stem.removeprefix('property-')
        assert saved_lines(root, file.stem) == ['{\\' + name + values[name] + '}ABC'], (file, saved_lines(root, file.stem))
    for tag, value in [('blur', '3'), ('bord', '5'), ('alpha', '&H80&')]:
        for operation in ('prepend', 'replace', 'remove'):
            path = root / ('source-' + tag + '-' + operation + '.ass')
            expected = '{}ABC' if operation == 'remove' else '{\\' + tag + value + '}ABC'
            rows = dialogue_fields(path)
            assert len(rows) == 1 and rows[0][9] == expected and rows[0][1:3] == ['0:00:00.00', '0:00:02.00'], (path, rows)
    for mode in ('compact', 'exact'):
        rows = dialogue_fields(root / (mode + '-motion.ass'))
        assert len(rows) == (1 if mode == 'compact' else 8)
        assert rows[0][1] == '0:00:00.00' and rows[-1][2] == '0:00:00.75'
        for j, row in enumerate(rows):
            if j:
                assert row[1] == rows[j - 1][2]
            assert row[-1].endswith('}m 0 0 l 80 0 80 40 0 40'), row[-1]
            if mode == 'compact':
                assert r'\move(80,80,129,178,0,700)' in row[-1]
            else:
                assert tuple(map(float, re.search(r'\\pos\(([^,]+),([^)]+)\)', row[-1]).groups())) == (80 + j * 7, 80 + j * 14)
                assert float(row[1].split(':')[-1]) <= j / 10 < float(row[2].split(':')[-1])
    compact = r'{\bord3\blur0.5\c&H12ABEF&}ABC'
    presets = {
        'editable': r'{\bord3\xbord3\blur0.5\c&H12ABEF&}ABC',
        'preserve': r'{\bord8\bord3\xbord3\blur0.5\c&H12ABEF&}ABC',
        'compact': compact,
        'rounded': r'{\bord3\blur1\c&H12ABEF&}ABC',
        'consolidate': compact,
    }
    for name, expected in presets.items():
        rows = dialogue_fields(root / (name + '.ass'))
        assert rows[-1][9] == 'XYZ' and rows[-1][1:3] == ['0:00:02.00', '0:00:03.00']
        assert rows[0][1] == '0:00:00.00' and rows[-2][2] == '0:00:02.00'
        if name == 'consolidate':
            assert len(rows) == 2
        else:
            assert len(rows) == 3 and rows[0][2] == rows[1][1] == '0:00:01.00'
        assert all(row[9] == expected for row in rows[:-1]), name
    rows = dialogue_fields(root / 'shared-font.ass')
    assert [r[-1] for r in rows] == ['ABC', r'{\rDefault}ABC', 'ABC']
    assert [r[3] for r in rows] == ['Default', 'Alt', 'Alt']
    assert [r[1:3] for r in rows] == [
        [f'0:00:0{i}.00', f'0:00:0{i+1}.00'] for i in range(3)]
    styles = (root / 'shared-font.ass').read_text(encoding='utf-8-sig').splitlines()
    assert [line.split(',')[:2] for line in styles if line.startswith('Style:')] == [
        ['Style: Default', 'Arial'], ['Style: Alt', 'Times New Roman']]
    assert saved_lines(root, 'candidate') == [
        r'{\rAlt\bord9\bord}ABC', r'A{\bord8}B{\xbord2\ybord2}C', r'{\rAlt2}XYZ'], (root, saved_lines(root, 'candidate'))
    assert saved_lines(root, 'reset') == [
        r'{\rAlt\bord9\bord}A{\bord8}B{\bord}C', 'ABC', r'{\rAlt2}XYZ'], 'reset dialogue'


def verify():
    source = (BASE / '6g-frames.cpp').read_text(encoding='utf-8')
    check_input(source, MACRO)
    macro_rows = check_macro(MACRO)
    for build, csri in [('RelWithDebInfo', 'pf'), ('6b-mod', 'mod')]:
        for provider, kind in [('libass', 'libass'), ('csri', csri)]:
            first = BASE / f'6g-restore-{build}-1' / provider
            for run in range(1, 5):
                root = BASE / f'6g-restore-{build}-{run}' / provider
                check_forms(root, kind)
                check_frames(root, kind)
                check_saved(root)
                assert script_rows(root / 'reset.ass') == macro_rows, root
                for name in ('forms.tsv', 'frames.csv'):
                    assert (root / name).read_bytes() == (first / name).read_bytes(), root / name
    print('35 macro cases / 245 checks. 16 roots with 110 forms, 314 frame rows and 48 documents each.')
    return source


def expect_failure(reason, check, *args):
    try:
        check(*args)
    except AssertionError as error:
        if error.args != (reason,):
            raise
        print('Rejected', reason)
        return
    raise AssertionError(f'Accepted negative control for {reason}')


def self_test(source):
    with TemporaryDirectory(dir=BASE) as temp:
        root = Path(temp) / 'libass'
        shutil.copytree(BASE / '6g-restore-RelWithDebInfo-1/libass', root)
        check_forms(root, 'libass')
        check_frames(root, 'libass')
        check_saved(root)
        # Derive the nonzero count from the sample, since raster counts vary by machine.
        sample = next(line for line in (root / 'frames.csv').read_bytes().splitlines()
                      if line.startswith(b'libass,1000,0,'))
        cases = [
            ('rounded.ass', rb'\blur1', rb'\blur10', 'rounded', check_saved, ()),
            ('preserve.ass', rb'\bord8', rb'\bord80', 'preserve', check_saved, ()),
            ('editable.ass', rb'\xbord3', rb'\xbord30', 'editable', check_saved, ()),
            ('keep-position.ass', rb'\pos(80,80)', rb'\pos(81,80)', 'keep-position', check_saved, ()),
            ('forms.tsv', b'\texact\t', b'\tignored\t', 'form binding', check_forms, ('libass',)),
            ('forms.tsv', b'2c\t500\t', b'2c/fake\t500\t', 'form set', check_forms, ('libass',)),
            ('frames.csv', sample, sample.rsplit(b',', 1)[0] + b',0', 'frame window', check_frames, ('libass',)),
            ('reset.ass', rb'\bord8}B', rb'\bord9}B', 'reset dialogue', check_saved, ()),
        ]
        for name, before, after, reason, check, args in cases:
            path = root / name
            original = path.read_bytes()
            assert before in original and before != after, name
            path.write_bytes(original.replace(before, after, 1))
            expect_failure(reason, check, root, *args)
            path.write_bytes(original)

        # Move both backgrounds together so the timestamp count stays unchanged.
        frames = root / 'frames.csv'
        original = frames.read_bytes()
        assert original.count(b'libass,999,') == 2 and b'libass,998,' not in original
        frames.write_bytes(original.replace(b'libass,999,', b'libass,998,'))
        expect_failure('frame grid', check_frames, root, 'libass')

        copy = Path(temp) / 'macro'
        copy.mkdir()
        for name in ('result.json', 'reset.ass'):
            shutil.copyfile(MACRO / name, copy / name)
        assert check_macro(copy) == check_macro(MACRO)
        print('Accepted unchanged macro copy')
        expect_failure('macro input path', check_input, source, copy)
        path = copy / 'reset.ass'
        original = path.read_bytes()
        assert original.count(rb'\bord8}B') == 1
        path.write_bytes(original.replace(rb'\bord8}B', rb'\bord9}B'))
        expect_failure('macro dialogue', check_macro, copy)


if __name__ == '__main__':
    self_test(verify())