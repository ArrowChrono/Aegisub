"""Pair isolated-desktop input windows with Aegisub's trace.ndjson.

    pwsh -File tools/gui-resize-probe.ps1 -Scenario Down -Backend wx -TextCase Short -Artifacts build-dir/perf/before
    python tools/summarize-grid-probe.py build-dir/perf/before --samples

Pass additional directories in execution order for interleaved comparisons.
Each run is reported separately, without mixing builds, backends or inputs.
"""

import argparse
from bisect import bisect_left
from collections import Counter, defaultdict
import json
from math import ceil, isfinite
from pathlib import Path
import sys


HOST = 'subtitle/grid/host_frame'
PRESENTED = ('wx', 'skia', 'native')
UNPRESENTED = ('failed', 'deferred')
NATIVE = 'subtitle/grid/native_frame'
SKIA = 'subtitle/grid/skia_frame'  # Archived traces from before the DirectWrite migration.
RENDERERS = {NATIVE: 'native', SKIA: 'skia'}
STC = 'subtitle/editbox/stc_paint_timing'
SYNC = {'down': 'grid_select.key.total', 'click': 'grid_select.mouse.total',
        'char': 'subs_edit_box.change', 'type-burst': 'subs_edit_box.change', 'rapid': 'grid_select.key.total'}
EDITOR_ACTIONS = set(SYNC)
SYNC['metadata'] = 'subs_edit_box.metadata.commit'
STYLE = 'grid_select.editbox.stc.style.'
EDITOR_METRICS = ('input_to_handler_ms', 'commit_ms', 'count_ms', 'sync_to_paint_ms', 'wait_grid_ms',
                  'wait_other_ms', 'wait_before_grid_ms', 'wait_after_grid_ms', 'dirty_pixels', 'wrap_lines',
                  'lookup_calls', 'merged_updates', 'first_paint_queue_wait_ms')
RENDERER_TIMINGS = ('plan_ms', 'paint_ms', 'text_layout_ms', 'text_raster_ms', 'geometry_raster_ms',
                'copy_ms', 'present_ms')
PAINT_STAGES = ('format', 'cps', 'numeric', 'label', 'utf8', 'wide', 'truncate', 'wx_string', 'wx_measure',
                'wx_draw', 'wx_buffer', 'wx_submit', 'layout_lookup', 'background', 'rules', 'clip')
PAINT_TIMINGS = tuple(name + '_ms' for name in PAINT_STAGES)
PAINT_COUNTS = tuple(name + '_calls' for name in PAINT_STAGES) + ('cps_rejected',)
CACHE_COUNTERS = ('layout_hits', 'layout_misses', 'layout_evictions')
CACHE_GAUGES = ('layout_entries', 'layout_bytes', 'copied_bytes')


def distribution(values):
    """Nearest-rank percentiles, matching the resize probe. Keep missing data null."""
    values = sorted(v for v in values if v is not None)
    return {'n': len(values), **{f'p{q}': values[ceil(q * len(values) / 100) - 1] if values else None
                                for q in (50, 95)}}


def fields(event):
    return dict(pair.split('=', 1) for pair in event['payload']['message'].split() if '=' in pair)


def parse_event(line):
    event = json.loads(line)
    if event['name'] != HOST:
        return event

    data = fields(event)
    duration = float(data['total_ms'])
    if not isfinite(duration) or duration < 0:
        raise ValueError(f'{HOST}: invalid total_ms={duration}')
    frame = {'backend': data['backend']}
    if 'start_ns' in data or 'end_ns' in data:
        try:
            start, end = int(data['start_ns']), int(data['end_ns'])
        except (KeyError, ValueError) as error:
            raise ValueError(f'{HOST}: expected integer start_ns and end_ns together') from error
        logged = event['t_monotonic_ns']
        if not 0 <= start <= end <= logged:
            raise ValueError(f'{HOST}: invalid timing order start_ns={start} end_ns={end} logged_ns={logged}')
        # Use the same interval for latency and wait accounting, before total_ms rounding.
        frame.update(start_ns=start, end_ns=end, host_ms=(end - start) / 1e6)
    else:
        frame['host_ms'] = duration
    for name in ('active_row', 'line_height', 'y_pos', 'text_rows', 'projected_rows', 'pixels',
                 'wx_measures', *PAINT_COUNTS):
        if name in data:
            frame[name] = int(data[name])
    for name in PAINT_TIMINGS:
        if name in data:
            frame[name] = float(data[name])
    if 'rects' in data:
        frame['rects'] = data['rects']
    event['frame'] = frame
    return event


