"""Synthetic Windows monotonic timestamps for the grid/editor probe. No GUI required."""

from importlib.util import module_from_spec, spec_from_file_location
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest


spec = spec_from_file_location('grid_probe', Path(__file__).parents[2] / 'tools/summarize-grid-probe.py')
probe = module_from_spec(spec)
spec.loader.exec_module(probe)
MS = 1_000_000


def phase(name, end, duration=1, **details):
    return dict(name='video_ui_duration', t_monotonic_ns=int(end * MS),
                payload=dict(phase=name, duration_ms=duration, **details))


def grid(end, duration=1):
    return dict(name=probe.HOST, t_monotonic_ns=end * MS, frame=dict(backend='wx', host_ms=duration))


def paint(start, end, request=None, source='change', version=7, updates=1, first_request=None):
    message = (f'update_id={version} source={source} updates={updates} start_ns={start * MS} end_ns={end * MS} '
               f'paint_ms={end - start} text_bytes=33 technology=default')
    if request is not None:
        message += f' requested_ns={request * MS}'
    if first_request is not None:
        message += f' first_requested_ns={first_request * MS}'
    return dict(name=probe.STC, t_monotonic_ns=end * MS + 1000, payload=dict(message=message))


def pair(*events, action='char', inputs=1):
    step = dict(start_ns=10 * MS, end_ns=40 * MS, action=action, inputs=inputs, y_before=1, y_after=1)
    return probe.pair(step, sorted(events, key=lambda e: e['t_monotonic_ns']), [], 'wx')


class DragFrames(unittest.TestCase):
    def test_preview_cannot_commit_before_release_even_if_a_frame_arrives(self):
        step = dict(start_ns=10 * MS, end_ns=30 * MS, action='drag-preview', expected_drag='preview:6')
        preview = phase('grid_select.mouse.preview', 12, detail_a=6)
        commit = phase('grid_select.mouse.commit', 14, detail_a=6)
        for events, expected in [([preview], True), ([preview, commit], False), ([commit], False), ([], False)]:
            with self.subTest(events=events):
                result = probe.pair(step, [*events, grid(19)], [], 'wx')
                self.assertEqual(expected, result['drag_match'])


class MetadataFrames(unittest.TestCase):
    def test_matches_completed_commit_and_reports_column_work(self):
        width = dict(name='subtitle/grid/widths', t_monotonic_ns=13 * MS,
                     payload=dict(message='path=rescan reason=maximum projected=101 measures=3 scans=actor:100,style:0 widths=actor:51,style:48'))
        sample = pair(grid(12), width, phase('subtitle_grid.column_widths', 14, 2),
                      phase('subs_edit_box.metadata.commit', 16, 5), grid(19), action='metadata')
        self.assertEqual(1, sample['grid_frames'])
        self.assertEqual('metadata/rescan', sample['group'])
        self.assertEqual(5, sample['metrics']['commit_ms'])
        self.assertEqual(2, sample['metrics']['width_ms'])
        self.assertEqual(9, sample['metrics']['input_to_grid_ms'])
        self.assertEqual(101, sample['metrics']['width_projected'])
        self.assertEqual(3, sample['metrics']['width_measures'])
        self.assertEqual({'actor': 100, 'style': 0}, sample['width_scans'])
        self.assertEqual({'actor': 51, 'style': 48}, sample['widths'])
        self.assertEqual('maximum', sample['width_reason'])

    def test_compares_actual_visible_columns_and_final_forced_layout(self):
        def record(width, visible='10'):
            return dict(name='subtitle/grid/widths', t_monotonic_ns=12 * MS,
                        payload=dict(message=f'path=full reason=rebuild projected=2 measures=1 fold=0 '
                                             f'scans=actor:2,style:0 widths=actor:{width},style:0 visible={visible}'))

        step = dict(start_ns=10 * MS, end_ns=30 * MS, action='metadata', surface={})
        events = [record(50), phase('subs_edit_box.metadata.commit', 15, 4), grid(19)]
        result = probe.pair(step, events, [record(52), record(50), grid(40)], 'wx')
        self.assertEqual(['actor'], result['visible_columns'])
        self.assertTrue(result['reference_widths_match'])
        for ref in [[], [record(51)], [record(50, '11')]]:
            with self.subTest(ref=ref):
                result = probe.pair(step, events, [*ref, grid(40)], 'wx')
                self.assertFalse(result['reference_widths_match'])

    def test_unknown_width_work_is_not_a_zero_cost_local_edit(self):
        sample = pair(phase('subs_edit_box.metadata.commit', 16, 5), action='metadata')
        self.assertEqual('metadata/unknown', sample['group'])
        self.assertNotIn('width_projected', sample['metrics'])
        self.assertNotIn('input_to_grid_ms', sample['metrics'])


