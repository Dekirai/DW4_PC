"""The release notes' first line (scripts/release_notes.ps1, docs/RELEASE.md 2) on made-up notes.

docs/changelog/<release>.txt starts with "Changelog (<date>) - DW4_PC <release>"; the release run writes the day of the
run into it (the draft's date, or the placeholder dd.mm.yyyy, is never what players read). Also release.ps1's choice of
the previous release on made-up dist/release folders: a release that was never published (0.2.2's signed draft) is
never the previous one, and a run without the last published release's manifest.json, or whose versionCode is not above
that one's, fails; and its SHA256SUMS.txt on made-up packages: every line checkable beside them. The whole preflight:
test_release_run.py. Runs Windows
PowerShell (skipped without it).
"""
import hashlib
import json
import os
import re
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

    def run_powershell(self, script):
        """The output lines of a PowerShell script (its standard input), which must end with DONE."""
        result = subprocess.run([POWERSHELL, '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-Command', '-'],
                                input=script.encode('utf-8'), capture_output=True, timeout=120)
        self.assertEqual(result.returncode, 0, result.stderr.decode('utf-8', 'replace'))
        lines = result.stdout.decode('utf-8', 'replace').splitlines()
        self.assertNotIn('NO SNIPPET', lines)
        self.assertIn('DONE', lines, result.stderr.decode('utf-8', 'replace'))
        return lines

    def pick_previous(self, manifests, release, notes=(), previous_manifest=None, test_sign=False, test_signed=False,
                      manifest_format='dw4pc-release/2', version_code=90090900, version_codes=None):
        """release.ps1's lines from "$previous = $null" to its "previous release" check on a made-up checkout: a
        dist/release with these (version, online protocol) manifests (none: no such folder) and docs/changelog with these
        (release, second line) notes. The run uses version_code. Manifests use version_codes or default to 480000. Returns
        the previous release's version or 'none', the protocol taken as the previous one, the skipped drafts and the failed
        checks."""
        repo = tempfile.mkdtemp(prefix='repo', dir=self.folder)
        base = os.path.join(repo, 'dist', 'release')
        for version, online in manifests:
            os.makedirs(os.path.join(base, version))
            with open(os.path.join(base, version, 'manifest.json'), 'w', encoding='utf-8') as out:
                json.dump({'format': manifest_format, 'version': version, 'test_signed': test_signed, 'commit': '0' * 40,
                           'protocol': {'online': online}, 'android': {'versionCode': (version_codes or {}).get(version, 480000)}}, out)
        os.makedirs(os.path.join(repo, 'docs', 'changelog'))
        for name, second in notes:
            with open(os.path.join(repo, 'docs', 'changelog', name + '.txt'), 'w', encoding='utf-8') as out:
                out.write('Changelog (dd.mm.yyyy) - DW4_PC %s\n%s\n\n* one\n' % (name, second))
        chosen = os.path.join(base, previous_manifest, 'manifest.json') if previous_manifest else ''
        lines = self.run_powershell('\n'.join([
            "$ErrorActionPreference = 'Stop'",
            ". '%s'" % NOTES.replace("'", "''"),
            '$checks = @()',
            'function Add-Check($Name, $Ok, $Detail) { if (-not $Ok) { $script:checks += "$Name`: $Detail" } }',
            "$text = Get-Content -Raw -LiteralPath '%s'" % RELEASE.replace("'", "''"),
            "$start = $text.IndexOf('$previous = $null')",
            "$end = $text.IndexOf([char]10, $text.IndexOf(\"Add-Check 'previous release'\"))",
            "if ($start -lt 0 -or $end -lt $start) { 'NO SNIPPET'; exit 0 }",
            "$repoRoot = '%s'; $releaseBase = '%s'" % (repo.replace("'", "''"), base.replace("'", "''")),
            "$release = '%s'; $Build = 0; $TestSign = $%s; $protocol = 99" % (release, 'true' if test_sign else 'false'),
            "$version = '9.9.9'; $versionCode = %d; $PreviousManifest = '%s'" % (version_code, chosen.replace("'", "''")),
            '. ([scriptblock]::Create($text.Substring($start, $end - $start)))',
            "'PREVIOUS ' + $(if ($previous) { $previous.version } else { 'none' })",
            "'PROTOCOL ' + $previousProtocolValue",
            "'SKIPPED ' + ($skippedDrafts -join ',')",
            "foreach ($c in $checks) { 'CHECK ' + $c }",
            "'DONE'", '']))
        values = dict((line + ' ').split(' ', 1) for line in lines if not line.startswith('CHECK '))
        return (values['PREVIOUS'].strip(), int(values['PROTOCOL']), values['SKIPPED'].strip(),
                [line[len('CHECK '):] for line in lines if line.startswith('CHECK ')])

    DRAFT_022 = ('0.2.2', 'NEVER RELEASED: skipped.')

    def test_the_unpublished_draft_is_never_the_previous_release(self):
        # A checkout that keeps the signed 0.2.2 draft's folder: no previous release, and so no release run.
        previous, protocol, skipped, failed = self.pick_previous([('0.2.2', 51)], '0.2.3', [self.DRAFT_022])
        self.assertEqual((previous, protocol, skipped), ('none', 0, '0.2.2'))
        self.assertEqual(len(failed), 1, failed)
        self.assertIn('needs the manifest.json of the last published release', failed[0])

    def test_the_last_published_release_below_the_draft_is_taken(self):
        self.assertEqual(self.pick_previous([('0.2.1', 50), ('0.2.2', 51)], '0.2.3', [('0.2.1', ''), self.DRAFT_022]),
                         ('0.2.1', 50, '0.2.2', []))

    def test_050_compares_with_the_published_040(self):
        releases = [('0.3.3', 61), ('0.4.0', 63)]
        notes = [('0.3.3', ''), ('0.4.0', '')]
        codes = {'0.3.3': 560200, '0.4.0': 570000}
        for named in (None, '0.4.0'):
            with self.subTest(previous_manifest=named):
                result = self.pick_previous(releases, '0.5.0', notes, previous_manifest=named,
                                            manifest_format='dw4pc-release/3', version_code=580000, version_codes=codes)
                self.assertEqual(result, ('0.4.0', 63, '', []))
        # Players can also update from 0.3.3. The release comparison must still use 0.4.0.
        for available, named in ((releases[:1], None), (releases, '0.3.3')):
            with self.subTest(previous_manifest=named):
                failed = self.pick_previous(available, '0.5.0', notes, previous_manifest=named,
                                            manifest_format='dw4pc-release/3', version_code=580000, version_codes=codes)[3]
                self.assertEqual(len(failed), 1, failed)
                self.assertIn('not release 0.4.0', failed[0])

    def test_a_later_release_takes_0_2_3(self):
        self.assertEqual(self.pick_previous([('0.2.2', 51), ('0.2.3', 52)], '0.2.4', [self.DRAFT_022, ('0.2.3', '')]),
                         ('0.2.3', 52, '0.2.2', []))

    def test_the_draft_named_by_hand_is_refused(self):
        previous, _, _, failed = self.pick_previous([('0.2.2', 51)], '0.2.3', [self.DRAFT_022], previous_manifest='0.2.2')
        self.assertEqual(previous, '0.2.2')
        self.assertEqual(len(failed), 1)
        self.assertIn('never published', failed[0])

    def test_a_run_without_the_previous_manifest_fails(self):
        # The worktree of a release branch has no dist/release of its own. The run took that for "no previous release" and
        # would have called the online protocol a changed one.
        for notes, asked in (([('0.2.9', ''), ('0.2.10', '')], 'release 0.2.10'), ([], 'the last published release')):
            previous, _, _, failed = self.pick_previous([], '0.3.0', notes)
            self.assertEqual(previous, 'none')
            self.assertEqual(len(failed), 1, failed)
            self.assertIn(asked, failed[0])
            self.assertIn('-PreviousManifest', failed[0])

    def test_an_older_manifest_is_not_the_previous_release(self):
        # (The copy of the release before the last one, left in the checkout or named by hand.)
        for named in (None, '0.2.9'):
            previous, _, _, failed = self.pick_previous([('0.2.9', 57)], '0.3.0', [('0.2.9', ''), ('0.2.10', '')], named)
            self.assertEqual(previous, '0.2.9')
            self.assertEqual(len(failed), 1, failed)
            self.assertIn('not release 0.2.10', failed[0])

    def test_a_named_manifest_must_exist_and_be_a_release(self):
        failed = self.pick_previous([], '0.3.0', [('0.2.10', '')], previous_manifest='0.2.10')[3]
        self.assertEqual(len(failed), 1, failed)
        self.assertIn('there is no file', failed[0])
        failed = self.pick_previous([('0.2.10', 58)], '0.3.0', [('0.2.10', '')], previous_manifest='0.2.10', test_signed=True)[3]
        self.assertEqual(len(failed), 1, failed)
        self.assertIn('TEST run', failed[0])

    def test_the_manifests_of_older_releases_are_read(self):
        # /2 is the form up to 0.2.10 (it also held the server's half), /3 today's.
        for form in ('dw4pc-release/2', 'dw4pc-release/3'):
            for named in (None, '0.2.10'):
                self.assertEqual(self.pick_previous([('0.2.10', 58)], '0.3.0', [('0.2.10', '')], named, manifest_format=form), ('0.2.10', 58, '', []))

    def test_a_manifest_of_another_kind_is_refused(self):
        # The online server's releases have a manifest.json of their own with the same release numbers.
        for named, wanted in ((None, 'needs the manifest.json of release 0.2.10'), ('0.2.10', "format 'dw4online-release/1'")):
            previous, protocol, _, failed = self.pick_previous([('0.2.10', 58)], '0.3.0', [('0.2.10', '')], named, manifest_format='dw4online-release/1')
            self.assertEqual((previous, protocol, len(failed)), ('none', 0, 1), failed)
            self.assertIn(wanted, failed[0])

    def test_a_test_run_needs_no_previous_manifest(self):
        self.assertEqual(self.pick_previous([], '0.3.0', [('0.2.10', '')], test_sign=True), ('none', 0, '', []))

    def test_the_game_version_must_be_above_the_previous_release(self):
        # An installed app refuses an APK whose versionCode is not higher: a forgotten VERSION stops the run, a -Build does not.
        previous, notes = [('0.2.9', 57)], [('0.2.9', '')]
        for code, problems in ((480000, 1), (470000, 1), (480001, 0), (490000, 0)):
            failed = self.pick_previous(previous, '0.2.10', notes, version_code=code)[3]
            self.assertEqual(len(failed), problems, failed)
            if problems:
                self.assertIn('raise VERSION in CMakeLists.txt', failed[0])
        # (A TEST run builds from any state.)
        result = self.pick_previous(previous, '0.2.10', notes, version_code=480000, test_sign=True, test_signed=True)
        self.assertEqual((result[0], result[3]), ('0.2.9', []))

    def test_the_last_published_release_by_the_committed_notes(self):
        # 0.2.2 was never published (and 0.2.1 has no notes), 0.2.10 comes after 0.2.9.
        folder = os.path.join(ROOT, 'docs', 'changelog')
        lines = self.run_powershell('\n'.join([
            ". '%s'" % NOTES.replace("'", "''"),
            "foreach ($r in '0.2.3', '0.2.7', '0.2.10', '0.2.11', '0.4.0', '0.5.0') { \"$r after [$(Get-LastPublishedRelease '%s' $r)]\" }" % folder.replace("'", "''"),
            "'DONE'", '']))
        self.assertEqual(lines[:6], ['0.2.3 after []', '0.2.7 after [0.2.6]', '0.2.10 after [0.2.9]', '0.2.11 after [0.2.10]',
                                    '0.4.0 after [0.3.3]', '0.5.0 after [0.4.0]'])

    def write_sums(self, assets):
        """release.ps1's lines from "$sums = @(" to its SHA256SUMS.txt write (with its own Write-TextFile) on made-up
        packages in one folder. Returns the file's bytes and the packages' SHA-256."""
        folder = os.path.join(self.folder, 'out')
        os.makedirs(folder)
        digests = {}
        for name in assets:
            data = ('made-up ' + name).encode('ascii')
            with open(os.path.join(folder, name), 'wb') as out:
                out.write(data)
            digests[name] = hashlib.sha256(data).hexdigest()
        zip_name, apk_name = assets
        script = '\n'.join([
            "$ErrorActionPreference = 'Stop'",
            "$text = Get-Content -Raw -LiteralPath '%s'" % RELEASE.replace("'", "''"),
            "$writer = [regex]::Match($text, '(?m)^function Write-TextFile.*$').Value",
            "$start = $text.IndexOf('$sums = @(')",
            "$end = $text.IndexOf([char]10, $text.IndexOf(\"'SHA256SUMS.txt')\"))",
            "if (-not $writer -or $start -lt 0 -or $end -lt $start) { 'NO SNIPPET'; exit 0 }",
            "$staging = '%s'" % folder.replace("'", "''"),
            "$zipName = '%s'; $zipSha = '%s'; $apkName = '%s'; $apkSha = '%s'" % (zip_name, digests[zip_name], apk_name,
                                                                              digests[apk_name]),
            '. ([scriptblock]::Create($writer + "`n" + $text.Substring($start, $end - $start)))',
            "'DONE'", ''])
        result = subprocess.run([POWERSHELL, '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-Command', '-'],
                                input=script.encode('utf-8'), capture_output=True, timeout=120)
        self.assertEqual(result.returncode, 0, result.stderr.decode('utf-8', 'replace'))
        lines = result.stdout.decode('utf-8', 'replace').splitlines()
        self.assertNotIn('NO SNIPPET', lines)
        self.assertIn('DONE', lines)
        with open(os.path.join(folder, 'SHA256SUMS.txt'), 'rb') as f:
            return f.read(), digests

    def test_the_sums_name_the_players_downloads_only(self):
        # The GitHub release's assets (docs/RELEASE.md 2 step 4): the zip, its .sha256, the APK and SHA256SUMS.txt.
        assets = ('DW4_PC-0.2.3-windows-x64.zip', 'DW4_PC-0.2.3-android-arm64.apk')
        data, digests = self.write_sums(assets)
        self.assertNotIn(b'\r', data)
        self.assertTrue(data.endswith(b'\n'))
        lines = data.decode('ascii').splitlines()
        self.assertEqual(lines, ['%s  %s' % (digests[name], name) for name in assets])
        # What `sha256sum -c` does in a folder that holds only the downloads: every named file is there and matches.
        for line in lines:
            digest, name = line.split('  ', 1)
            self.assertIn(name, assets)
            self.assertEqual(digest, digests[name])

    def apk_name(self, build, test_sign=False, abis=('arm64-v8a',)):
        """release.ps1's line "$apkName = " for release 1.2.3."""
        lines = self.run_powershell('\n'.join([
            "$ErrorActionPreference = 'Stop'",
            "$line = [regex]::Match((Get-Content -Raw -LiteralPath '%s'), '(?m)^\\$apkName = .*$').Value" % RELEASE.replace("'", "''"),
            "if (-not $line) { 'NO SNIPPET'; exit 0 }",
            "$release = '1.2.3'; $Build = %d; $TestSign = $%s; $apkAbis = @(%s)" % (build, 'true' if test_sign else 'false',
                                                                                 ', '.join("'%s'" % abi for abi in abis)),
            '. ([scriptblock]::Create($line))',
            "'APK ' + $apkName",
            "'DONE'", '']))
        return [line[len('APK '):] for line in lines if line.startswith('APK ')][0]

    def test_the_apk_has_the_name_the_apps_update_looks_for(self):
        # GameRelease.apkName: the one asset name an installed app takes. A rebuild (-Build N) had "-build1" in it, and every
        # app's update would have ended in "Missing Android asset".
        source = os.path.join(ROOT, 'android', 'app', 'src', 'main', 'java', 'org', 'dw4pc', 'game', 'GameRelease.java')
        with open(source, encoding='utf-8') as f:
            wanted = re.search(r'return "([^"]*)" \+ version \+ "([^"]*)";', f.read())
        self.assertIsNotNone(wanted)
        name = wanted.group(1) + '1.2.3' + wanted.group(2)
        for build in (0, 1, 7):
            self.assertEqual(self.apk_name(build), name)
        # (A TEST run's name says what it is.)
        self.assertEqual(self.apk_name(1, True, ('arm64-v8a', 'x86_64')), 'DW4_PC-1.2.3-build1-android-arm64-x86_64-TESTSIGNED.apk')
        self.assertEqual(self.apk_name(0, True), 'DW4_PC-1.2.3-android-arm64-TESTSIGNED.apk')

    def test_every_unpublished_release_is_marked_in_its_notes(self):
        with open(RELEASE, encoding='utf-8') as f:
            listed = re.search(r"\$neverPublished = @\(([^)]*)\)", f.read())
        self.assertIsNotNone(listed)
        versions = re.findall(r"'([0-9.]+)'", listed.group(1))
        self.assertIn('0.2.2', versions)
        for version in versions:
            with open(os.path.join(ROOT, 'docs', 'changelog', version + '.txt'), encoding='utf-8-sig') as f:
                second = f.read().splitlines()[1]
            self.assertTrue(second.startswith('NEVER RELEASED: '), version)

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