def event_time_ns(event):
    if event['name'] == HOST:
        return event['frame'].get('end_ns', event['t_monotonic_ns'])
    return event['t_monotonic_ns']


def grid_start_ns(event):
    if 'start_ns' in event['frame']:
        return event['frame']['start_ns']
    return event['t_monotonic_ns'] - round(event['frame']['host_ms'] * 1e6)


def read_trace(directory):
    paths = list((directory / 'profile/user/perf-sessions').glob('*/trace.ndjson'))
    if len(paths) != 1:
        raise ValueError(f'{directory}: expected one performance trace, found {len(paths)}')
    with paths[0].open(encoding='utf-8-sig') as log:
        # Formatting the host log can take it past another event or window boundary.
        events = sorted((parse_event(line) for line in log), key=event_time_ns)
    # Legacy traces only have cumulative counters. A missing or ambiguous
    # renderer breaks that chain. New traces bracket the paint itself so a
    # width pass between frames cannot contribute queries, even on first use.
    previous = None
    pending = []
    for e in events:
        if e['name'] in RENDERERS:
            backend = RENDERERS[e['name']]
            renderer = fields(e)
            current = {k: int(renderer[k]) for k in CACHE_COUNTERS if k in renderer}
            before = {k: int(renderer[key]) for k in CACHE_COUNTERS
                      if (key := k.replace('layout_', 'before_')) in renderer} or (previous[1] if previous and previous[0] == backend else None)
            deltas = {}
            if before:
                keys = current.keys() & before.keys()
                if all(current[k] >= before[k] for k in keys):
                    deltas = {k: current[k] - before[k] for k in keys}
            # A lost host event does not erase the renderer's snapshot.
            previous = backend, current
            pending.append((e['t_monotonic_ns'], renderer, deltas, backend))
        elif e['name'] == HOST:
            frame = e['frame']
            start, end = grid_start_ns(e), event_time_ns(e)
            nested = [record for record in pending if start <= record[0] <= end]
            pending.clear()
            if len(nested) == 1 and nested[0][3] == frame['backend']:
                renderer_end, renderer, deltas, backend = nested[0]
                frame.update(renderer_to_host_ms=(end - renderer_end) / 1e6,
                             renderer_pixels=int(renderer['dirty_pixels']), renderer_rectangles=int(renderer['dirty_rectangles']))
                if backend == 'skia':  # Existing reports consume these keys.
                    frame.update(skia_to_host_ms=frame['renderer_to_host_ms'], skia_pixels=frame['renderer_pixels'],
                                 skia_rectangles=frame['renderer_rectangles'])
                frame.update(deltas)
                frame['layout_queries'] = (frame['layout_hits'] + frame['layout_misses']
                                           if 'layout_hits' in frame and 'layout_misses' in frame else None)
                frame.update({k: int(renderer[k]) for k in CACHE_GAUGES if k in renderer})
                frame.update({k: float(renderer[k]) for k in RENDERER_TIMINGS if k in renderer})
            else:
                previous = None
                if frame['backend'] == 'wx':
                    frame['layout_queries'] = frame.get('wx_measures')
            # Never subtract inclusive paint_ms or the old geometry residual.
            if any(k in frame for k in PAINT_TIMINGS) and (frame['backend'] == 'wx' or 'renderer_pixels' in frame):
                leaves = (*PAINT_TIMINGS, 'text_layout_ms', 'text_raster_ms', 'copy_ms', 'present_ms')
                frame['unattributed_ms'] = frame['host_ms'] - sum(frame[k] for k in leaves if k in frame)
    return events


