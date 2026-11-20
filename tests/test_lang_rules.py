"""The release's rule for a language pack's game.tsv (scripts/lang_rules.ps1, docs/L10N.md 2) on made-up files.

A package carries lang/<code>/game.tsv only as the committed DW4_PC fan translation in the shipped form: no English
column, no notes, no comment after the header row, the committed bytes. Runs Windows PowerShell (skipped without it).
"""
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RULES = os.path.join(ROOT, 'scripts', 'lang_rules.ps1')
POWERSHELL = shutil.which('powershell.exe') or shutil.which('powershell')

SHIPPED = (
    '# DW4_PC test fan translation\n'
    '# revision=0123abcd\n'
    'id\tenglish_hash\ttranslation\tflags\n'
    '\t28186fe612051fb5\tHierbleiben.\t\n'
    'stag0001/msg01\t28186fe612051fb5\tBleib hier!\tsqueeze=0.95\n'
    'db:item:12:NAME\t04444a56805eb7c8\tSchwert\t\n'
)


@unittest.skipUnless(os.name == 'nt' and POWERSHELL, 'needs Windows PowerShell')
class LangRulesTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.mkdtemp(prefix='dw4_lang_rules_')

    def tearDown(self):
        shutil.rmtree(self.folder, ignore_errors=True)

    def write(self, name, text):
        path = os.path.join(self.folder, name)
        with open(path, 'wb') as out:
            out.write(text.encode('utf-8'))
        return path

    def run_rule(self, command):
        script = ". '%s'\n%s\n" % (RULES.replace("'", "''"), command)
        result = subprocess.run([POWERSHELL, '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-Command', '-'],
                                input=script.encode('utf-8'), capture_output=True, timeout=120)
        self.assertEqual(result.returncode, 0, result.stderr.decode('utf-8', 'replace'))
        return [line for line in result.stdout.decode('utf-8', 'replace').splitlines() if line.strip()]

    def problems(self, packaged, committed=None):
        """Test-PackagedCatalog's problems of a packaged file against the committed one (the same text by default)."""
        packaged_path = self.write('packaged.tsv', packaged)
        committed_path = self.write('committed.tsv', packaged if committed is None else committed)
        return self.run_rule(
            "$p = @(Test-PackagedCatalog ([IO.File]::ReadAllBytes('%s')) ([IO.File]::ReadAllBytes('%s')) 'lang/de/game.tsv')\n"
            "$p | ForEach-Object { 'PROBLEM ' + $_ }\n'COUNT ' + $p.Count" % (packaged_path, committed_path))

    def assert_refused(self, lines, words):
        self.assertNotIn('COUNT 0', lines, 'the rule passed a file it must refuse')
        self.assertTrue(any(words in line for line in lines), '%r not in %r' % (words, lines))

    def test_shipped_form_passes(self):
        self.assertEqual(self.problems(SHIPPED), ['COUNT 0'])

    def test_full_form_with_an_english_column_is_refused(self):
        full = ('# DW4_PC test fan translation\n'
                'id\tenglish\ttranslation\tflags\tnotes\n'
                '\tStay here.\tHierbleiben.\t\tnote\n')
        self.assert_refused(self.problems(full), 'English column')

    def test_an_official_import_is_refused(self):
        # (ps2_pal_import.py's output: the full form with its notes; the first line is not the fan translation's.)
        official = ('# official text imported from a PS2 PAL disc\n'
                    'id\tenglish\ttranslation\tflags\tnotes\n'
                    '\tStay here.\tBleib hier.\t\tps2 exact\n')
        lines = self.problems(official)
        self.assert_refused(lines, 'DW4_PC fan translation')
        self.assert_refused(lines, 'English column')

    def test_a_notes_column_is_refused(self):
        self.assert_refused(self.problems(SHIPPED + '\t04444a56805eb7c8\tText\t\tStay here.\n'), 'more than four columns')

    def test_a_row_without_a_hash_is_refused(self):
        self.assert_refused(self.problems(SHIPPED + '\tStay here.\tHier\t\n'), 'english_hash')
        self.assert_refused(self.problems(SHIPPED + '\t28186FE612051FB5\tHier\t\n'), 'english_hash')

    def test_a_comment_after_the_header_is_refused(self):
        self.assert_refused(self.problems(SHIPPED + '# Stay here.\n'), 'comment after the header row')

    def test_other_flags_and_ids_are_refused(self):
        self.assert_refused(self.problems(SHIPPED + '\t28186fe612051fb6\tHier\tfuzzy\n'), 'flags')
        self.assert_refused(self.problems(SHIPPED + 'not an id\t28186fe612051fb6\tHier\t\n'), 'id')

    def test_another_file_than_the_committed_one_is_refused(self):
        other = SHIPPED.replace('Hierbleiben.', 'Hier bleiben.')
        self.assert_refused(self.problems(other, committed=SHIPPED), 'not the committed data/lang file')

    def test_crlf_and_a_bom_are_read(self):
        self.assertEqual(self.problems('﻿' + SHIPPED.replace('\n', '\r\n')), ['COUNT 0'])

    def test_shipped_header(self):
        shipped = self.write('a.tsv', SHIPPED)
        full = self.write('b.tsv', 'id\tenglish\ttranslation\n\tA\tB\n')
        self.assertEqual(self.run_rule("Test-ShippedHeader ([IO.File]::ReadAllBytes('%s'))\n"
                                       "Test-ShippedHeader ([IO.File]::ReadAllBytes('%s'))" % (shipped, full)), ['True', 'False'])

    def test_the_committed_fan_translation_passes(self):
        path = os.path.join(ROOT, 'data', 'lang', 'de', 'game.tsv')
        self.assertTrue(os.path.isfile(path), 'data/lang/de/game.tsv is committed')
        lines = self.run_rule("$p = @(Get-ShippedCatalogProblems ([IO.File]::ReadAllBytes('%s')) 'game.tsv')\n"
                              "$p | Select-Object -First 5 | ForEach-Object { 'PROBLEM ' + $_ }\n'COUNT ' + $p.Count" % path)
        self.assertEqual(lines, ['COUNT 0'])

    def map_problems(self, packaged, committed=None):
        """Test-PackagedPalMap's problems (the PAL import's map, docs/L10N_PS2.md 8)."""
        packaged_path = self.write('pal_map.tsv', packaged)
        committed_path = self.write('pal_map_committed.tsv', packaged if committed is None else committed)
        return self.run_rule(
            "$p = @(Test-PackagedPalMap ([IO.File]::ReadAllBytes('%s')) ([IO.File]::ReadAllBytes('%s')) 'lang/pal_map.tsv')\n"
            "$p | ForEach-Object { 'PROBLEM ' + $_ }\n'COUNT ' + $p.Count" % (packaged_path, committed_path))

    def test_the_pal_map(self):
        good = ('# map\nrevision\tabc123\ndisc\tSLES_534.05\ndbstage\tdng101b1\nfan\tde\t' + '0' * 64 + '\n'
                'language\tde\tde-pal\tDeutsch (PAL)\tger\t2\t' + '1' * 64 + '\n'
                'language\tes\tes-pal\tEspañol (PAL)\tspn\t0\t' + '2' * 64 + '\n'
                'row\tlang\tid\tenglish_hash\tsource\tbase_hash\tedits\tflags\tresult_hash\tps2_english_hash\n'
                'row\tde\t\t0123456789abcdef\tdng101b1/mswk62009\t-\t\t\t89abcdef01234567\t=\n'
                'row\tde\tstag01/mswk1\t0123456789abcdef\tdb:pcTech:60:TXT\t0123456789abcdef\t18,1,wb 27,4,ws\tsqueeze=0.95\t89abcdef01234567\t-\n'
                'row\tde\t\tfedcba9876543210\tfan\t0123456789abcdef\t0,14,d0.19@db:abChip:45:TXT,ws\t\t89abcdef01234567\t-\n')
        self.assertEqual(self.map_problems(good), ['COUNT 0'])
        for bad in ('row\tde\t\t0123456789abcdef\tGleiche Worte\t-\t\t\t89abcdef01234567\t=\n',
                    'row\tde\t\t0123456789abcdef\tfan\t-\t0,3,wHallo\t\t89abcdef01234567\t-\n',
                    'note\tSchlichte Zeile\n'):
            self.assert_refused(self.map_problems(good + bad), 'not a line of the PAL map')
        self.assert_refused(self.map_problems(good, good.replace('abc123', 'abc124')), 'not the committed')

    def test_the_committed_pal_map_passes(self):
        path = os.path.join(ROOT, 'data', 'lang', 'pal_map.tsv')
        self.assertTrue(os.path.isfile(path), 'data/lang/pal_map.tsv is committed')
        lines = self.run_rule("$b = [IO.File]::ReadAllBytes('%s')\n$p = @(Test-PackagedPalMap $b $b 'pal_map.tsv')\n"
                              "$p | Select-Object -First 5 | ForEach-Object { 'PROBLEM ' + $_ }\n'COUNT ' + $p.Count" % path)
        self.assertEqual(lines, ['COUNT 0'])


if __name__ == '__main__':
    unittest.main()