class GridFrames(unittest.TestCase):
    def write_trace(self, events):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        directory = Path(tmp.name)
        session = directory / 'profile/user/perf-sessions/run'
        session.mkdir(parents=True)
        (session / 'trace.ndjson').write_text('\n'.join(map(json.dumps, events)), encoding='utf-8')
        return directory

    def read_frames(self, messages):
        events = [dict(name=name, t_monotonic_ns=i * MS, payload=dict(message=message))
                  for i, (name, message) in enumerate(messages, 10)]
        return [e for e in probe.read_trace(self.write_trace(events)) if e['name'] == probe.HOST]

    def write_scenario(self, directory, step, **options):
        result = dict(status='passed', steps=1, backend_requested='wx', checkout='test', executable='probe',
                      executable_version='1', executable_sha256='test', trace_categories='log', dpi=96, window={},
                      grid={}, text_case='Short', fixture_sha256='test',
                      row_count=3, interval_ms=20)
        result.update(options)
        (directory / 'result.json').write_text(json.dumps(result), encoding='utf-8')
        (directory / 'steps.json').write_text(json.dumps([step]), encoding='utf-8')

    def test_metadata_samples_require_a_passed_run_and_one_commit_per_key(self):
        for case, status, inputs, commits, error in [
            ('valid', 'passed', 1, 1, None),
            ('failed field', 'failed', 1, 1, 'actor unchanged'),
            ('extra input', 'passed', 2, 1, '2 inputs'),
            ('missing commit', 'passed', 1, 0, '0 commits'),
            ('duplicate commit', 'passed', 1, 2, '2 commits'),
        ]:
            with self.subTest(case=case):
                width = dict(name='subtitle/grid/widths', t_monotonic_ns=12 * MS,
                             payload=dict(message='path=local reason=none projected=1 measures=2 '
                                                  'scans=actor:1 widths=actor:50 visible=1'))
                host = dict(name=probe.HOST, t_monotonic_ns=18 * MS, payload=dict(message='backend=wx total_ms=1'))
                spans = [phase('subs_edit_box.metadata.commit', 14 + i) for i in range(commits)]
                directory = self.write_trace([width, *spans, host])
                step = dict(step=0, action='metadata', start_ns=10 * MS, end_ns=20 * MS, inputs=inputs)
                self.write_scenario(directory, step, scenario='Metadata', status=status, grid={'columns': ['actor']},
                                    error='actor unchanged' if status == 'failed' else None)
                if error:
                    with self.assertRaisesRegex(ValueError, error):
                        probe.summarize(directory, include_samples=True)
                else:
                    run = probe.summarize(directory, include_samples=True)
                    self.assertEqual([], run['validation_errors'])
                    self.assertEqual(1, run['samples'][0]['metrics']['commit_ms'])
                    self.assertNotIn('dictionary_requested', run['environment'])
                    self.assertNotIn('spell_ready', run['environment'])
                    self.assertNotIn('dictionary_log', run['environment'])

    def test_completion_owns_input_and_full_repaint_windows(self):
        def host(backend, start, end, logged):
            message = f'backend={backend} start_ns={start * MS} end_ns={end * MS} total_ms={end - start}'
            return dict(name=probe.HOST, t_monotonic_ns=logged * MS, payload=dict(message=message))

        directory = self.write_trace([
            host('wx', 6, 8, 11),       # Pre-input, logged after warm-up and dispatch.
            host('skia', 9, 10, 12),    # Already painting at dispatch.
            host('wx', 10, 16, 22),     # Input paint logged during the reference window.
            host('skia', 18, 20, 24),   # Ends on the exclusive boundary, crosses reference start.
            host('wx', 21, 28, 32),     # Reference paint logged after its window.
            host('skia', 29, 30, 34)])
        surface = dict(label='full', full_start_ns=20 * MS, full_end_ns=30 * MS, different_pixels=0)
        step = dict(step=1, action='full', start_ns=10 * MS, end_ns=20 * MS, surface=surface)
        self.write_scenario(directory, step, scenario='Bands', warmup_start_ns=9 * MS, row_count=1)
        run = probe.summarize(directory, include_samples=True)
        self.assertEqual([], run['validation_errors'])
        self.assertEqual([(8 * MS, False)], [(f['complete_ns'], f['warmup']) for f in run['pre_input_frames']])
        sample, = run['samples']
        self.assertEqual([16 * MS], [f['complete_ns'] for f in sample['frames']])
        self.assertEqual(6, sample['metrics']['input_to_grid_ms'])
        self.assertEqual([7], [f['host_ms'] for f in sample['reference']])
        self.assertTrue(sample['reference_backend_match'])

    def test_exact_host_times_control_sync_and_editor_wait(self):
        attempts = self.read_frames([
            (probe.HOST, 'backend=wx start_ns=7000000 end_ns=8000000 total_ms=1'),
            (probe.HOST, 'backend=wx start_ns=8250000 end_ns=9250000 total_ms=1')])
        step = dict(start_ns=5 * MS, end_ns=20 * MS, action='char')
        events = [phase('subs_edit_box.change', 8, 2), *attempts, paint(10, 11, 7)]
        sample = probe.pair(step, events, [], 'wx')
        self.assertEqual(1, sample['grid_frames'])
        self.assertEqual('editor', sample['last_control'])
        metrics = sample['metrics']
        self.assertEqual((4.25, 6), (metrics['input_to_grid_ms'], metrics['input_to_both_ms']))
        self.assertEqual((1, 1), (metrics['wait_grid_ms'], metrics['wait_other_ms']))
        self.assertEqual((0.25, 0.75), (metrics['wait_before_grid_ms'], metrics['wait_after_grid_ms']))

    def test_deferred_paint_at_sync_cutoff_uses_unrounded_wait_time(self):
        deferred, = self.read_frames([
            (probe.HOST, 'backend=deferred start_ns=7000000 end_ns=8456789 total_ms=1.45679')])
        step = dict(start_ns=5 * MS, end_ns=20 * MS, action='char')
        events = [phase('subs_edit_box.change', 7), deferred, paint(9, 10, 6)]
        sample = probe.pair(step, events, [], 'skia')
        self.assertEqual(8456789, sample['deferred_attempts'][0]['complete_ns'])
        self.assertNotIn('input_to_both_ms', sample['metrics'])
        self.assertEqual(1.456789, sample['metrics']['wait_grid_ms'])
        self.assertEqual(0, sample['metrics']['wait_before_grid_ms'])
        self.assertEqual(0.543211, sample['metrics']['wait_after_grid_ms'])

    def test_invalid_legacy_durations_cannot_reverse_the_estimated_interval(self):
        for case, duration in [('negative', '-1'), ('infinite', 'inf'), ('undefined', 'nan')]:
            with self.subTest(case=case), self.assertRaisesRegex(ValueError, 'host_frame'):
                self.read_frames([(probe.HOST, f'backend=wx total_ms={duration}')])

    def test_skia_pairing_excludes_records_outside_the_actual_paint(self):
        host, = self.read_frames([
            (probe.SKIA, 'dirty_pixels=10 dirty_rectangles=1'),
            (probe.SKIA, 'dirty_pixels=20 dirty_rectangles=1'),
            (probe.SKIA, 'dirty_pixels=30 dirty_rectangles=1'),
            (probe.HOST, 'backend=skia start_ns=11000000 end_ns=11500000 total_ms=0.5')])
        self.assertEqual(20, host['frame'].get('skia_pixels'))
        self.assertEqual(0.5, host['frame']['skia_to_host_ms'])

    def test_partial_or_invalid_host_times_are_rejected(self):
        for case, bounds in [('start_only', 'start_ns=9000000'), ('end_only', 'end_ns=10000000'),
                             ('reversed', 'start_ns=9500000 end_ns=8500000'),
                             ('after_log', 'start_ns=9500000 end_ns=10500000'),
                             ('negative', 'start_ns=-1 end_ns=999999'),
                             ('invalid', 'start_ns=unknown end_ns=9000000')]:
            with self.subTest(case=case), self.assertRaisesRegex(ValueError, 'host_frame'):
                self.read_frames([(probe.HOST, f'backend=deferred {bounds} total_ms=1')])

    def test_paint_deltas_exclude_width_queries_and_keep_first_cold_frame(self):
        host = (probe.HOST, 'backend=skia total_ms=2 format_ms=0.25 format_calls=3 layout_lookup_ms=0.1 layout_lookup_calls=5')
        common = 'dirty_pixels=40 dirty_rectangles=2 layout_entries=6 layout_bytes=2400 '
        events = self.read_frames([
            (probe.SKIA, common + 'before_hits=1 before_misses=2 before_evictions=0 '
             'layout_hits=2 layout_misses=6 layout_evictions=1 text_layout_ms=0.5 text_raster_ms=0.4 '
             'paint_ms=1.8 geometry_raster_ms=0.9 copy_ms=0 present_ms=0.2 copied_bytes=0'), host,
            (probe.SKIA, common + 'before_hits=7 before_misses=7 before_evictions=2 '
             'layout_hits=12 layout_misses=7 layout_evictions=2'), host])
        frames = [e['frame'] for e in events]
        self.assertEqual([(1, 4, 1, 5), (5, 0, 0, 5)],
                         [(f.get('layout_hits'), f.get('layout_misses'), f.get('layout_evictions'),
                           f.get('layout_queries')) for f in frames])
        self.assertEqual((6, 2400), (frames[0]['layout_entries'], frames[0]['layout_bytes']))
        self.assertAlmostEqual(0.55, frames[0]['unattributed_ms'])
        samples = [probe.pair(dict(start_ns=0, action='full'), [e], [], 'skia') for e in events]
        metrics = probe.summarize_group(samples)['metrics']
        self.assertEqual({'n': 2, 'p50': 0, 'p95': 4}, metrics['layout_misses'])
        self.assertEqual(3, metrics['format_calls']['p50'])
        self.assertEqual(0.1, metrics['layout_lookup_ms']['p95'])

    def test_legacy_missing_host_does_not_merge_two_renderer_intervals(self):
        host = (probe.HOST, 'backend=skia total_ms=1.5')
        common = 'dirty_pixels=20 dirty_rectangles=1 layout_misses=1 '
        events = self.read_frames([(probe.SKIA, common + 'layout_hits=3'), host,
                                   (probe.SKIA, common + 'layout_hits=8'),
                                   (probe.SKIA, common + 'layout_hits=10'), host])
        self.assertEqual(2, events[-1]['frame'].get('layout_queries'))

    def test_native_frame_requires_matching_renderer_and_requested_reference(self):
        record = 'dirty_pixels=36 dirty_rectangles=2 before_hits=2 layout_hits=6'
        host = (probe.HOST, 'backend=native total_ms=1.5')
        native, mismatched, wx = self.read_frames([
            ('subtitle/grid/native_frame', record), host, (probe.SKIA, record), host,
            (probe.HOST, 'backend=wx total_ms=1')])
        step = dict(start_ns=8 * MS, action='full', surface={})
        sample = probe.pair(step, [native], [native], 'native')
        self.assertEqual(1, sample['grid_frames'])
        self.assertTrue(sample['reference_backend_match'])
        self.assertEqual(36, sample['metrics']['renderer_pixels'])
        self.assertEqual(4, sample['metrics']['layout_hits'])
        self.assertNotIn('renderer_pixels', mismatched['frame'])
        self.assertFalse(probe.pair(step, [wx], [wx], 'native')['reference_backend_match'])
        self.assertFalse(probe.pair(step, [wx, native], [native], 'native')['reference_backend_match'])

    def test_legacy_counters_do_not_cross_renderer_changes(self):
        common = 'dirty_pixels=40 dirty_rectangles=1 layout_misses=2 layout_hits='
        _, native = self.read_frames([(probe.SKIA, common + '1'), (probe.HOST, 'backend=skia total_ms=2'),
                                      ('subtitle/grid/native_frame', common + '3'),
                                      (probe.HOST, 'backend=native total_ms=2')])
        self.assertIsNone(native['frame'].get('layout_queries'))

    def test_failed_attempt_is_not_the_presented_frame(self):
        failed, wx = self.read_frames([(probe.HOST, 'backend=failed total_ms=1.5'),
                                       (probe.HOST, 'backend=wx total_ms=0.5 wx_measures=4')])
        step = dict(start_ns=8 * MS, action='full', surface={})
        sample = probe.pair(step, [failed, wx], [wx], 'skia')
        self.assertEqual('full/fallback-wx', sample['group'])
        self.assertEqual((1, 1), (sample['grid_frames'], sample['fallback_frames']))
        self.assertEqual(3, sample['metrics']['input_to_grid_ms'])
        self.assertEqual(0.5, sample['metrics']['host_ms'])
        self.assertFalse(sample['reference_backend_match'])
        missing = probe.pair(step, [failed], [failed], 'skia')
        self.assertFalse(missing['reference_backend_match'])
        self.assertNotIn('input_to_grid_ms', missing['metrics'])
        summary = probe.summarize_group([sample, missing])
        self.assertEqual((2, 1, 0), (summary['failed_attempts'], summary['grid']['missing'], summary['grid']['extra']))
        self.assertEqual({'wx': 1}, summary['actual_backends'])

    def test_only_deferred_attempts_leave_the_grid_missing(self):
        attempts = self.read_frames([(probe.HOST, 'backend=deferred total_ms=0.25'),
                                     (probe.HOST, 'backend=deferred total_ms=0.5')])
        sample = probe.pair(dict(start_ns=8 * MS, action='full', surface={}), attempts, attempts, 'skia')
        self.assertEqual(('full', 0, 0), (sample['group'], sample['grid_frames'], sample['fallback_frames']))
        self.assertEqual([], sample['frames'])
        self.assertEqual([], sample['reference'])
        self.assertFalse(sample['reference_backend_match'])
        self.assertNotIn('input_to_grid_ms', sample['metrics'])
        self.assertEqual([0.25, 0.5], [a['host_ms'] for a in sample['deferred_attempts']])
        summary = probe.summarize_group([sample])
        self.assertEqual({}, summary['actual_backends'])
        self.assertEqual(1, summary['grid']['missing'])
        self.assertEqual(0, summary['metrics']['host_ms']['n'])
        self.assertEqual(2, summary['deferred_attempts'])
        self.assertEqual({'n': 2, 'p50': 0.25, 'p95': 0.5}, summary['metrics']['deferred_attempt_ms'])

    def test_first_presented_backend_controls_latency_and_full_reference(self):
        deferred, skia, failed = self.read_frames([(probe.HOST, 'backend=deferred total_ms=0.25'),
                                                   (probe.HOST, 'backend=skia total_ms=1'),
                                                   (probe.HOST, 'backend=failed total_ms=0.5')])
        step = dict(start_ns=8 * MS, action='full', surface={})
        sample = probe.pair(step, [deferred, skia], [deferred, skia, failed], 'skia')
        self.assertEqual(('full', 1, 0), (sample['group'], sample['grid_frames'], sample['fallback_frames']))
        self.assertEqual(3, sample['metrics']['input_to_grid_ms'])
        self.assertEqual('skia', sample['metrics']['backend'])
        self.assertEqual([skia['frame']], sample['reference'])
        self.assertTrue(sample['reference_backend_match'])
        self.assertFalse(probe.pair(step, [skia], [deferred], 'skia')['reference_backend_match'])
        # Older hosts can lack renderer details even when they presented.
        self.assertEqual(1, probe.summarize_group([sample])['missing_renderer'])

    def test_nonpresenting_attempts_count_towards_the_editor_wait(self):
        attempts = self.read_frames([(probe.HOST, 'backend=failed total_ms=0.5'),
                                     (probe.HOST, 'backend=deferred total_ms=0.25'),
                                     (probe.HOST, 'backend=wx total_ms=0.5')])
        step = dict(start_ns=8 * MS, end_ns=20 * MS, action='char')
        events = [phase('subs_edit_box.change', 9), *attempts, paint(13, 15, 9)]
        sample = probe.pair(step, events, [], 'skia')
        self.assertEqual(('char/fallback-wx', 1, 1), (sample['group'], sample['grid_frames'], sample['fallback_frames']))
        self.assertEqual(4, sample['metrics']['input_to_grid_ms'])
        self.assertEqual(1.25, sample['metrics']['wait_grid_ms'])
        self.assertEqual(2.75, sample['metrics']['wait_other_ms'])
        self.assertNotIn('wait_before_grid_ms', sample['metrics'])
        summary = probe.summarize_group([sample])
        self.assertEqual((1, 1), (summary['failed_attempts'], summary['deferred_attempts']))
        self.assertEqual(0.5, summary['metrics']['failed_attempt_ms']['p50'])
        self.assertEqual(0.25, summary['metrics']['deferred_attempt_ms']['p50'])
        self.assertEqual({'wx': 1}, summary['actual_backends'])

    def test_reset_missing_renderer_and_wx_fallback_do_not_inherit_counts(self):
        def renderer(hits, misses):
            return (probe.SKIA, f'dirty_pixels=20 dirty_rectangles=1 layout_hits={hits} layout_misses={misses}')

        host = (probe.HOST, 'backend=skia total_ms=1.5')
        wx = (probe.HOST, 'backend=wx total_ms=2 wx_measures=2 wx_draw_ms=1 wx_submit_ms=0.6')
        events = self.read_frames([renderer(10, 8), host, renderer(13, 9), host, renderer(1, 2), host,
                                   host, renderer(4, 3), host, renderer(5, 4), wx])
        samples = [probe.pair(dict(start_ns=0, action='full'), [e], [], 'skia') for e in events]
        samples.append(probe.pair(dict(start_ns=0, action='full'), [], [], 'skia'))
        self.assertEqual([None, 4, None, None, None, 2, None],
                         [s['metrics'].get('layout_queries') for s in samples])
        self.assertEqual('full/fallback-wx', samples[-2]['group'])
        self.assertNotIn('layout_hits', samples[-2]['metrics'])
        self.assertAlmostEqual(0.4, samples[-2]['metrics']['unattributed_ms'])
        summary = probe.summarize_group(samples)
        self.assertEqual((1, 1, 1), (summary['fallback_frames'], summary['grid']['missing'],
                                     summary['missing_renderer']))
        self.assertEqual(1, summary['metrics']['layout_hits']['n'])
        self.assertEqual(6, summary['metrics']['host_ms']['n'])