def scope_start_ns(event):
    return event['t_monotonic_ns'] - round(event['payload']['duration_ms'] * 1e6)


def editor_frames(step, events, phases, sync, timed):
    """Prefer WM_PAINT boundaries. The enclosing duration also includes logging."""
    if not sync:
        return []
    cutoff = sync[0]['t_monotonic_ns']
    scopes = phases.get('subs_edit_stc.paint', [])
    records = [(e['t_monotonic_ns'], fields(e)) for e in events if e['name'] == STC]
    if not timed and not any('start_ns' in data for _, data in records):
        # Older traces lack request provenance. Keep their original endpoints.
        frames = []
        for scope in scopes:
            end = scope['t_monotonic_ns']
            begin = scope_start_ns(scope)
            if begin < cutoff:
                continue
            data = next((d for t, d in records if begin <= t <= end), {})
            if data.get('phase') == 'paint':
                # Old typing traces wrote a placeholder zero without a request.
                data.pop('paint_queue_wait_ms', None)
            frames.append(dict(complete_ns=end, duration_ms=scope['payload']['duration_ms'], timing=data))
            cutoff = end
        return frames

    source = 'change' if step['action'] in ('char', 'type-burst') else 'set_text'
    frames = []
    for _, data in records:
        if 'start_ns' not in data or 'end_ns' not in data:
            continue
        begin, end = int(data['start_ns']), int(data['end_ns'])
        if not cutoff <= begin <= end < step['end_ns']:
            continue
        if int(data['updates']):
            if data['source'] != source or 'requested_ns' not in data:
                continue
            request = int(data['requested_ns'])
            if not step['start_ns'] <= request <= begin:
                continue
            if not any(scope_start_ns(e) <= request <= e['t_monotonic_ns'] <= begin for e in sync):
                continue
        elif not frames or data['update_id'] != frames[-1]['timing']['update_id']:
            # A caret repaint alone cannot supply a missing first paint.
            continue
        nested = {p[len(STYLE):]: [e['payload']['duration_ms'] for e in rows
                                  if begin <= e['t_monotonic_ns'] <= end]
                  for p, rows in phases.items() if p.startswith(STYLE)}
        frames.append(dict(complete_ns=end, duration_ms=(end - begin) / 1e6, timing=data,
                           style_ms={k: v for k, v in nested.items() if v}))
    return frames


