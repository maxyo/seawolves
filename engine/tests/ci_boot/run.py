#!/usr/bin/env python3
"""The boot stage (tools/ci/boot_stage.py) passes only on a fresh, complete sweep report of one session; a missing scene, a
nonzero exit or an exceeded budget fails it. Its memory part (tools/ci/memory_stage.py) fails on a place over the limit
and never passes a game it did not run."""

import contextlib
import importlib.util
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

root = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('boot_stage', root / 'tools/ci/boot_stage.py')
boot = importlib.util.module_from_spec(spec)
spec.loader.exec_module(boot)
sys.path.insert(0, str(root / 'tools/ci'))
import memory_stage  # noqa: E402


class Boot(unittest.TestCase):
    def run_boot(self, report, code=0, timeout=False, stale=False):
        with tempfile.TemporaryDirectory() as temp:
            temp = Path(temp)
            (temp / 'engine').touch()
            (temp / 'save').touch()
            lib = temp / 'usr/lib'
            lib.mkdir(parents=True)
            for name in ('libdlfaker.so', 'libvglfaker.so'):
                (lib / name).touch()
            out = temp / 'out'
            out.mkdir()
            if stale:
                (out / 'report.json').write_text(json.dumps(COMPLETE))
            process = Mock(pid=123)
            process.wait.side_effect = [subprocess.TimeoutExpired('sweep', 1), 0] if timeout else [code]

            def launch(command, **kwargs):
                self.assertIn('--single-session', command)
                self.assertEqual(command[command.index('--jobs') + 1], '1')
                self.assertEqual(command[command.index('--only') + 1 : command.index('--jobs')], list(boot.SCENES))
                self.assertFalse((out / 'report.json').exists(), 'stale report was reused')
                if report is not None:
                    (out / 'report.json').write_text(json.dumps(report))
                return process

            argv = [
                'boot_stage.py',
                '--no-build',
                '--build',
                str(temp),
                '--out',
                str(out),
                '--game',
                str(temp),
                '--save',
                str(temp / 'save'),
                '--budget',
                '1',
            ]
            with (
                patch.object(sys, 'argv', argv),
                patch.dict('os.environ', {'STORM_VIRTUALGL': str(temp)}),
                patch.object(boot.subprocess, 'Popen', side_effect=launch) as popen,
                patch.object(boot.os, 'killpg') as kill,
                contextlib.redirect_stdout(io.StringIO()),
            ):
                try:
                    boot.main()
                finally:
                    self.assertEqual(popen.call_count, 1)
                    if timeout:
                        kill.assert_called_once_with(123, boot.signal.SIGTERM)

    def test_complete(self):
        self.run_boot(COMPLETE)

    def test_no_report_even_with_stale_success(self):
        with self.assertRaisesRegex(SystemExit, 'no report'):
            self.run_boot(None, stale=True)

    def test_missing_scene(self):
        with self.assertRaisesRegex(SystemExit, 'required scenes'):
            self.run_boot({'scenes': {'menu:main': ENTRY}, 'meta': COMPLETE['meta']})

    def test_session_count_required(self):
        for count in (None, 0, 2):
            with self.subTest(count=count), self.assertRaisesRegex(SystemExit, 'exactly one engine session'):
                self.run_boot({**COMPLETE, 'meta': {'engine_sessions': count}})

    def test_nonzero_exit(self):
        with self.assertRaisesRegex(SystemExit, 'exit 1'):
            self.run_boot(COMPLETE, code=1)

    def test_budget(self):
        with self.assertRaisesRegex(SystemExit, 'time budget'):
            self.run_boot(None, timeout=True)


class Memory(unittest.TestCase):
    def run_stage(self, games, entry=None, code=0):
        """The stage's output; `entry`: what the sweep reports of each place."""
        with tempfile.TemporaryDirectory() as temp:
            environment = {variable: temp if variable in games else '' for variable, _ in memory_stage.PLACES}

            def sweep(command, budget, env):
                place = command[command.index('--only') + 1]
                self.assertEqual(command[command.index('--memory-limit') + 1], memory_stage.limit(memory_stage.DEVICES['12gb']))
                out = command[command.index('--out') + 1]
                if entry:
                    (out / 'report.json').write_text(json.dumps({'scenes': {place: entry}}))
                return code

            said = io.StringIO()
            with (
                patch.object(sys, 'argv', ['memory_stage.py', '--no-build', '--out', temp]),
                patch.dict('os.environ', environment),
                patch.object(memory_stage.boot_stage, 'run_sweep', side_effect=sweep),
                contextlib.redirect_stdout(said),
            ):
                memory_stage.main()
            return said.getvalue()

    def test_within(self):
        said = self.run_stage(['STORM_GAME_DIR', 'STORM_CL_GAME_DIR'], {**ENTRY, 'load_memory_mb': 3000})
        self.assertIn('BasTer_town 3000 MB', said)
        self.assertNotIn('NOT_RUN', said)

    def test_over(self):
        over = {'status': 'fail', 'reasons': ['memory: over'], 'load_memory_mb': 9000}
        with self.assertRaisesRegex(SystemExit, 'FAILED.*memory: over'):
            self.run_stage(['STORM_CL_GAME_DIR'], over, code=1)

    def test_place_not_reached(self):
        with self.assertRaisesRegex(SystemExit, 'not reached'):
            self.run_stage(['STORM_CL_GAME_DIR'])

    def test_game_not_set(self):
        said = self.run_stage(['STORM_GAME_DIR'], {**ENTRY, 'load_memory_mb': 1000})
        self.assertIn('NOT_RUN memory:loc:BasTer_town', said)
        with self.assertRaises(SystemExit) as stopped:
            self.run_stage([])
        self.assertEqual(stopped.exception.code, 77)


ENTRY = dict(status='pass', reasons=[])
COMPLETE = {
    'meta': {'engine_sessions': 1},
    'scenes': {name: ENTRY for name in ('menu:main', 'save:boot', *boot.SCENES)},
}
if __name__ == '__main__':
    unittest.main()