class EditorFrames(unittest.TestCase):
    def test_only_matching_request_owns_first_paint(self):
        sample = pair(phase('subs_edit_box.change', 13, 2), grid(16),
                      paint(9, 14, 8), phase('subs_edit_stc.paint', 14.1, 5.1),
                      paint(15, 17, 12, 'set_text'), phase('subs_edit_stc.paint', 17.1, 2.1),
                      paint(18, 19, updates=0), phase('subs_edit_stc.paint', 19.1, 1.1),
                      paint(20, 25, 12), phase('subs_edit_stc.paint', 25.1, 5.1))
        self.assertEqual(1, sample['editor_frames'])
        self.assertEqual(15, sample['metrics']['input_to_both_ms'])
        self.assertEqual(7, sample['metrics']['sync_to_paint_ms'])
        self.assertEqual(8, sample['metrics']['paint_queue_wait_ms'])
        self.assertEqual(1, sample['metrics']['input_to_handler_ms'])
        self.assertEqual('editor', sample['last_control'])

    def test_nested_work_is_not_added_to_outer_paint(self):
        sample = pair(phase('subs_edit_box.change', 13), grid(28),
                      phase('grid_select.editbox.stc.style.analysis', 12, 1),
                      phase('grid_select.editbox.stc.style.analysis', 19, 2),
                      phase('grid_select.editbox.stc.style.needed', 21, 5),
                      paint(15, 23, 12), phase('subs_edit_stc.paint', 23.2, 8.2))
        self.assertEqual(1, sample['editor_frames'])
        self.assertEqual('grid', sample['last_control'])
        self.assertEqual(18, sample['metrics']['input_to_both_ms'])
        self.assertEqual(13, sample['metrics']['input_to_editor_ms'])
        self.assertEqual(2, sample['metrics']['paint_analysis_ms'])
        self.assertEqual(3, sample['metrics']['paint_outside_style_ms'])

    def test_stale_and_unrequested_paints_have_no_latency(self):
        for event in (paint(15, 17, 9), paint(15, 17, updates=0), paint(12, 17, 11)):
            with self.subTest(event=event):
                sample = pair(phase('subs_edit_box.change', 13), grid(16), event,
                              phase('subs_edit_stc.paint', 17.1, 5.1))
                self.assertEqual(0, sample['editor_frames'])
                self.assertNotIn('input_to_both_ms', sample['metrics'])
                self.assertNotIn('paint_queue_wait_ms', sample['metrics'])
                self.assertNotIn('first_paint_queue_wait_ms', sample['metrics'])

    def test_request_before_handler_cannot_supply_its_first_paint(self):
        sample = pair(phase('subs_edit_box.change', 15, 2), grid(17), paint(18, 20, 11))
        self.assertEqual(1, sample['sync_events'])
        self.assertEqual(0, sample['editor_frames'])
        self.assertNotIn('input_to_both_ms', sample['metrics'])

    def test_missing_sync_or_frame_does_not_invent_a_sample(self):
        sample = pair(grid(13), paint(14, 15, 12), phase('subs_edit_stc.paint', 15.1))
        self.assertNotIn('input_to_both_ms', sample['metrics'])
        self.assertEqual(0, sample['sync_events'])
        sample = pair(phase('subs_edit_box.change', 12), paint(14, 15, 11))
        self.assertEqual(1, sample['editor_frames'])
        self.assertNotIn('input_to_both_ms', sample['metrics'])
        self.assertEqual(1, probe.summarize_group([sample])['grid']['missing'])

    def test_burst_counts_one_observation_and_keeps_merge_count(self):
        sample = pair(phase('subs_edit_box.change', 12), phase('subs_edit_box.change', 14),
                      phase('subs_edit_box.change', 16), paint(18, 21, 15, updates=3),
                      phase('subs_edit_stc.paint', 21.1, 3.1), grid(22), action='type-burst', inputs=3)
        summary = probe.summarize_group([sample])
        self.assertEqual(1, summary['editor']['coalesced'])
        self.assertEqual(2, summary['merged_updates'])
        self.assertEqual({'n': 1, 'p50': 12, 'p95': 12}, summary['metrics']['input_to_both_ms'])
        self.assertEqual(2, sample['metrics']['sync_to_paint_ms'])
        self.assertEqual(3, sample['metrics']['paint_queue_wait_ms'])
        self.assertNotIn('first_paint_queue_wait_ms', summary['metrics'])

    def test_merged_changes_and_next_paint_keep_distinct_request_waits(self):
        merged = pair(phase('subs_edit_box.change', 12), phase('subs_edit_box.change', 16),
                      grid(18), paint(20, 22, 15, updates=2, first_request=11), action='type-burst', inputs=2)
        step = dict(start_ns=40 * MS, end_ns=60 * MS, action='type-burst')
        events = [phase('subs_edit_box.change', 42), grid(44), paint(45, 47, 41, version=8, first_request=41)]
        single = probe.pair(step, events, [], 'wx')
        self.assertEqual(5, merged['metrics']['paint_queue_wait_ms'])
        self.assertEqual(9, merged['metrics'].get('first_paint_queue_wait_ms'))
        self.assertEqual(4, single['metrics']['paint_queue_wait_ms'])
        self.assertEqual(4, single['metrics']['first_paint_queue_wait_ms'])
        summary = probe.summarize_group([merged, single])
        self.assertEqual((3, 1), (summary['inputs'], summary['merged_updates']))
        self.assertEqual({'n': 2, 'p50': 4, 'p95': 5}, summary['metrics']['paint_queue_wait_ms'])
        self.assertEqual({'n': 2, 'p50': 4, 'p95': 9}, summary['metrics']['first_paint_queue_wait_ms'])

    def test_first_request_does_not_replace_the_matching_last_request(self):
        sample = pair(phase('subs_edit_box.change', 14, 2), grid(16),
                      paint(18, 20, 13, updates=2, first_request=9))
        self.assertEqual(1, sample['editor_frames'])
        self.assertEqual(5, sample['metrics']['paint_queue_wait_ms'])
        self.assertEqual(9, sample['metrics'].get('first_paint_queue_wait_ms'))

    def test_invalid_first_request_is_rejected(self):
        for case, first, updates in [('reversed', 13, 2), ('stale_single', 11, 1), ('negative', -1, 2)]:
            with self.subTest(case=case), self.assertRaisesRegex(ValueError, 'first_requested_ns'):
                pair(phase('subs_edit_box.change', 13), grid(15),
                     paint(16, 18, 12, updates=updates, first_request=first))

    def test_navigation_and_later_repaint(self):
        sample = pair(phase('grid_select.key.total', 14, 3), grid(17), paint(18, 20, 12, 'set_text', first_request=12),
                      phase('subs_edit_stc.paint', 20.2, 2.2), paint(24, 26, source='none', updates=0),
                      phase('subs_edit_stc.paint', 26.2, 2.2), action='down')
        self.assertEqual(2, sample['editor_frames'])
        self.assertEqual(10, sample['metrics']['input_to_both_ms'])
        summary = probe.summarize_group([sample])
        self.assertEqual(1, summary['editor']['extra'])
        self.assertEqual(6, sample['metrics']['paint_queue_wait_ms'])
        self.assertEqual({'n': 1, 'p50': 6, 'p95': 6}, summary['metrics'].get('first_paint_queue_wait_ms'))

    def test_late_handlers_and_grid_paints_do_not_cross_windows(self):
        late = pair(phase('subs_edit_box.change', 11, 3), grid(14), paint(16, 20, 10))
        self.assertEqual(0, late['sync_events'])
        sample = pair(phase('subs_edit_box.change', 12), grid(12), paint(14, 17, 11))
        self.assertEqual(0, sample['grid_frames'])
        self.assertNotIn('input_to_both_ms', sample['metrics'])

    def test_wrong_version_and_end_boundary_do_not_count_as_extra_paints(self):
        sample = pair(phase('subs_edit_box.change', 12), grid(15), paint(16, 18, 11),
                      paint(20, 23, source='none', version=6, updates=0), paint(38, 40, updates=0))
        self.assertEqual(1, sample['editor_frames'])
        self.assertEqual(8, sample['metrics']['input_to_both_ms'])

    def test_legacy_trace_wait_accounting_and_zero_writes(self):
        sample = pair(phase('subs_edit_box.change.commit', 11, 0.3),
                      phase('subs_edit_box.change.count', 11.5, 0.2), phase('subs_edit_box.change', 12, 2),
                      grid(14), phase('other_ui', 15, 0.4),
                      phase('grid_select.editbox.stc.style.lookup', 18, 0.5, detail_a=3),
                      phase('grid_select.editbox.stc.style.spelling', 19, 0.1, detail_b=0),
                      paint(16, 21, 11))
        metrics = sample['metrics']
        self.assertEqual((0.3, 0.2), (metrics['commit_ms'], metrics['count_ms']))
        self.assertEqual((1, 3), (metrics['wait_grid_ms'], metrics['wait_other_ms']))
        self.assertEqual([dict(end_ns=15 * MS, phase='other_ui', duration_ms=0.4)], sample['during_wait'])
        self.assertEqual(0, metrics['spelling_indicator_calls'])
        self.assertEqual(3, metrics['lookup_calls'])
        self.assertEqual(0.5, metrics['paint_lookup_ms'])

    def test_wait_split_requires_one_complete_grid_paint_after_last_handler(self):
        def burst(*grids):
            return pair(phase('subs_edit_box.change', 12), phase('subs_edit_box.change', 16),
                        *grids, paint(23, 25, 15, updates=2), action='type-burst', inputs=2)

        single = burst(grid(14), grid(20, 3))
        multiple = burst(grid(18), grid(20))
        crossing = burst(grid(17, 5))
        self.assertEqual((3, 4), (single['metrics']['wait_grid_ms'], single['metrics']['wait_other_ms']))
        self.assertEqual((2, 5), (multiple['metrics']['wait_grid_ms'], multiple['metrics']['wait_other_ms']))
        self.assertEqual((0, 7), (crossing['metrics']['wait_grid_ms'], crossing['metrics']['wait_other_ms']))
        for sample in (multiple, crossing, burst(), burst(grid(27))):
            self.assertNotIn('wait_before_grid_ms', sample['metrics'])
            self.assertNotIn('wait_after_grid_ms', sample['metrics'])
        summary = probe.summarize_group([single, multiple, crossing])['metrics']
        self.assertEqual({'n': 1, 'p50': 1, 'p95': 1}, summary['wait_before_grid_ms'])
        self.assertEqual({'n': 1, 'p50': 3, 'p95': 3}, summary['wait_after_grid_ms'])

    def test_renderer_to_host_delay_requires_one_nested_renderer_event(self):
        def event(name, end, message):
            return dict(name=name, t_monotonic_ns=end * MS, payload=dict(message=message))

        renderer = 'layout_hits=3 layout_misses=2 dirty_pixels=400 dirty_rectangles=1'
        host = 'backend=native total_ms=5'
        events = [event(probe.NATIVE, 12, renderer), event(probe.HOST, 20, host),
                  event(probe.NATIVE, 24, renderer), event(probe.HOST, 26, host),
                  event(probe.HOST, 32, host),
                  event(probe.NATIVE, 36, renderer), event(probe.NATIVE, 38, renderer), event(probe.HOST, 39, host),
                  event(probe.NATIVE, 40, renderer), event(probe.NATIVE, 46, renderer), event(probe.HOST, 47, host)]
        with TemporaryDirectory() as tmp:
            session = Path(tmp) / 'profile/user/perf-sessions/run'
            session.mkdir(parents=True)
            (session / 'trace.ndjson').write_text('\n'.join(map(json.dumps, events)), encoding='utf-8')
            hosts = [e for e in probe.read_trace(Path(tmp)) if e['name'] == probe.HOST]
        samples = [probe.pair(dict(start_ns=10 * MS, action='full'), [e], [], 'native') for e in hosts]
        self.assertEqual([None, 2, None, None, 1], [s['metrics'].get('renderer_to_host_ms') for s in samples])
        self.assertEqual([None, 400, None, None, 400], [s['metrics'].get('renderer_pixels') for s in samples])
        self.assertEqual({'n': 2, 'p50': 1, 'p95': 2},
                         probe.summarize_group(samples)['metrics']['renderer_to_host_ms'])

    def test_missing_native_record_never_borrows_a_scope_from_new_traces(self):
        step = dict(action='char', start_ns=10 * MS, end_ns=30 * MS)
        events = [phase('subs_edit_box.change', 12), grid(15), phase('subs_edit_stc.paint', 20, 3)]
        sample = probe.pair(step, events, [], 'wx', timed=True)
        self.assertEqual(0, sample['editor_frames'])
        self.assertNotIn('input_to_editor_ms', sample['metrics'])
        self.assertNotIn('first_paint_queue_wait_ms', sample['metrics'])

    def test_legacy_zero_without_request_is_not_a_queue_measurement(self):
        event = dict(name=probe.STC, t_monotonic_ns=19 * MS,
                     payload=dict(message='phase=paint paint_ms=3 text_bytes=6 paint_queue_wait_ms=0'))
        sample = pair(phase('subs_edit_box.change', 12), grid(15), event, phase('subs_edit_stc.paint', 20, 3))
        self.assertEqual(1, sample['editor_frames'])
        self.assertEqual(3, sample['metrics']['stc_native_paint_ms'])
        self.assertNotIn('paint_queue_wait_ms', sample['editor'])

    def test_legacy_paint_starting_before_sync_cannot_supply_the_first_frame(self):
        sample = pair(phase('subs_edit_box.change', 13), grid(17),
                      phase('subs_edit_stc.paint', 15, 4), phase('subs_edit_stc.paint', 21, 2))
        self.assertEqual(1, sample['editor_frames'])
        self.assertEqual(11, sample['metrics']['input_to_both_ms'])

    def test_legacy_scope_only_remains_readable(self):
        sample = pair(phase('subs_edit_box.change', 12), grid(15), phase('subs_edit_stc.paint', 20, 3))
        self.assertEqual(10, sample['metrics']['input_to_both_ms'])
        self.assertNotIn('paint_queue_wait_ms', sample['metrics'])
        self.assertNotIn('first_paint_queue_wait_ms', sample['metrics'])


if __name__ == '__main__':
    unittest.main()