def pair(step, events, reference, requested, timed=False):
    start = step['start_ns']
    action = step['action']
    inputs = step.get('inputs', 1)
    phases = defaultdict(list)
    for e in events:
        if e['name'] == 'video_ui_duration':
            phases[e['payload']['phase']].append(e)
    sync = [e for e in phases.get(SYNC.get(action), []) if scope_start_ns(e) >= start]
    # Use the actual completion timestamps. A WM_PAINT unrelated to this key
    # (e.g. a blinking caret before the synchronous handler) is not its frame.
    cutoff = sync[0]['t_monotonic_ns'] if sync else start
    attempts = [e for e in events if e['name'] == HOST]
    if action in SYNC:
        attempts = [e for e in attempts if sync and grid_start_ns(e) >= cutoff]
    # A failed or deferred attempt can delay the editor without presenting a frame.
    grids = [e for e in attempts if e['frame']['backend'] in PRESENTED]
    editors = editor_frames(step, events, phases, sync, timed) if action in EDITOR_ACTIONS else []
    first = grids[0]['frame'] if grids else {}
    requested = requested.lower()
    group = action
    if action == 'down':
        group += '/stationary' if step['y_before'] == step['y_after'] else '/scrolling'
    if action == 'metadata':
        records = [fields(e) for e in events if e['name'] == 'subtitle/grid/widths']
        work = records[0] if len(records) == 1 else None
        group += '/' + (work['path'] if work else 'unknown')
    if first and first['backend'] != requested:
        group += '/fallback-' + first['backend']
    sample = dict(step, group=group, inputs=inputs, grid_frames=len(grids),
                  editor_frames=len(editors), column_widths=len(phases.get('subtitle_grid.column_widths', [])),
                  fallback_frames=sum(e['frame']['backend'] != requested for e in grids))
    sample['frames'] = [dict(e['frame'], complete_ns=event_time_ns(e)) for e in grids]
    for outcome in UNPRESENTED:
        records = [dict(e['frame'], complete_ns=event_time_ns(e)) for e in attempts
                   if e['frame']['backend'] == outcome]
        if records:
            sample[outcome + '_attempts'] = records
    sample['metrics'] = metrics = dict(first)
    if action == 'metadata':
        if len(sync) == 1:
            metrics['commit_ms'] = sync[0]['payload']['duration_ms']
        if sample['column_widths'] == 1:
            metrics['width_ms'] = phases['subtitle_grid.column_widths'][0]['payload']['duration_ms']
        if work:
            sample['width_reason'] = work['reason']
            for key, field in [('width_scans', 'scans'), ('widths', 'widths')]:
                sample[key] = {k: int(v) for k, v in (item.split(':') for item in work[field].split(','))}
            metrics['width_projected'] = int(work['projected'])
            metrics['width_measures'] = int(work['measures'])
            if 'visible' in work:
                sample['visible_columns'] = [name for name, flag in zip(sample['widths'], work['visible'], strict=True)
                                             if flag == '1']
        if 'surface' in step:
            full_widths = [fields(e) for e in reference if e['name'] == 'subtitle/grid/widths']
            sample['reference_widths_match'] = bool(work and full_widths and full_widths[-1]['path'] == 'full' and
                                                    all(work[k] == full_widths[-1][k] for k in ('widths', 'visible', 'fold')))
    for suffix, key in (('write', 'style_write_calls'), ('spelling', 'spelling_indicator_calls')):
        records = phases.get('grid_select.editbox.stc.style.' + suffix, [])
        if records and all('detail_b' in e['payload'] for e in records):
            metrics[key] = sum(e['payload']['detail_b'] for e in records)
    if action in SYNC:
        sample['sync_events'] = len(sync)
    if sync:
        metrics['sync_ms'] = sync[0]['payload']['duration_ms']
        metrics['input_to_sync_ms'] = (cutoff - start) / 1e6
        metrics['input_to_handler_ms'] = metrics['input_to_sync_ms'] - metrics['sync_ms']
        for name in ('commit', 'count'):
            records = phases.get('subs_edit_box.change.' + name, [])
            if name == 'count' and action in ('down', 'click', 'rapid'):
                records = phases.get('grid_select.editbox.text.count', [])
            if records:
                metrics[name + '_ms'] = sum(e['payload']['duration_ms'] for e in records)
        lookups = phases.get(STYLE + 'lookup', [])
        if lookups:
            metrics['lookup_calls'] = sum(e['payload']['detail_a'] for e in lookups)
    if action == 'time-drag':
        metrics['message_roundtrip_ms'] = (step['return_ns'] - start) / 1e6
    if grids:
        grid_end = event_time_ns(grids[0])
        metrics['input_to_grid_ms'] = (grid_end - start) / 1e6
    if editors:
        first_editor = editors[0]
        sample['editor_paints'] = editors
        end = first_editor['complete_ns']
        metrics['input_to_editor_ms'] = (end - start) / 1e6
        metrics['editor_paint_ms'] = first_editor['duration_ms']
        natural = first_editor['timing']
        if natural:
            sample['editor'] = natural
            metrics['stc_native_paint_ms'] = float(natural['paint_ms'])
            metrics['text_bytes'] = int(natural['text_bytes'])
        if 'start_ns' in natural:
            begin = int(natural['start_ns'])
            last_sync = max(e['t_monotonic_ns'] for e in sync if e['t_monotonic_ns'] <= begin)
            metrics['sync_to_paint_ms'] = (begin - last_sync) / 1e6
            request = int(natural['requested_ns'])
            metrics['paint_queue_wait_ms'] = (begin - request) / 1e6
            if 'first_requested_ns' in natural:
                first_request = int(natural['first_requested_ns'])
                if not 0 <= first_request <= request or (int(natural['updates']) == 1 and first_request != request):
                    raise ValueError(f'{STC}: invalid first_requested_ns={first_request} for requested_ns={request}')
                metrics['first_paint_queue_wait_ms'] = (begin - first_request) / 1e6
            wait_grids = [e for e in attempts if last_sync <= grid_start_ns(e) and event_time_ns(e) <= begin]
            metrics['wait_grid_ms'] = sum(e['frame']['host_ms'] for e in wait_grids)
            metrics['wait_other_ms'] = metrics['sync_to_paint_ms'] - metrics['wait_grid_ms']
            # With multiple paints there may also be gaps between them.
            if len(wait_grids) == 1:
                grid = wait_grids[0]
                metrics['wait_before_grid_ms'] = (grid_start_ns(grid) - last_sync) / 1e6
                metrics['wait_after_grid_ms'] = (begin - event_time_ns(grid)) / 1e6
            sample['during_wait'] = [dict(end_ns=e['t_monotonic_ns'], phase=e['payload']['phase'],
                                          duration_ms=e['payload']['duration_ms'])
                                     for e in events if e['name'] == 'video_ui_duration'
                                     and last_sync < e['t_monotonic_ns'] < begin]
            metrics['merged_updates'] = sum(max(0, int(f['timing']['updates']) - 1) for f in editors)
            for name in ('dirty_pixels', 'wrap_lines'):
                if name in natural:
                    metrics[name] = int(natural[name])
            for name, durations in first_editor['style_ms'].items():
                metrics['paint_' + name + '_ms'] = sum(durations)
            # STYLENEEDED encloses analysis and writes. Subtract only its outer duration.
            metrics['paint_outside_style_ms'] = metrics['editor_paint_ms'] - metrics.get('paint_needed_ms', 0)
        if grids:
            sample['last_control'] = 'editor' if end > grid_end else 'grid' if grid_end > end else 'tie'
            metrics['input_to_both_ms'] = (max(grid_end, end) - start) / 1e6
    if phases.get('grid_select.editbox'):
        metrics['editbox_ms'] = phases['grid_select.editbox'][0]['payload']['duration_ms']
    sample['phases'] = {p: [e['payload']['duration_ms'] for e in records] for p, records in phases.items()
                        if p.startswith(('grid_select.editbox.stc.style', 'grid_select.editbox.stc.freeze',
                                         'grid_select.editbox.stc.thaw', 'grid_select.editbox.time'))}
    if 'expected_row' in step and 'active_row' in first:
        sample['row_match'] = first['active_row'] == step['expected_row']
    if 'expected_selection' in step:
        # The mouse scope records the size requested by PlanMouseSelection.
        # Alt changes only the active row, so its plan has zero selected rows.
        sample['selection_sizes'] = [e['payload'].get('detail_a') for e in phases['grid_select.mouse.total']]
        sample['selection_match'] = sample['selection_sizes'] == [step['expected_selection']]
    if 'expected_drag' in step:
        sample['drag_events'] = [f"{e['payload']['phase'].split('.')[-1]}:{e['payload'].get('detail_a')}"
                                 for e in events if e['name'] == 'video_ui_duration' and
                                 e['payload']['phase'] in ('grid_select.mouse.preview', 'grid_select.mouse.commit')]
        sample['drag_match'] = sample['drag_events'] == [step['expected_drag']]
    if 'requested_pixels' in step:
        # Windows may clip the child scrollbar out of a full-width request.
        sample['actual_rects'] = first.get('rects')
    if 'surface' in step:
        full = [e['frame'] for e in reference if e['name'] == HOST and e['frame']['backend'] in PRESENTED]
        sample['reference'] = full
        sample['reference_backend_match'] = bool(grids and full and not sample['fallback_frames'] and
                                                 all(f['backend'] == requested for f in full))
    if action.startswith('video-'):
        sample['delivered'] = [e['payload']['frame'] for e in events if e['name'] == 'video_frame_delivered']
    return sample


