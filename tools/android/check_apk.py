"""Compares the APK of a release with the one GitHub built (docs/RELEASE.md, "How a player checks a download").

    python tools/android/check_apk.py DW4_PC-<release>-android-arm64-unsigned.apk DW4_PC-<release>-android-arm64.apk

The first file is GitHub's, built from the public code of the release's tag. The second is the one players install: the
same files, the model of Kuzuhamon Maid Mode (whose SHA-256 stands in src/game/form_file.hpp) and the owner's signature.
Prints every difference and ends with exit code 1 when there is another one.

scripts/release.ps1 -FromGitHub uses this file too: `--add MODEL UNSIGNED OUT` writes OUT, UNSIGNED with the model as an
asset and every other byte of its files at its old place; `--same A B` compares two unsigned APKs.
"""
import hashlib
import os
import re
import shutil
import sys
import zipfile

MODEL = 'assets/kuzuhamon.dw4form'


def model_hash():
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'src', 'game', 'form_file.hpp')
    with open(path, encoding='utf-8') as f:
        return re.search(r'kKuzuhamonFile\{"kuzuhamon\.dw4form", \d+, "([0-9a-f]{64})"\}', f.read()).group(1)


def digests(path):
    """Name -> SHA-256 of the unpacked content."""
    result = {}
    with zipfile.ZipFile(path) as z:
        for info in z.infolist():
            if info.filename in result:
                raise ValueError('%s: two files with the name %s' % (path, info.filename))
            result[info.filename] = hashlib.sha256(z.read(info)).hexdigest()
    return result


def differences(first, second):
    a, b = digests(first), digests(second)
    return (['only in the first: ' + n for n in sorted(a.keys() - b.keys())] + ['only in the second: ' + n for n in sorted(b.keys() - a.keys())] +
            ['different: ' + n for n in sorted(a.keys() & b.keys()) if a[n] != b[n]])


def check(unsigned, signed, model=None):
    problems = [p for p in differences(unsigned, signed) if p != 'only in the second: ' + MODEL]
    found = digests(signed).get(MODEL)
    if found != (model or model_hash()):
        problems.append('%s: %s' % (MODEL, 'missing' if found is None else 'not the file the public code names'))
    return problems


def add_model(model, unsigned, out):
    with open(model, 'rb') as f:
        data = f.read()
    shutil.copyfile(unsigned, out)
    with zipfile.ZipFile(out, 'a') as z:
        if MODEL in z.namelist():
            raise ValueError('%s has the model already' % unsigned)
        # (A fixed date, the one the Android build gives its files: the same input gives the same APK. Compressed: only
        # uncompressed files need zipalign's alignment, and the others keep theirs.)
        info = zipfile.ZipInfo(MODEL, (1981, 1, 1, 1, 1, 2))
        info.compress_type = zipfile.ZIP_DEFLATED
        info.external_attr = 0
        z.writestr(info, data)


def main(arguments):
    if len(arguments) == 4 and arguments[0] == '--add':
        add_model(*arguments[1:])
        return 0
    if len(arguments) == 3 and arguments[0] == '--same':
        problems = differences(*arguments[1:])
        done = 'The two APKs hold the same files, byte for byte.'
    elif len(arguments) in (2, 4) and not arguments[0].startswith('--') and arguments[2:3] in ([], ['--model-sha256']):
        problems = check(arguments[0], arguments[1], *arguments[3:])
        done = 'The APK holds exactly the files GitHub built, and the model the public code names.'
    else:
        print(__doc__)
        return 2
    print('\n'.join(problems) if problems else done)
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
