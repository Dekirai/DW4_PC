"""The preflight of scripts/release.ps1 as a whole, on a made-up checkout with stand-ins for every tool and key.

What stops a release run and what does not: the comparison with the online server (DW4_PAIRED_COMMIT, -WithoutServerCheck),
a taken release number, server files in the commit or its history, the last published release's manifest.json; and the plan
file (-PlanFile), which the online server's own release command reads. A run that is no dry run always has one more failed
check here (an untracked file), so it ends with the preflight. The end of a run, which writes the changelog, manifest.json and
SHA256SUMS.txt, runs by itself on made-up packages. Windows only.
"""
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
POWERSHELL = shutil.which('powershell')
# (Windows sets ProgramFiles for every process anew: the one tool without a stand-in.)
GIT_BASH = os.path.join(os.environ.get('ProgramFiles', ''), 'Git', 'bin', 'bash.exe')
# The stand-in for adb, the emulator, java, keytool and vswhere: it answers by its own file name.
STAND_IN = r'''
using System;
using System.IO;
public static class StandIn {
    public static int Main(string[] a) {
        string own = System.Reflection.Assembly.GetExecutingAssembly().Location, all = string.Join(" ", a);
        switch (Path.GetFileNameWithoutExtension(own).ToLowerInvariant()) {
            case "emulator": Console.WriteLine("dw4cux33"); return 0;
            case "adb": Console.WriteLine("List of devices attached"); return 0;
            case "java": Console.Error.WriteLine("openjdk version \"17.0.1\""); return 0;
            case "keytool": Console.WriteLine("SHA256: AA" + string.Concat(System.Linq.Enumerable.Repeat(":AA", 31))); return 0;
            case "gh": Console.WriteLine("gh version 2.104.0 (2026-12-01)"); return all.StartsWith("auth") && File.Exists(own + ".logged-out") ? 1 : 0;
            case "vswhere": Console.WriteLine(all.Contains("installationVersion") ? "18.0" : Path.Combine(Path.GetDirectoryName(own), "vs")); return 0;
        }
        return 1;
    }
}
'''


def write(path, text=''):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)


def read(*path):
    with open(os.path.join(*path), encoding='utf-8') as f:
        return f.read()


def remove(folder):
    # (git's object files are read-only, and Windows deletes no such file.)
    for path, _, names in os.walk(folder):
        for name in names:
            os.chmod(os.path.join(path, name), 0o600)
    shutil.rmtree(folder, ignore_errors=True)