def summarize_group(rows):
    action = rows[0]['action']
    # No artificial zero latency for a missing frame. A burst of four inputs
    # and one paint is a coalesced batch, not four independent latency samples.
    summary = {'windows': len(rows), 'inputs': sum(s['inputs'] for s in rows),
               'actual_backends': dict(Counter(f['backend'] for s in rows for f in s['frames'])),
               'fallback_frames': sum(s['fallback_frames'] for s in rows),
               'missing_renderer': sum(f['backend'] in RENDERERS.values() and 'renderer_pixels' not in f
                                       for s in rows for f in s['frames']),
               'column_widths': sum(s['column_widths'] for s in rows),
               'wrong_row': sum(s.get('row_match') is False for s in rows)}
    if 'expected_selection' in rows[0]:
        summary['wrong_selection'] = sum(not s['selection_match'] for s in rows)
    if action in SYNC:
        summary['missing_sync'] = sum(s['sync_events'] == 0 for s in rows)
        summary['multiple_sync'] = sum(s['sync_events'] > 1 for s in rows)
    for kind in ('grid', 'editor') if action in EDITOR_ACTIONS else ('grid',):
        key = kind + '_frames'
        summary[kind] = {'missing': sum(s[key] == 0 for s in rows),
                         'coalesced': sum(0 < s[key] < s['inputs'] for s in rows),
                         'extra': sum(max(0, s[key] - s['inputs']) for s in rows)}
    keys = ['host_ms', 'input_to_grid_ms', 'layout_queries', 'projected_rows', 'text_rows', 'pixels']
    if action in SYNC:
        keys += ['sync_ms', 'input_to_sync_ms']
    if action == 'metadata':
        keys += ['commit_ms', 'width_ms', 'width_projected', 'width_measures']
        summary['width_reasons'] = dict(Counter(s.get('width_reason', 'unknown') for s in rows))
        columns = sorted({name for s in rows for name in s.get('width_scans', {})})
        summary['width_scans'] = {name: distribution(s.get('width_scans', {}).get(name) for s in rows) for name in columns}
    if action in EDITOR_ACTIONS:
        keys += ['input_to_editor_ms', 'input_to_both_ms', 'editor_paint_ms', 'editbox_ms']
        summary['merged_updates'] = sum(s['metrics'].get('merged_updates', 0) for s in rows)
        summary['last_control'] = dict(Counter(s['last_control'] for s in rows if 'last_control' in s))
        summary['first_paint_technology'] = dict(Counter(s['editor']['technology'] for s in rows
                                                       if 'technology' in s.get('editor', {})))
        keys.extend(sorted({k for s in rows for k in s['metrics'] if k.startswith('paint_') or k in EDITOR_METRICS}))
    for name in ('renderer_pixels', 'renderer_rectangles', 'renderer_to_host_ms',
                 'message_roundtrip_ms', 'skia_pixels', 'skia_rectangles', 'wx_measures', 'stc_native_paint_ms',
                 'text_bytes', 'style_write_calls', 'spelling_indicator_calls', 'skia_to_host_ms', 'unattributed_ms',
                 *RENDERER_TIMINGS, *PAINT_TIMINGS, *PAINT_COUNTS, *CACHE_COUNTERS, *CACHE_GAUGES):
        if any(name in s['metrics'] for s in rows):
            keys.append(name)
    summary['metrics'] = {name: distribution(s['metrics'].get(name) for s in rows) for name in keys}
    for outcome in UNPRESENTED:
        key = outcome + '_attempts'
        costs = [a['host_ms'] for s in rows for a in s.get(key, ())]
        if costs:
            summary[key] = len(costs)
            summary['metrics'][outcome + '_attempt_ms'] = distribution(costs)
    phases = sorted({phase for s in rows for phase in s['phases']})
    if phases:
        summary['phases_ms'] = {p: distribution(t for s in rows for t in s['phases'].get(p, [])) for p in phases}
    ready = Counter(s['editor']['spell_ready'] for s in rows if 'spell_ready' in s.get('editor', {}))
    if ready:
        summary['first_paint_spell_ready'] = dict(ready)
    if 'requested_rects' in rows[0]:
        summary['requested_rects'] = rows[0]['requested_rects']
        summary['requested_pixels'] = rows[0]['requested_pixels']
        summary['actual_rects'] = dict(Counter(s['actual_rects'] for s in rows if s['actual_rects'] is not None))
    if action == 'video-seek':
        summary['delivered'] = [s['delivered'] for s in rows]
    return summary


