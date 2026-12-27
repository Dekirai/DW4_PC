"""The parts of a release that GitHub built (docs/RELEASE.md, "Built by GitHub"): tools/android/check_apk.py,
scripts/release_github.ps1 and the rules .github/workflows/release.yml keeps. No network."""
import contextlib
import hashlib
import io
import json
import os
import re
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'android'))
import check_apk  # noqa: E402


def read(*path):
    with open(os.path.join(ROOT, *path), encoding='utf-8') as f:
        return f.read()


class CheckApk(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.path = lambda name: os.path.join(folder.name, name)
        self.files = {'AndroidManifest.xml': b'manifest', 'lib/arm64-v8a/libmain.so': b'\x7fELF' * 5000}
        self.unsigned = self.apk('unsigned.apk', self.files)
        self.model = self.path('model')
        with open(self.model, 'wb') as f:
            f.write(b'DW4FORM1' * 100)
        self.sha = hashlib.sha256(b'DW4FORM1' * 100).hexdigest()

    def apk(self, name, files):
        with zipfile.ZipFile(self.path(name), 'w') as z:
            for file, data in files.items():
                z.writestr(zipfile.ZipInfo(file), data)
        return self.path(name)

    def run_it(self, *arguments):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = check_apk.main(list(arguments))
        return code, out.getvalue()

    def test_the_model_is_added_and_nothing_else_moves(self):
        out = self.path('out.apk')
        self.assertEqual(self.run_it('--add', self.model, self.unsigned, out)[0], 0)
        with zipfile.ZipFile(self.unsigned) as a, zipfile.ZipFile(out) as b:
            self.assertEqual([(i.filename, i.header_offset) for i in a.infolist()], [(i.filename, i.header_offset) for i in b.infolist()][:-1])
        self.assertEqual(self.run_it(self.unsigned, out, '--model-sha256', self.sha)[0], 0)
        again = self.path('again.apk')
        self.run_it('--add', self.model, self.unsigned, again)
        with open(out, 'rb') as a, open(again, 'rb') as b:
            self.assertEqual(a.read(), b.read())
        with self.assertRaises(ValueError):
            check_apk.add_model(self.model, out, self.path('twice.apk'))
        # The hash the public code names is another one: a player's check says so.
        code, text = self.run_it(self.unsigned, out)
        self.assertEqual((code, 'not the file the public code names' in text), (1, True))

    def test_every_other_difference_is_named(self):
        with open(self.model, 'rb') as f:
            files = dict(self.files, **{check_apk.MODEL: f.read()})
        check = lambda changed: self.run_it(self.unsigned, self.apk('signed.apk', changed), '--model-sha256', self.sha)
        self.assertEqual(check(files)[0], 0)
        self.assertIn('different: lib/arm64-v8a/libmain.so', check(dict(files, **{'lib/arm64-v8a/libmain.so': b'x'}))[1])
        self.assertIn('only in the second: classes2.dex', check(dict(files, **{'classes2.dex': b'x'}))[1])
        self.assertIn('only in the first: AndroidManifest.xml', check({n: d for n, d in files.items() if n != 'AndroidManifest.xml'})[1])
        self.assertIn('missing', check(self.files)[1])

    def test_two_unsigned_apks(self):
        self.assertEqual(self.run_it('--same', self.unsigned, self.apk('same.apk', self.files))[0], 0)
        self.assertEqual(self.run_it('--same', self.unsigned, self.apk('other.apk', dict(self.files, more=b'')))[0], 1)
        self.assertEqual(self.run_it('--nothing')[0], 2)


@unittest.skipUnless(os.name == 'nt', 'Windows PowerShell')
class Functions(unittest.TestCase):
    def test_what_the_owners_pc_asks_for(self):
        script = (". '%s'; $form = Get-FormFile '%s'; ConvertTo-Json @{ form = $form; none = (Get-FormFileProblem '' $form); "
                  "other = (Get-FormFileProblem '%s' $form); arguments = (Get-ProvenanceArguments 'x.zip' '1.2.3' 'abc'); names = (Get-GitHubFileNames '1.2.3') }"
                  % (os.path.join(ROOT, 'scripts', 'release_github.ps1'), ROOT, os.path.abspath(__file__)))
        done = subprocess.run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command', script], capture_output=True, text=True, stdin=subprocess.DEVNULL)
        self.assertEqual((done.returncode, done.stderr), (0, ''))
        found = json.loads(done.stdout)
        self.assertEqual((found['form']['Name'], found['form']['Sha256']), ('kuzuhamon.dw4form', check_apk.model_hash()))
        self.assertIn('no kuzuhamon.dw4form', found['none'])
        self.assertIn('bytes', found['other'])
        self.assertEqual(found['names'], ['DW4_PC-1.2.3-windows-x64.zip', 'DW4_PC-1.2.3-android-arm64-unsigned.apk'])
        asked = dict(zip(found['arguments'][3::2], found['arguments'][4::2]))
        self.assertEqual(asked, {'--repo': 'Dekirai/DW4_PC', '--signer-workflow': 'Dekirai/DW4_PC/.github/workflows/release.yml', '--source-ref': 'refs/tags/v1.2.3',
                                 '--source-digest': 'abc', '--signer-digest': 'abc', '--format': 'json'})
        self.assertEqual(found['arguments'][-1], '--deny-self-hosted-runners')

    def test_the_run_that_built_a_file(self):
        def link(answer):
            script = ". '%s'; Get-GitHubRunLink ([Console]::In.ReadToEnd())" % os.path.join(ROOT, 'scripts', 'release_github.ps1')
            done = subprocess.run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command', script], input=json.dumps(answer), capture_output=True, text=True)
            self.assertEqual((done.returncode, done.stderr), (0, ''))
            return done.stdout.strip()

        def verified(run):
            return [{'verificationResult': {'signature': {'certificate': {'issuer': 'https://token.actions.githubusercontent.com', 'runInvocationURI': run}}}}]
        page = 'https://github.com/Dekirai/DW4_PC/actions/runs/123456789'
        self.assertEqual(link(verified(page + '/attempts/2')), page)
        self.assertEqual(link(verified('https://github.com/someone/else/actions/runs/1/attempts/1')), '')
        self.assertEqual(link([]), '')


class Workflow(unittest.TestCase):
    def test_its_rules(self):
        text = read('.github', 'workflows', 'release.yml')
        uses = re.findall(r'uses: (\S+)(.*)', text)
        self.assertEqual(len(uses), 6)
        for action, comment in uses:
            self.assertRegex(action, r'^actions/[a-z-]+@[0-9a-f]{40}$')
            self.assertRegex(comment, r'^ # v\d+\.\d+\.\d+$')
        self.assertIn('\npermissions: {}\n', text)
        self.assertNotIn('secrets.', text)
        self.assertNotIn('pull_request', text)
        # Only the job without the repository's code may write.
        build, draft = text.split('\n  draft:\n')
        self.assertNotIn(': write', build)
        self.assertNotIn('checkout@', draft)
        self.assertNotIn('scripts/', draft)
        self.assertIn('--draft --verify-tag', draft)
        # The line at the end of the text: the owner's PC writes the same one (test_release_run.py), the player guide names it.
        self.assertIn(r"printf '\nBuilt by GitHub from commit %s: %s\n'", draft)
        self.assertIn('Built by GitHub from commit', ' '.join(read('docs', 'PLAYER_GUIDE.md').split()))
        self.assertEqual(build.count('persist-credentials: false'), build.count('checkout@'))


if __name__ == '__main__':
    unittest.main()