@unittest.skipUnless(sys.platform == 'win32' and POWERSHELL and shutil.which('git') and os.path.exists(GIT_BASH), 'needs Windows PowerShell and Git for Windows')
class ReleaseRunTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.base = tempfile.mkdtemp(prefix='dw4_release_run_')
        cls.addClassCleanup(remove, cls.base)
        source, exe = os.path.join(cls.base, 'standin.cs'), os.path.join(cls.base, 'standin.exe')
        write(source, STAND_IN)
        subprocess.run([POWERSHELL, '-NoProfile', '-NonInteractive', '-Command',
                        "Add-Type -Path '%s' -OutputType ConsoleApplication -OutputAssembly '%s'" % (source, exe)], check=True, timeout=120)
        gradle = read(ROOT, 'android', 'app', 'build.gradle')
        ndk = re.search(r"ndkVersion '([^']+)'", gradle).group(1)
        cmake = re.search(r"(?m)^\s+version '(\d+\.\d+\.\d+)'", gradle).group(1)
        build_tools = re.search(r"buildToolsVersion '([^']+)'", gradle).group(1)
        platform = re.search(r'compileSdk (\d+)', gradle).group(1)
        wrapper = re.search(r'gradle-(\d+\.\d+(\.\d+)?)-bin\.zip', read(ROOT, 'android', 'gradle', 'wrapper', 'gradle-wrapper.properties')).group(1)
        tools = os.path.join(cls.base, 'tools')
        cls.home = os.path.join(cls.base, 'home')
        for path in ('sdk/platform-tools/adb.exe', 'sdk/emulator/emulator.exe', 'jdk/bin/java.exe', 'jdk/bin/keytool.exe',
                     'x86/Microsoft Visual Studio/Installer/vswhere.exe', 'gh/gh.exe'):
            os.makedirs(os.path.dirname(os.path.join(tools, path)), exist_ok=True)
            shutil.copyfile(exe, os.path.join(tools, path))
        write(os.path.join(tools, 'sdk', 'ndk', ndk, 'source.properties'), 'Pkg.Revision = %s\n' % ndk)
        vs = 'x86/Microsoft Visual Studio/Installer/vs/'
        for path in ('sdk/cmake/%s/bin/cmake.exe' % cmake, 'sdk/cmake/%s/bin/ninja.exe' % cmake, 'sdk/build-tools/%s/apksigner.bat' % build_tools,
                     'sdk/build-tools/%s/zipalign.exe' % build_tools, 'sdk/build-tools/%s/aapt2.exe' % build_tools,
                     'sdk/platforms/android-%s/android.jar' % platform, 'gradle/wrapper/dists/gradle-%s-bin/x' % wrapper,
                     vs + 'VC/Auxiliary/Build/vcvars64.bat',
                     vs + 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'):
            write(os.path.join(tools, path))
        cls.gh = os.path.join(tools, 'gh', 'gh.exe')
        write(os.path.join(cls.home, '.android', 'debug.keystore'), 'no key')
        write(os.path.join(cls.home, 'key', 'made-up.p12'), 'no key')
        cls.environment = dict(os.environ, USERPROFILE=cls.home, HOME=cls.home, LOCALAPPDATA=cls.home, ANDROID_HOME=os.path.join(tools, 'sdk'),
                               ANDROID_SDK_ROOT=os.path.join(tools, 'sdk'), JAVA_HOME=os.path.join(tools, 'jdk'),
                               DW4_GRADLE_USER_HOME=os.path.join(tools, 'gradle'), DW4_RELEASE_KEYSTORE=os.path.join(cls.home, 'key', 'made-up.p12'),
                               GIT_CONFIG_NOSYSTEM='1', GIT_AUTHOR_NAME='x', GIT_AUTHOR_EMAIL='x@x', GIT_COMMITTER_NAME='x', GIT_COMMITTER_EMAIL='x@x')
        # (os.environ has its names in capitals; a second spelling beside one would leave open which counts.)
        cls.environment['PROGRAMFILES(X86)'] = os.path.join(tools, 'x86')
        for name in ('DW4_PAIRED_COMMIT', 'DW4_TEST_DATA', 'GIT_DIR', 'GIT_WORK_TREE', 'GIT_INDEX_FILE'):
            cls.environment.pop(name, None)

        # The checkout: the files the preflight reads, with a release number, a version and a certificate of its own.
        cls.template = os.path.join(cls.base, 'template')
        for path in ('scripts/release.ps1', 'scripts/release_notes.ps1', 'scripts/release_github.ps1', 'scripts/lang_rules.ps1', 'src/game/online_run.hpp', 'src/game/netplay.cpp',
                     'android/app/build.gradle', 'android/build.gradle', 'android/gradle/wrapper/gradle-wrapper.properties'):
            os.makedirs(os.path.dirname(os.path.join(cls.template, path)), exist_ok=True)
            shutil.copyfile(os.path.join(ROOT, path), os.path.join(cls.template, path))
        text, count = re.subn(r'(?m)^set\(DW4_PC_RELEASE "[^"]+"\)', 'set(DW4_PC_RELEASE "0.9.1")', read(ROOT, 'CMakeLists.txt'))
        assert count == 1
        text, count = re.subn(r'(project\(\s*DW4_PC\s+VERSION\s+)\d+\.\d+\.\d+', r'\g<1>0.99.1', text)
        assert count == 1
        write(os.path.join(cls.template, 'CMakeLists.txt'), text)
        # The fake checkout pins its own tiny SDK stand-ins. Exercise the real
        # validation even on machines without a Valve SDK or headset.
        release_script = os.path.join(cls.template, 'scripts', 'release.ps1')
        source = read(release_script)
        for part in ('bin/win64/openvr_api.dll', 'lib/win64/openvr_api.lib', 'headers/openvr.h', 'LICENSE'):
            write(os.path.join(cls.template, 'build', 'openvr', part), part)
            digest = hashlib.sha256(part.encode()).hexdigest()
            source, count = re.subn(r"('%s' = ')[a-f0-9]{64}'" % re.escape(part), r"\g<1>%s'" % digest, source)
            assert count == 1
        write(release_script, source)
        cls.protocol = int(re.search(r'kOnlineProtocol = (\d+);', read(ROOT, 'src', 'game', 'online_run.hpp')).group(1))
        cls.lan = int(re.search(r'constexpr std::uint32_t kProtocol = (\d+);', read(ROOT, 'src', 'game', 'netplay.cpp')).group(1))
        write(os.path.join(cls.template, 'android', 'release_certificate.txt'), 'release: %s\n' % ('bb' * 32))
        write(os.path.join(cls.template, '.gitignore'), '/build/\n/dist/\n/local/\n/work/\n')
        for release in ('0.9.0', '0.9.1'):
            write(os.path.join(cls.template, 'docs', 'changelog', release + '.txt'), 'Changelog (dd.mm.yyyy) - DW4_PC %s\n\n* one\n' % release)
        write(os.path.join(cls.template, 'local', 'online_pins.txt'), 'A%s=\nB%s=\n' % ('a' * 42, 'b' * 42))
        # (Every release needs the form's model, the one file whose hash the code names: here a made-up one.)
        cls.model = hashlib.sha256(b'DW4FORM1').hexdigest()
        write(os.path.join(cls.template, 'local', 'kuzuhamon.dw4form'), 'DW4FORM1')
        text, count = re.subn(r'(kKuzuhamonFile\{"kuzuhamon\.dw4form", )\d+, "[0-9a-f]{64}"', r'\g<1>8, "%s"' % cls.model, read(ROOT, 'src', 'game', 'form_file.hpp'))
        assert count == 1
        write(os.path.join(cls.template, 'src', 'game', 'form_file.hpp'), text)
        for name in ('sdl3-src', 'imgui_src-src', 'pl_mpeg_src-src', 'stb_src-src', 'zstd_src-src'):
            write(os.path.join(cls.template, 'build', 'Release', '_deps', name, 'x'))
        write(os.path.join(cls.template, 'work', 'dref', 'checks', 'det.sh'))
        write(os.path.join(cls.template, 'work', 'dref', 'scripts', 'newgame_dng101b1.txt'))
        cls.write_manifest(cls.template, '0.9.0', 'dw4pc-release/3')
        subprocess.run(['git', 'init', '-q', cls.template], check=True, env=cls.environment)

    @staticmethod
    def write_manifest(repo, version, form):
        write(os.path.join(repo, 'dist', 'release', version, 'manifest.json'), json.dumps({
            'format': form, 'version': version, 'test_signed': False, 'commit': '0' * 40, 'protocol': {'online': 1}, 'android': {'versionCode': 990000}}))

    def setUp(self):
        self.folder = tempfile.mkdtemp(prefix='run', dir=self.base)
        self.repo = os.path.join(self.folder, 'repo')
        shutil.copytree(self.template, self.repo)
        self.plan = os.path.join(self.folder, 'new', 'plan.json')
        self.commit()

    def git(self, *arguments):
        return subprocess.run(['git', '-C', self.repo, '-c', 'core.autocrlf=false'] + list(arguments), check=True, capture_output=True, text=True, env=self.environment).stdout.strip()

    def commit(self):
        self.git('add', '-A')
        self.git('commit', '-q', '--allow-empty', '-m', 'one')
        self.head = self.git('rev-parse', 'HEAD')

    def run_release(self, *arguments, paired=None, dry=True):
        """The run's failed checks and all checks ({name: text}). It must end with the preflight and write nothing."""
        environment = dict(self.environment, **({'DW4_PAIRED_COMMIT': paired} if paired else {}))
        if not dry:
            write(os.path.join(self.repo, 'untracked.txt'))
        result = subprocess.run([POWERSHELL, '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-File', os.path.join(self.repo, 'scripts', 'release.ps1'),
                                 '-Python', sys.executable, '-PlanFile', self.plan] + (['-DryRun'] if dry else []) + list(arguments),
                                capture_output=True, timeout=300, env=environment, stdin=subprocess.DEVNULL)
        self.output = (result.stdout + result.stderr).decode('utf-8', 'replace')
        lines = re.findall(r'(?m)^  \[(ok|FAIL)\] (.{24}) (.*?)\r?$', self.output)
        self.assertGreater(len(lines), 20, self.output)
        failed = [name.strip() for state, name, _ in lines if state == 'FAIL']
        if not dry:
            os.remove(os.path.join(self.repo, 'untracked.txt'))
            self.assertIn('clean working tree', failed)
            failed.remove('clean working tree')
            self.assertIn('preflight: ', self.output)
        self.assertEqual(result.returncode, 1 if failed or not dry else 0, self.output)
        self.assertEqual(os.path.exists(self.plan), dry and not failed)
        self.assertCountEqual(os.listdir(os.path.join(self.repo, 'build')), ['Release', 'openvr'])
        return failed, {name.strip(): text for _, name, text in lines}

    def test_openvr_runtime_must_match_the_pin(self):
        write(os.path.join(self.repo, 'build', 'openvr', 'bin', 'win64', 'openvr_api.dll'), 'other')
        failed, checks = self.run_release()
        self.assertEqual(failed, ['OpenVR SDK'], self.output)
        self.assertIn('openvr_api.dll', checks['OpenVR SDK'])

    def test_the_plan_of_a_dry_run(self):
        failed, checks = self.run_release()
        self.assertEqual(failed, [], self.output)
        self.assertIn('not compared with the server', checks['server check'])
        self.assertIn('the plan is in', self.output)
        self.assertEqual(json.loads(read(self.plan)), {
            'format': 'dw4pc-plan/1', 'release': '0.9.1', 'game_version': '0.99.1', 'test': False, 'build': 0,
            'protocol': {'online': self.protocol, 'lan': self.lan}, 'commit': self.head, 'repository': os.path.realpath(self.repo),
            'output': os.path.join(os.path.realpath(self.repo), 'dist', 'release', '0.9.1')})

    def test_the_plan_of_a_rebuild_and_of_a_test_run(self):
        for arguments, test, build, folder in ((['-Build', '1'], False, 1, '0.9.1-b1'), (['-TestSign'], True, 0, '0.9.1-TEST')):
            self.assertEqual(self.run_release(*arguments)[0], [], self.output)
            plan = json.loads(read(self.plan))
            self.assertEqual((plan['test'], plan['build'], os.path.basename(plan['output'])), (test, build, folder))

    def test_a_failed_check_leaves_no_plan(self):
        write(self.plan, 'the plan of another run')
        shutil.rmtree(os.path.join(self.repo, 'dist'))
        self.assertEqual(self.run_release()[0], ['previous release'])

    def test_a_release_without_the_forms_model_stops(self):
        os.remove(os.path.join(self.repo, 'local', 'kuzuhamon.dw4form'))
        self.assertEqual(self.run_release()[0], ['Kuzuhamon model'])
        # Another model than the one the code names: every game would refuse it.
        write(os.path.join(self.repo, 'local', 'kuzuhamon.dw4form'), 'DW4FORM2')
        failed, checks = self.run_release()
        self.assertEqual(failed, ['Kuzuhamon model'])
        self.assertIn(self.model, checks['Kuzuhamon model'])

    def test_local_release_refuses_a_github_build_claim(self):
        path = os.path.join(self.repo, 'docs', 'changelog', '0.9.1.txt')
        write(path, read(path) + '* Both programs were built by\n  GitHub from the public code.\n')
        self.commit()
        failed, checks = self.run_release()
        self.assertEqual(failed, ['changelog'])
        self.assertIn('-FromGitHub', checks['changelog'])
        # The same notes pass the hosted-build check. The synthetic checkout has no tag.
        self.assertEqual(self.run_release('-FromGitHub', '-Gh', self.gh)[0], ['GitHub tag'])

    def test_a_release_built_by_github(self):
        run = lambda *more: self.run_release('-FromGitHub', '-Gh', self.gh, *more)
        failed, checks = run()
        self.assertEqual(failed, ['GitHub tag'])
        self.assertIn('git fetch --tags', checks['GitHub tag'])
        self.git('tag', 'v0.9.1')
        failed, checks = run()
        self.assertEqual(failed, [], self.output)
        self.assertIn('the draft release v0.9.1 of Dekirai/DW4_PC', checks['GitHub files'])
        self.assertEqual(run('-Build', '1')[0], ['GitHub tag'])
        # Files that were downloaded by hand.
        folder = os.path.join(self.folder, 'draft')
        write(os.path.join(folder, 'DW4_PC-0.9.1-windows-x64.zip'))
        failed, checks = run('-GitHubFolder', folder)
        self.assertEqual(failed, ['GitHub files'])
        self.assertIn('lacks DW4_PC-0.9.1-android-arm64-unsigned.apk', checks['GitHub files'])
        write(os.path.join(folder, 'DW4_PC-0.9.1-android-arm64-unsigned.apk'))
        self.assertEqual(run('-GitHubFolder', folder)[0], [])
        # No GitHub CLI, or nobody is logged in: the origin could not be checked.
        write(self.gh + '.logged-out')
        self.addCleanup(os.remove, self.gh + '.logged-out')
        failed, checks = run('-GitHubFolder', folder)
        self.assertEqual(failed, ['GitHub CLI'])
        self.assertIn('gh auth login', checks['GitHub CLI'])
        self.assertEqual(self.run_release('-FromGitHub', '-Gh', os.path.join(folder, 'gh.exe'))[0], ['GitHub CLI'])

    def test_a_release_run_needs_the_comparison_with_the_server(self):
        failed, checks = self.run_release(dry=False)
        self.assertEqual(failed, ['server check'])
        self.assertIn('-WithoutServerCheck', checks['server check'])
        # The key's password is not asked for a run that stops anyway.
        self.assertIn('the password was not asked', checks['signing'])

    def test_what_makes_the_server_check_pass(self):
        for arguments, paired, wanted in (([], self.head, 'compared this commit with the server'),
                                          (['-WithoutServerCheck'], None, 'NOT compared with the server (-WithoutServerCheck)'),
                                          (['-TestSign'], None, 'not compared with the server')):
            failed, checks = self.run_release(*arguments, paired=paired, dry=False)
            self.assertEqual(failed, [], self.output)
            self.assertIn(wanted, checks['server check'])

    def test_a_comparison_with_another_commit_does_not_count(self):
        before = self.head
        self.commit()
        failed, checks = self.run_release(paired=before, dry=False)
        self.assertEqual(failed, ['server check'])
        self.assertIn(before, checks['server check'])
        self.assertIn(self.head, checks['server check'])

    def test_a_release_number_is_taken_once(self):
        self.git('tag', 'v0.9.1')
        self.assertEqual(self.run_release()[0], [])
        self.commit()
        failed, checks = self.run_release()
        self.assertEqual(failed, ['release number'])
        self.assertIn('the tag v0.9.1 stands on', checks['release number'])
        self.assertEqual(self.run_release('-Build', '1')[0], [])

    def test_no_server_file_comes_back(self):
        for path in ('server/x.txt', 'tools/online_test/x.txt'):
            write(os.path.join(self.repo, path), 'x')
            self.commit()
            failed, checks = self.run_release()
            self.assertEqual(failed, ['game only'])
            self.assertIn(path, checks['game only'])
            # Taking the file out again leaves it in the history.
            self.git('rm', '-q', path)
            self.commit()
            failed, checks = self.run_release()
            self.assertEqual(failed, ['game only'])
            self.assertIn('of this history touches', checks['game only'])
            self.git('reset', '-q', '--hard', 'HEAD~2')

    def test_the_previous_release_by_its_manifest(self):
        for form, wanted in (('dw4pc-release/2', []), ('dw4pc-release/3', []), ('dw4online-release/1', ['previous release'])):
            self.write_manifest(self.repo, '0.9.0', form)
            named = os.path.join(self.repo, 'dist', 'release', '0.9.0', 'manifest.json')
            self.assertEqual(self.run_release('-PreviousManifest', named)[0], wanted, form)
        self.assertIn("format 'dw4online-release/1'", self.output)

    def test_what_a_finished_run_writes(self):
        for from_github in (False, True):
            with self.subTest(from_github=from_github):
                self.finished_run(from_github)
                remove(os.path.join(self.repo, 'dist', 'release', '0.9.1'))

    def finished_run(self, from_github):
        # The lines of the script from the packages' SHA-256 to the finished folder; a name they use and nothing sets fails.
        build = os.path.join(self.folder, 'build')
        for name in ('g.zip', 'g.apk', 'DW4_PC.exe'):
            write(os.path.join(build, name), 'made-up ' + name)
        remove(os.path.join(self.folder, 'staging'))
        write(os.path.join(self.folder, 'end.ps1'), r'''
$ErrorActionPreference = 'Stop'
$repoRoot = '{repo}'; $build = '{build}'; $staging = '{staging}'
$text = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'scripts\release.ps1')
. (Join-Path $repoRoot 'scripts\release_notes.ps1'); . (Join-Path $repoRoot 'scripts\release_github.ps1')
$FromGitHub = [switch]${from_github}; $form = Get-FormFile $repoRoot; $FormFile = Join-Path $repoRoot 'local\kuzuhamon.dw4form'
$i = $text.IndexOf('$script:logFile = $null'); . ([scriptblock]::Create($text.Substring($i, $text.IndexOf('# Preflight', $i) - $i)))
$release = '0.9.1'; $version = '0.99.1'; $versionCode = 990100; $protocol = 7; $lanProtocol = 6; $commit = '{commit}'; $branch = 'x'
$previous = Get-Content -Raw (Join-Path $repoRoot 'dist\release\0.9.0\manifest.json') | ConvertFrom-Json; $previousProtocolValue = 1; $protocolChanged = $true
$TestSign = [switch]$false; $hasChangelog = $true; $changelogSource = Join-Path $repoRoot 'docs\changelog\0.9.1.txt'
$packageStage = $build; $zipName = 'g.zip'; $apkName = 'g.apk'; $zipPath = Join-Path $build $zipName; $apkPath = Join-Path $build $apkName
$zipFiles = @('DW4_PC.exe'); $dataHash = 'd'; $ApplicationId = 'a'; $minSdk = '33'; $targetSdk = '35'; $compileSdk = '35'; $apkAbis = @('arm64-v8a')
$ExpectedPermissions = @('p'); $schemes = @('v3'); $apkCert = 'c'; $apkCertSubject = 's'; $DetFingerprints = 'f'; $DetAudio = 'g'
$detResults = [ordered]@{ x = 'y' }; $updateResult = $null; $comparison = $null
$runLink = 'https://github.com/Dekirai/DW4_PC/actions/runs/42'
$vsVersion = $ndkVersion = $cmakeVersion = $buildToolsVersion = $javaVersion = $gradleVersion = $agpVersion = '1'
$releaseBase = Join-Path $repoRoot 'dist\release'; $outDir = Join-Path $releaseBase '0.9.1'; [void](New-Item -ItemType Directory $staging)
Set-StrictMode -Version Latest
$i = $text.IndexOf('    $zipSha = Get-Sha256 $zipPath'); . ([scriptblock]::Create($text.Substring($i, $text.LastIndexOf('} finally {') - $i)))
'DONE'
'''.replace('{repo}', self.repo).replace('{build}', build).replace('{staging}', os.path.join(self.folder, 'staging')).replace('{commit}', self.head).replace('{from_github}', str(from_github).lower()))
        result = subprocess.run([POWERSHELL, '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-File', os.path.join(self.folder, 'end.ps1')],
                                capture_output=True, timeout=120, env=self.environment, stdin=subprocess.DEVNULL)
        output = (result.stdout + result.stderr).decode('utf-8', 'replace')
        self.assertIn('DONE', output.split(), output)
        folder = os.path.join(self.repo, 'dist', 'release', '0.9.1')
        self.assertEqual(sorted(os.listdir(folder)), ['CHANGELOG_0.9.1.txt', 'SHA256SUMS.txt'] + ['kuzuhamon.dw4form'] * from_github + ['manifest.json'])
        manifest = json.loads(read(folder, 'manifest.json'))
        sums = [line.split() for line in read(folder, 'SHA256SUMS.txt').splitlines()]
        (zip_sha, _), (apk_sha, _) = sums[:2]
        self.assertEqual(sums[2:], [[self.model, 'kuzuhamon.dw4form']] * from_github)
        self.assertEqual(manifest['model'], {'file': 'kuzuhamon.dw4form', 'sha256': self.model, 'size': 8} if from_github else None)
        self.assertEqual('release.yml' in manifest['windows']['made_by'], from_github)
        self.assertEqual('Add these files to the draft release v0.9.1' in output, from_github)
        # What the online server's release command compares with the plan and with the files.
        self.assertEqual([manifest[key] for key in ('format', 'version', 'game_version', 'test_signed', 'commit')],
                         ['dw4pc-release/3', '0.9.1', '0.99.1', False, self.head])
        self.assertEqual(manifest['protocol'], {'online': 7, 'lan': 6, 'previous_online': 1, 'changed': True})
        self.assertEqual((manifest['windows']['file'], manifest['windows']['sha256']), ('g.zip', zip_sha))
        self.assertEqual((manifest['android']['file'], manifest['android']['sha256'], manifest['android']['versionCode']), ('g.apk', apk_sha, 990100))
        self.assertNotIn('server', manifest)
        notes = read(folder, 'CHANGELOG_0.9.1.txt')
        self.assertRegex(notes, r'^Changelog \(\d\d\.\d\d\.\d{4}\) - DW4_PC 0\.9\.1\s')
        self.assertIn(zip_sha, notes)
        self.assertNotIn('server', notes.lower())
        self.assertEqual(self.model in notes, from_github)
        # What the player guide tells players to look for ("Is my download the real one?"): the text's last line.
        last = 'Built by GitHub from commit %s: https://github.com/Dekirai/DW4_PC/actions/runs/42' % self.head
        self.assertEqual(notes.rstrip().splitlines()[-1] == last, from_github, notes)

    def test_every_check_has_a_name(self):
        # What the online server's release command and docs/RELEASE.md rely on.
        checks = self.run_release()[1]
        for name in ('clean working tree', 'protocols', 'release number', 'game only', 'server check', 'server pins', 'signing', 'previous release', 'changelog'):
            self.assertIn(name, checks)


if __name__ == '__main__':
    unittest.main()
