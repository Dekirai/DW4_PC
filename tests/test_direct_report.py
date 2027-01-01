"""Checks the local, counter-only report on synthetic game logs."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

SCRIPT = Path(__file__).resolve().parents[1] / 'scripts' / 'direct_report.ps1'
POWERSHELL = shutil.which('powershell.exe') or shutil.which('pwsh')
HEADER = '---- online session: game test, protocol 67, server 192.0.2.1, account private'
DIRECT = ('direct v1 enabled=1 rollback=1 players=2 cookie=1 pairs=1 active=1 '
          'sent=600 received=590 used=400 confirmed=599')
RELAY = ('direct v1 enabled=1 rollback=1 players=2 cookie=1 pairs=1 active=0 '
         'sent=0 received=0 used=0 confirmed=592')


@unittest.skipUnless(POWERSHELL, 'requires PowerShell')
class DirectReportTests(unittest.TestCase):
    def report(self, *lines):
        with tempfile.TemporaryDirectory() as folder:
            log = Path(folder) / 'private.log'
            log.write_text(''.join(f'2026-12-01 10:11:12.345 {line}\n' for line in lines), encoding='utf-8')
            run = subprocess.run([POWERSHELL, '-NoProfile', '-NonInteractive', '-File', str(SCRIPT),
                                  '-LogPath', str(log)], capture_output=True, timeout=30)
        self.assertEqual(run.returncode, 0, run.stderr)
        for private in (b'private', b'192.0.2.1', b'2001:db8', b'2026-12', b'token', b'online session'):
            self.assertNotIn(private, run.stdout)
        return json.loads(run.stdout)

    def test_strictly_numeric_and_current_session_only(self):
        report = self.report(*([RELAY] * 8), HEADER, *([DIRECT] * 4),
                             'token private', DIRECT + ' 2001:db8::1', DIRECT.replace('600', '192.0.2.1'))
        self.assertEqual(report, {
            'result': 'direct', 'windows': 4, 'enabledWindows': 4, 'cookieWindows': 4,
            'pairedWindows': 4, 'activeWindows': 4, 'directWindows': 4, 'padsSent': 2400,
            'padsReceived': 2360, 'predictionsUsingPads': 1600, 'confirmedSamples': 2396,
        })

    def test_blocked_and_limit(self):
        report = self.report(HEADER, *([DIRECT] * 5), *([RELAY] * 7))
        self.assertEqual(report['result'], 'relay')
        self.assertEqual(report['windows'], 6)
        self.assertEqual(report['padsReceived'], 0)
        self.assertGreater(report['confirmedSamples'], 0)

    def test_changed_settings_and_guests(self):
        self.assertEqual(self.report(*([DIRECT] * 4), RELAY)['result'], 'mixed')
        off = RELAY.replace('enabled=1', 'enabled=0')
        self.assertEqual(self.report(*([off] * 5))['result'], 'disabled-or-mixed-settings')
        extra = DIRECT.replace('players=2', 'players=3')
        self.assertEqual(self.report(*([DIRECT] * 4), extra, DIRECT)['result'], 'insufficient')


if __name__ == '__main__':
    unittest.main()
