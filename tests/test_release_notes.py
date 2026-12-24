"""The release notes' first line (scripts/release_notes.ps1, docs/RELEASE.md 2) on made-up notes.

docs/changelog/<release>.txt starts with "Changelog (<date>) - DW4_PC <release>"; the release run writes the day of the
run into it (the draft's date, or the placeholder dd.mm.yyyy, is never what players read). Also release.ps1's choice of
the previous release on made-up dist/release folders: a release that was never published (0.2.2's signed draft) is
never the previous one, and a run without the last published release's manifest.json, or whose versionCode is not above
that one's, fails; the server's Play:MinimumClientVersion from it and the changelog's line about the server package; its SHA256SUMS.txt on made-up
packages: the players' downloads only, every line checkable beside them; its refusal of a server-only release's
number by the notes' second line; and the APK's name, which the app's own update looks for. Runs Windows PowerShell (skipped without it).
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

    def pick_previous(self, manifests, release, notes=(), previous_manifest=None, test_sign=False, protocol=99, minimum_protocol=99,
                      test_signed=False, version_code=90090900):
        """release.ps1's lines from "$previous = $null" to its "previous release" check on a made-up checkout: a
        dist/release with these (version, online protocol, Play:MinimumClientVersion) manifests (none: no such folder) and
        docs/changelog with these (release, second line) notes. The run is the game 9.9.9's with this versionCode (the
        manifests' is 480000), this online protocol and a server that admits minimum_protocol. Returns the previous
        release's version or 'none', the protocol taken as the previous one, the skipped drafts, the failed checks and
        Play:MinimumClientVersion."""
        repo = tempfile.mkdtemp(prefix='repo', dir=self.folder)
        base = os.path.join(repo, 'dist', 'release')
        for version, online, minimum_client in manifests:
            os.makedirs(os.path.join(base, version))
            with open(os.path.join(base, version, 'manifest.json'), 'w', encoding='utf-8') as out:
                json.dump({'format': 'dw4pc-release/2', 'version': version, 'test_signed': test_signed, 'commit': '0' * 40,
                           'protocol': {'online': online}, 'android': {'versionCode': 480000},
                           'server': {'version': version, 'Play:MinimumClientVersion': minimum_client}}, out)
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
            "$release = '%s'; $serverVersion = $release; $version = '9.9.9'; $versionCode = %d; $Build = 0" % (release, version_code),
            "$TestSign = $%s; $SkipServer = $false; $MinimumClientVersion = ''" % ('true' if test_sign else 'false'),
            "$protocol = %d; $minimumProtocol = %d; $PreviousManifest = '%s'" % (protocol, minimum_protocol, chosen.replace("'", "''")),
            '. ([scriptblock]::Create($text.Substring($start, $end - $start)))',
            "'PREVIOUS ' + $(if ($previous) { $previous.version } else { 'none' })",
            "'PROTOCOL ' + $previousProtocolValue",
            "'SKIPPED ' + ($skippedDrafts -join ',')",
            "'MINIMUM ' + $MinimumClientVersion",
            "foreach ($c in $checks) { 'CHECK ' + $c }",
            "'DONE'", '']))
        values = dict((line + ' ').split(' ', 1) for line in lines if not line.startswith('CHECK '))
        return (values['PREVIOUS'].strip(), int(values['PROTOCOL']), values['SKIPPED'].strip(),
                [line[len('CHECK '):] for line in lines if line.startswith('CHECK ')], values['MINIMUM'].strip())

    DRAFT_022 = ('0.2.2', 'NEVER RELEASED: skipped.')

    def test_the_unpublished_draft_is_never_the_previous_release(self):
        # A checkout that keeps the signed 0.2.2 draft's folder: no previous release, and so no release run.
        previous, protocol, skipped, failed, _ = self.pick_previous([('0.2.2', 51, '0.47.0')], '0.2.3', [self.DRAFT_022])
        self.assertEqual((previous, protocol, skipped), ('none', 0, '0.2.2'))
        self.assertEqual(len(failed), 1, failed)
        self.assertIn('needs the manifest.json of the last published release', failed[0])

    def test_the_last_published_release_below_the_draft_is_taken(self):
        self.assertEqual(self.pick_previous([('0.2.1', 50, '0.46.0'), ('0.2.2', 51, '0.47.0')], '0.2.3', [('0.2.1', ''), self.DRAFT_022])[:4],
                         ('0.2.1', 50, '0.2.2', []))

    def test_a_later_release_takes_0_2_3(self):
        self.assertEqual(self.pick_previous([('0.2.2', 51, '0.47.0'), ('0.2.3', 52, '0.48.0')], '0.2.4', [self.DRAFT_022, ('0.2.3', '')])[:4],
                         ('0.2.3', 52, '0.2.2', []))

    def test_the_draft_named_by_hand_is_refused(self):
        previous, _, _, failed, _ = self.pick_previous([('0.2.2', 51, '0.47.0')], '0.2.3', [self.DRAFT_022], previous_manifest='0.2.2')
        self.assertEqual(previous, '0.2.2')
        self.assertEqual(len(failed), 1)
        self.assertIn('never published', failed[0])

    def test_a_run_without_the_previous_manifest_fails(self):
        # The worktree of a release branch has no dist/release of its own. The run took that for "no previous release" and
        # would have written the new game's version as Play:MinimumClientVersion, which locks out the admitted older games.
        for notes, asked in (([('0.2.9', ''), ('0.2.10', '')], 'release 0.2.10'),
                             ([('0.2.6', ''), ('0.2.6.1', 'SERVER ONLY: the server alone.')], 'release 0.2.6,')):
            previous, _, _, failed, _ = self.pick_previous([], '0.3.0', notes, protocol=59, minimum_protocol=58)
            self.assertEqual(previous, 'none')
            self.assertEqual(len(failed), 1, failed)
            self.assertIn(asked, failed[0])
            self.assertIn('-PreviousManifest', failed[0])

    def test_an_older_manifest_is_not_the_previous_release(self):
        # (The copy of the release before the last one, left in the checkout or named by hand.)
        for named in (None, '0.2.9'):
            previous, _, _, failed, _ = self.pick_previous([('0.2.9', 57, '0.53.0')], '0.3.0', [('0.2.9', ''), ('0.2.10', '')], named)
            self.assertEqual(previous, '0.2.9')
            self.assertEqual(len(failed), 1, failed)
            self.assertIn('not release 0.2.10', failed[0])

    def test_a_named_manifest_must_exist_and_be_a_release(self):
        failed = self.pick_previous([], '0.3.0', [('0.2.10', '')], previous_manifest='0.2.10')[3]
        self.assertEqual(len(failed), 1, failed)
        self.assertIn('there is no file', failed[0])
        failed = self.pick_previous([('0.2.10', 58, '0.53.0')], '0.3.0', [('0.2.10', '')], previous_manifest='0.2.10', test_signed=True)[3]
        self.assertEqual(len(failed), 1, failed)
        self.assertIn('TEST run', failed[0])

    def test_a_test_run_needs_no_previous_manifest(self):
        self.assertEqual(self.pick_previous([], '0.3.0', [('0.2.10', '')], test_sign=True)[:4], ('none', 0, '', []))

    def test_the_minimum_client_version_follows_the_admitted_protocol(self):
        previous, notes = [('0.2.9', 57, '0.53.0')], [('0.2.9', '')]
        # The server still admits the previous release's protocol: its value stays. No longer: the new game's version.
        for minimum_protocol, wanted in ((57, '0.53.0'), (58, '9.9.9')):
            result = self.pick_previous(previous, '0.2.10', notes, protocol=58, minimum_protocol=minimum_protocol)
            self.assertEqual((result[3], result[4]), ([], wanted))

    def test_the_game_version_must_be_above_the_previous_release(self):
        # An installed app refuses an APK whose versionCode is not higher: a forgotten VERSION stops the run, a -Build does not.
        previous, notes = [('0.2.9', 57, '0.53.0')], [('0.2.9', '')]
        for code, problems in ((480000, 1), (470000, 1), (480001, 0), (490000, 0)):
            failed = self.pick_previous(previous, '0.2.10', notes, version_code=code)[3]
            self.assertEqual(len(failed), problems, failed)
            if problems:
                self.assertIn('raise VERSION in CMakeLists.txt', failed[0])
        # (A TEST run builds from any state.)
        result = self.pick_previous(previous, '0.2.10', notes, version_code=480000, test_sign=True, test_signed=True)
        self.assertEqual((result[0], result[3]), ('0.2.9', []))

    def test_the_last_published_release_by_the_committed_notes(self):
        # 0.2.2 was never published (and 0.2.1 has no notes), 0.2.6.1 was a server-only release, 0.2.10 comes after 0.2.9.
        folder = os.path.join(ROOT, 'docs', 'changelog')
        lines = self.run_powershell('\n'.join([
            ". '%s'" % NOTES.replace("'", "''"),
            "foreach ($r in '0.2.3', '0.2.7', '0.2.10', '0.2.11') { \"$r after [$(Get-LastPublishedRelease '%s' $r)]\" }" % folder.replace("'", "''"),
            "'DONE'", '']))
        self.assertEqual(lines[:4], ['0.2.3 after []', '0.2.7 after [0.2.6]', '0.2.10 after [0.2.9]', '0.2.11 after [0.2.10]'])

    def test_the_server_line_of_the_changelog(self):
        # (the game, Play:MinimumClientVersion, the protocol, the oldest admitted one, the previous release's), what the line
        # must say and what it must not.
        cases = ((('0.55.0', '0.55.0', 59, 59, 58), 'go together', 'admits'),
                 (('0.54.0', '0.53.0', 58, 57, 57), 'admits older games (version 0.53.0 or newer with online protocol 57 or newer)', 'go together'),
                 (('0.51.1', '0.51.0', 55, 55, 55), 'games from 0.51.0 on play with it', 'go together'),
                 # A higher minimum chosen by hand (-MinimumClientVersion) locks the older games out whatever they speak.
                 (('0.54.0', '0.54.0', 58, 57, 57), 'go together', 'admits'))
        calls = ["'LINE ' + (Get-ServerPackageLine 'DW4Online-1.zip' 'abc' '%s' '%s' %d %d %d)" % case[0] for case in cases]
        lines = self.run_powershell('\n'.join([". '%s'" % NOTES.replace("'", "''")] + calls + ["'DONE'", '']))
        lines = [line for line in lines if line.startswith('LINE ')]
        self.assertEqual(len(lines), len(cases))
        for (values, wanted, unwanted), line in zip(cases, lines):
            self.assertIn('DW4Online-1.zip (SHA-256 abc): ', line)
            self.assertIn(wanted, line, values)
            self.assertNotIn(unwanted, line, values)
        with open(RELEASE, encoding='utf-8') as f:
            text = f.read()
        self.assertIn('$footer += Get-ServerPackageLine', text)
        self.assertNotIn('go together', text)

    def write_sums(self, assets, server_zip):
        """release.ps1's lines from "$sums = @(" to its SHA256SUMS.txt write (with its own Write-TextFile) on made-up
        packages in one folder; the server zip lies beside them as in dist/release/<release>/. Returns the file's
        bytes and the packages' SHA-256."""
        folder = os.path.join(self.folder, 'out')
        os.makedirs(folder)
        digests = {}
        for name in list(assets) + [server_zip]:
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
            "$serverInfo = [ordered]@{ file = '%s'; sha256 = '%s'; size = 1 }" % (server_zip, digests[server_zip]),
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
        # The GitHub release's assets (docs/RELEASE.md 2 step 4): the zip, its .sha256, the APK and SHA256SUMS.txt. A
        # line for the server zip, which is no asset, made `sha256sum -c` fail beside the downloads ("FAILED open or read").
        assets = ('DW4_PC-0.2.3-windows-x64.zip', 'DW4_PC-0.2.3-android-arm64.apk')
        data, digests = self.write_sums(assets, 'DW4Online-0.2.3.zip')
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

    def changelog_check(self, release, text, test_sign=False):
        """release.ps1's changelog check (the lines from "$changelogSource = " to the end of its if/elseif) on made-up
        notes docs/changelog/<release>.txt; returns the failed checks."""
        os.makedirs(os.path.join(self.folder, 'repo', 'docs', 'changelog'), exist_ok=True)
        with open(os.path.join(self.folder, 'repo', 'docs', 'changelog', release + '.txt'), 'wb') as out:
            out.write(text.encode('utf-8'))
        script = '\n'.join([
            "$ErrorActionPreference = 'Stop'",
            ". '%s'" % NOTES.replace("'", "''"),
            '$checks = @()',
            'function Add-Check($Name, $Ok, $Detail) { if (-not $Ok) { $script:checks += "$Name`: $Detail" } }',
            "$text = Get-Content -Raw -LiteralPath '%s'" % RELEASE.replace("'", "''"),
            "$start = $text.IndexOf('$changelogSource = ')",
            "$end = $text.IndexOf('# The values and the plan')",
            "if ($start -lt 0 -or $end -lt $start) { 'NO SNIPPET'; exit 0 }",
            "$repoRoot = '%s'; $release = '%s'; $TestSign = $%s" % (os.path.join(self.folder, 'repo').replace("'", "''"),
                                                                     release, 'true' if test_sign else 'false'),
            '. ([scriptblock]::Create($text.Substring($start, $end - $start)))',
            "foreach ($c in $checks) { 'CHECK ' + $c }",
            "'DONE'", ''])
        result = subprocess.run([POWERSHELL, '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-Command', '-'],
                                input=script.encode('utf-8'), capture_output=True, timeout=120)
        self.assertEqual(result.returncode, 0, result.stderr.decode('utf-8', 'replace'))
        lines = result.stdout.decode('utf-8', 'replace').splitlines()
        self.assertNotIn('NO SNIPPET', lines)
        self.assertIn('DONE', lines)
        return [line[len('CHECK '):] for line in lines if line.startswith('CHECK ')]

    def test_a_server_only_release_number_is_refused(self):
        # A server-only release (made-up here as 0.2.5) leaves no manifest.json, and its server zip lies in the dist/ of the checkout that
        # built it: the client release's preflight refuses its number by the notes' second line, wherever that zip is.
        server_only = 'Changelog (dd.mm.yyyy) - DW4_PC 0.2.5\nSERVER ONLY: the online server alone.\n\n* one\n'
        failed = self.changelog_check('0.2.5', server_only)
        self.assertEqual(len(failed), 1, failed)
        self.assertIn('server-only release', failed[0])
        self.assertIn('Directory.Build.props', failed[0])
        self.assertEqual(self.changelog_check('0.2.6', 'Changelog (dd.mm.yyyy) - DW4_PC 0.2.6' + BODY), [])

    def test_a_test_run_takes_a_server_only_number(self):
        # (A -TestSign run is no release: the pipeline may be tested on a commit that carries the server-only notes.)
        self.assertEqual(self.changelog_check('0.2.5', 'Changelog (dd.mm.yyyy) - DW4_PC 0.2.5\nSERVER ONLY: x\n',
                                              test_sign=True), [])

    def test_only_the_second_line_marks_a_server_only_release(self):
        for text, marked in (('Changelog (dd.mm.yyyy) - DW4_PC 0.2.5\r\nSERVER ONLY: the server alone.\r\n', True),
                             ('\ufeffChangelog (dd.mm.yyyy) - DW4_PC 0.2.5\nSERVER ONLY: x', True),
                             ('Changelog (dd.mm.yyyy) - DW4_PC 0.2.4' + BODY, False),
                             ('Changelog (dd.mm.yyyy) - DW4_PC 0.2.2\nNEVER RELEASED: x\n', False),
                             ('Changelog (dd.mm.yyyy) - DW4_PC 0.2.5\n\nSERVER ONLY: x\n', False),
                             ('Changelog (dd.mm.yyyy) - DW4_PC 0.2.5', False)):
            path = os.path.join(self.folder, 'notes.txt')
            with open(path, 'wb') as out:
                out.write(text.encode('utf-8'))
            script = (". '%s'\n"
                      "if (Test-ServerOnlyNotes (Get-Content -Raw -Encoding UTF8 -LiteralPath '%s')) { 'YES' } else { 'NO' }\n"
                      % (NOTES.replace("'", "''"), path))
            result = subprocess.run([POWERSHELL, '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-Command', '-'],
                                    input=script.encode('utf-8'), capture_output=True, timeout=120)
            self.assertEqual(result.returncode, 0, result.stderr.decode('utf-8', 'replace'))
            self.assertEqual(result.stdout.decode('utf-8', 'replace').split(), ['YES' if marked else 'NO'], repr(text))

    def test_every_server_only_release_is_in_the_table(self):
        # (docs/RELEASE.md's table names the server-only releases "server zip only"; their notes carry the mark, and no
        # other notes do: 0.2.5, first prepared as a server-only release, became a full one. The first one: 0.2.6.1.)
        with open(os.path.join(ROOT, 'docs', 'RELEASE.md'), encoding='utf-8') as f:
            rows = re.findall(r'^\| ([0-9.]+)[^|]*\|.*\| server zip only', f.read(), re.M)
        self.assertNotIn('0.2.5', rows)
        folder = os.path.join(ROOT, 'docs', 'changelog')
        marked = []
        for name in os.listdir(folder):
            with open(os.path.join(folder, name), encoding='utf-8-sig') as f:
                lines = f.read().splitlines()
            if name.endswith('.txt') and len(lines) > 1 and lines[1].startswith('SERVER ONLY: '):
                marked.append(name[:-4])
        self.assertEqual(sorted(marked), sorted(rows))

    def test_the_release_number_is_the_same_in_both_places(self):
        # The game's update check reads DW4_PC_RELEASE, the packages take the server's version: a version step raises both.
        # (A server-only release has a fourth part of its own.)
        with open(os.path.join(ROOT, 'CMakeLists.txt'), encoding='utf-8') as f:
            game = re.search(r'^set\(DW4_PC_RELEASE "([0-9]+\.[0-9]+\.[0-9]+)"\)', f.read(), re.M)
        self.assertIsNotNone(game)
        with open(os.path.join(ROOT, 'server', 'DW4Online', 'Directory.Build.props'), encoding='utf-8') as f:
            server = re.search(r'<Version>([0-9.]+)</Version>', f.read())
        self.assertEqual(game.group(1), '.'.join(server.group(1).split('.')[:3]))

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