def summarize(directory, include_samples):
    result = json.loads((directory / 'result.json').read_text(encoding='utf-8-sig'))
    if (result.get('scenario') or '').lower() == 'metadata' and result['status'] != 'passed':
        raise ValueError(f"{directory}: rejected metadata run: {result.get('error', result['status'])}")
    steps = json.loads((directory / 'steps.json').read_text(encoding='utf-8-sig'))
    if not result.get('scenario') or not steps or len(steps) != result['steps']:
        raise ValueError(f'{directory}: missing or incomplete grid scenario; inspect result.json')
    events = read_trace(directory)
    times = [event_time_ns(e) for e in events]
    timed = any('start_ns' in fields(e) for e in events if e['name'] == STC)

    def window(start, end):
        return [e for e in events[bisect_left(times, start):bisect_left(times, end)]
                if e['name'] != HOST or grid_start_ns(e) >= start]

    samples = []
    groups = defaultdict(list)
    last = 0
    for step in steps:
        start, end = step['start_ns'], step['end_ns']
        if not last <= start < end:
            raise ValueError(f"{directory}: overlapping or reversed step {step['step']}")
        surface = step.get('surface')
        reference = window(surface['full_start_ns'], surface['full_end_ns']) if surface else []
        last = surface['full_end_ns'] if surface else end
        sample = pair(step, window(start, end), reference, result['backend_requested'], timed)
        if sample['action'] == 'metadata' and (sample['inputs'] != 1 or sample['sync_events'] != 1):
            raise ValueError(f"{directory}: metadata step {step['step']} has {sample['inputs']} inputs and "
                             f"{sample['sync_events']} commits, expected one of each")
        groups[sample['group']].append(sample)
        samples.append(sample)
    if not any(e['name'] == HOST for e in events):
        raise ValueError(f'{directory}: no grid frame logs in this trace')
    run = {'directory': str(directory), 'probe_status': result['status'],
           'environment': {k: result[k] for k in ('checkout', 'executable', 'executable_version', 'executable_sha256',
                                                 'trace_categories', 'dpi', 'window', 'grid')},
           'input': {k: result[k] for k in ('scenario', 'backend_requested', 'text_case', 'fixture_sha256', 'row_count',
                                           'steps', 'interval_ms')},
           'groups': {key: summarize_group(rows) for key, rows in groups.items()}}
    if 'repeat_grid_text' in result:
        run['input']['repeat_grid_text'] = result['repeat_grid_text']
    if result.get('error'):
        run['probe_error'] = result['error']
    if result['scenario'].lower() == 'metadata':
        run['input']['columns'] = result['grid']['columns']
    if result['scenario'].lower() == 'click':
        run['input']['click_gap'] = steps[0]['expected_row']
    if result['scenario'].lower() == 'type':
        run['input']['keys'] = ''.join(s['char'] for s in steps)
    # Preserve incomplete windows in the report. A trace with only startup
    # paints must never look like an accepted measurement.
    errors = run['validation_errors'] = []
    if not any(s['grid_frames'] for s in samples):
        errors.append('No grid paints in any input window')
    for s in samples:
        if s['action'] == 'metadata':
            if s.get('visible_columns') != run['input']['columns']:
                errors.append(f"Step {s['step']}: missing or unexpected visible columns")
            if s.get('reference_widths_match') is False:
                errors.append(f"Step {s['step']}: missing or mismatched full width reference")
        if s.get('row_match') is False:
            errors.append(f"Step {s['step']} {s['action']}: expected active row {s['expected_row']}, got {s['metrics']['active_row']}")
        if s.get('drag_match') is False:
            errors.append(f"Step {s['step']} {s['action']}: expected {s['expected_drag']}, got {s['drag_events']}")
        if s.get('selection_match') is False:
            errors.append(f"Step {s['step']} {s['action']}: expected selection size {s['expected_selection']}, got {s['selection_sizes']}")
        if s['action'] == 'video-seek' and not s['delivered']:
            errors.append(f"No video frame delivered for step {s['step']}")
    env = run['environment']
    env['build_config'] = result.get('build_config')
    env['build_config_source'] = result.get('build_config_source')
    env['renderer'] = [e['payload']['message'] for e in events if e['name'] == 'subtitle/grid/renderer']
    env['dwrite'] = [e['payload']['message'] for e in events
                     if e['name'] in ('subtitle/grid/dwrite', 'subtitle/grid/dwrite_font')]
    env['detailed_grid_paint'] = any('format_calls' in e.get('frame', {}) for e in events)
    env['editor_technology'] = [fields(e) for e in events if e['name'] == 'subtitle/editbox/stc_technology']
    # Preserve dictionary evidence only when reading pre-retirement traces.
    if 'dictionary_requested' in result:
        env['dictionary_requested'] = result['dictionary_requested']
    loads = [e['payload']['message'] for e in events if e['name'] == 'dictionary/load']
    if loads:
        env['dictionary_log'] = loads
    ready = {int(data['spell_ready']) for e in events if e['name'] == STC
             for data in [fields(e)] if 'spell_ready' in data}
    if ready:
        env['spell_ready'] = sorted(ready)
    checks = [s for s in samples if 'surface' in s]
    if checks:
        run['pixels'] = {'checks': len(checks), 'different_pixels': sum(s['surface']['different_pixels'] for s in checks),
                         'mismatches': [s['surface']['label'] for s in checks if s['surface']['different_pixels']],
                         'unchanged': [s['surface']['label'] for s in checks if s['surface'].get('changed_pixels') == 0],
                         'unconfirmed_backend': [s['surface']['label'] for s in checks if not s['reference_backend_match']]}
        if run['pixels']['unconfirmed_backend']:
            errors.append('Unconfirmed same-backend comparison: ' + ', '.join(run['pixels']['unconfirmed_backend']))
    if include_samples:
        run['samples'] = samples
        warmup = result.get('warmup_start_ns')
        run['pre_input_frames'] = [dict(e['frame'], complete_ns=event_time_ns(e),
                                        warmup=event_time_ns(e) >= warmup if warmup else None)
                                   for e in window(0, steps[0]['start_ns']) if e['name'] == HOST]
        run['width_passes'] = [dict(fields(e), complete_ns=e['t_monotonic_ns']) for e in events
                               if e['name'] == 'subtitle/grid/widths']
    return run


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('directories', type=Path, nargs='+')
    parser.add_argument('--samples', action='store_true', help='Include input windows and matched frame details')
    parser.add_argument('-o', '--output', type=Path, help='Write JSON to this file instead of stdout')
    args = parser.parse_args()
    runs = [summarize(path, args.samples) for path in args.directories]
    text = json.dumps({'percentiles': 'nearest-rank', 'runs': runs}, indent=2, allow_nan=False) + '\n'
    if args.output:
        args.output.write_text(text, encoding='utf-8')
    else:
        sys.stdout.write(text)
    return int(any(r['probe_status'] != 'passed' or r['validation_errors'] for r in runs))


if __name__ == '__main__':
    sys.exit(main())
