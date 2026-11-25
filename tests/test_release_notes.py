"""The release notes' first line (scripts/release_notes.ps1, docs/RELEASE.md 2) on made-up notes.

docs/changelog/<release>.txt starts with "Changelog (<date>) - DW4_PC <release>"; the release run writes the day of the
run into it (the draft's date, or the placeholder dd.mm.yyyy, is never what players read). Runs Windows PowerShell
(skipped without it).
"""
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NOTES = os.path.join(ROOT, 'scripts', 'release_notes.ps1')
RELEASE = os.path.join(ROOT, 'scripts', 'release.ps1')
POWERSHELL = shutil.which('powershell.exe') or shutil.which('powershell')

BODY = '\nThe game\'s own version is 0.47.0.\n\n* Android: the first release.\n  (a second line)\n'


@unittest.skipUnless(os.name == 'nt' and POWERSHELL, 'needs Windows PowerShell')
class ReleaseNotesTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.mkdtemp(prefix='dw4_release_notes_')

    def tearDown(self):
        shutil.rmtree(self.folder, ignore_errors=True)

    def run_notes(self, text, release='0.2.2', date='2026-11-27'):
        """Set-ChangelogDate of text (written as UTF-8 bytes); returns (ok, the result's lines or the error)."""
        path = os.path.join(self.folder, 'notes.txt')
        with open(path, 'wb') as out:
            out.write(text.encode('utf-8'))
        script = (". '%s'\n"
                  "$problem = Get-ChangelogHeadProblem (Get-Content -Raw -Encoding UTF8 -LiteralPath '%s') '%s'\n"
                  "if ($problem) { 'PROBLEM ' + $problem; exit 0 }\n"
                  "$t = Set-ChangelogDate ((Get-Content -Raw -Encoding UTF8 -LiteralPath '%s').TrimEnd()) '%s' ([datetime]'%s')\n"
                  "[Console]::OutputEncoding = [Text.Encoding]::UTF8\n"
                  "'CRLF ' + ($t.Split([char]10).Count - 1) + ' ' + ($t.Split([char]13).Count - 1)\n"
                  "$t\n" % (NOTES.replace("'", "''"), path, release, path, release, date))
        result = subprocess.run([POWERSHELL, '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-Command', '-'],
                                input=script.encode('utf-8'), capture_output=True, timeout=120)
        self.assertEqual(result.returncode, 0, result.stderr.decode('utf-8', 'replace'))
        lines = result.stdout.decode('utf-8', 'replace').splitlines()
        if lines and lines[0].startswith('PROBLEM '):
            return False, lines[0]
        return True, lines

    def test_the_placeholder_gets_the_run_date(self):
        ok, lines = self.run_notes('Changelog (dd.mm.yyyy) - DW4_PC 0.2.2' + BODY)
        self.assertTrue(ok, lines)
        self.assertEqual(lines[1], 'Changelog (27.11.2026) - DW4_PC 0.2.2')
        self.assertIn("The game's own version is 0.47.0.", lines)
        self.assertIn('  (a second line)', lines)

    def test_a_draft_date_is_replaced(self):
        ok, lines = self.run_notes('Changelog (20.11.2026) - DW4_PC 0.2.2' + BODY)
        self.assertTrue(ok, lines)
        self.assertEqual(lines[1], 'Changelog (27.11.2026) - DW4_PC 0.2.2')
        self.assertNotIn('20.11.2026', '\n'.join(lines))

    def test_every_other_line_stays_and_the_line_ends_are_crlf(self):
        text = 'Changelog (dd.mm.yyyy) - DW4_PC 0.2.2' + BODY
        ok, lines = self.run_notes(text)
        self.assertTrue(ok, lines)
        body = text.rstrip('\n').split('\n')[1:]
        self.assertEqual(lines[2:], body)
        # (CRLF n m: as many CR as LF in the result: CRLF throughout.)
        crlf = lines[0].split()
        self.assertEqual(crlf[1], crlf[2])
        self.assertEqual(int(crlf[1]), len(body))

    def test_a_byte_order_mark_and_lf_or_crlf_input(self):
        ok, lines = self.run_notes('﻿Changelog (dd.mm.yyyy) - DW4_PC 0.2.2\r\n\r\n* one\r\n')
        self.assertTrue(ok, lines)
        self.assertEqual(lines[1], 'Changelog (27.11.2026) - DW4_PC 0.2.2')
        self.assertEqual(lines[2:], ['', '* one'])

    def test_another_release_is_refused(self):
        ok, line = self.run_notes('Changelog (dd.mm.yyyy) - DW4_PC 0.2.1' + BODY)
        self.assertFalse(ok)
        self.assertIn('DW4_PC 0.2.2', line)

    def test_a_first_line_of_another_form_is_refused(self):
        for first in ('DW4_PC 0.2.2', 'Changelog - DW4_PC 0.2.2', 'changelog (dd.mm.yyyy) - DW4_PC 0.2.2',
                      'Changelog (dd.mm.yyyy) - DW4_PC 0.2.2 (game 0.47.0)', ''):
            ok, line = self.run_notes(first + BODY)
            self.assertFalse(ok, first)
            self.assertIn('first line', line)

    def test_the_release_script_uses_it(self):
        with open(RELEASE, encoding='utf-8') as f:
            text = f.read()
        self.assertIn("release_notes.ps1", text)
        self.assertIn('Set-ChangelogDate', text)
        self.assertIn('Get-ChangelogHeadProblem', text)

    def test_the_committed_draft_has_the_form(self):
        folder = os.path.join(ROOT, 'docs', 'changelog')
        drafts = [name for name in os.listdir(folder) if name.endswith('.txt')] if os.path.isdir(folder) else []
        for name in drafts:
            with open(os.path.join(folder, name), encoding='utf-8-sig') as f:
                first = f.readline().rstrip('\r\n')
            release = name[:-4]
            self.assertRegex(first, r'^Changelog \([^()]*\) - DW4_PC ' + release.replace('.', r'\.') + '$', name)


if __name__ == '__main__':
    unittest.main()
