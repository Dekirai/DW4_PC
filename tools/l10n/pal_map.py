#!/usr/bin/env python3
"""Write data/lang/pal_map.tsv: how the game builds "Deutsch (PAL)", "Español (PAL)" and
"Italiano (PAL)" from the player's own PAL PlayStation 2 disc (SLES-53405).

    python -I tools/l10n/pal_map.py --iso <the PS2 image> --data <extracted GC disc> \
        --source work/l10n/source/game_en.tsv --fan data/lang/de/game.tsv \
        --l10n-tool build/Game/dw4_l10n.exe --out data/lang/pal_map.tsv --work work/l10n_ps2/map \
        [--overrides de=local/l10n/ps2_overrides_de.tsv] [--glossary de=local/l10n/ps2_glossary_de.tsv] \
        [--langs de,es,it] [--low-priority]

The catalogs are those of ps2_pal_import.py (alignment, checks, overrides, glossary, the wrap / lint
loop; the shipped fan translation as --fan for German). The map describes every row of each one
without its text: where the official line lies on the disc (`<stage>/<mswkName>` in the language's
stage pack, `db:<table>:<row>:<column>` in the database pack), the fan row it keeps instead, the
edits as positions (moved line breaks; for a fan row with glossary terms, the term as a place on
the disc), the flags, and hashes: of the PS2 English at that place (the disc check), of the text
before the edits and of the result (the output check). docs/L10N_PS2.md section 8 has the format.

The map is committed (it holds no text of the disc: tests/test_pal_map.py and check_map() verify
that); the catalogs and reports under --work are derived from the game and stay local. Before it
writes the map, the tool replays it on the disc the way the game does (replay()) and requires the
game's file to be byte for byte the shipped form of ps2_pal_import.py's catalog (--ship-out).
"""
import argparse
import bisect
import difflib
import hashlib
import importlib.util
import os
import re
import sys

_spec = importlib.util.spec_from_file_location('ps2_pal_import', os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                                                            'ps2_pal_import.py'))
imp = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(imp)

LANGS = ('de', 'es', 'it')
CODES = {'de': 'de-pal', 'es': 'es-pal', 'it': 'it-pal'}
NAMES = {'de': 'Deutsch (PAL)', 'es': 'Español (PAL)', 'it': 'Italiano (PAL)'}
HEADER = 'row\tlang\tid\tenglish_hash\tsource\tbase_hash\tedits\tflags\tresult_hash\tps2_english_hash'
TITLE = ('# DW4_PC PAL import map (tools/l10n/pal_map.py, docs/L10N_PS2.md 8): how the game builds its PAL languages from\n'
         '# the player\'s own PAL PlayStation 2 disc. Disc places, edits as positions and hashes; no text of the disc.\n')
LOCATION = re.compile(r'^(db:[A-Za-z0-9_]+:\d+:[A-Z]+|[a-z0-9_]+/[A-Za-z0-9_]+)$')
FLAGS = re.compile(r'^(-|squeeze=0\.\d\d|)$')
HASH = re.compile(r'^([0-9a-f]{16}|-|=)$')
PART = re.compile(r'^(w[sb]*|d\d+\.\d+@(db:[A-Za-z0-9_]+:\d+:[A-Z]+|[a-z0-9_]+/[A-Za-z0-9_]+))$')


class MapError(ValueError):
    pass


def h16(text):
    return hashlib.sha256(text.encode('utf-8')).hexdigest()[:16]


WORD = re.compile(r'(?: |\{BR\})+|((?:(?! |\{BR\}).)+)', re.S)


def words_of(text):
    """The words of a token-form text: (start, end, word) of each run between spaces and {BR}s."""
    return [(m.start(1), m.end(1), m.group(1)) for m in WORD.finditer(text) if m.group(1) is not None]


class Corpus:
    """The texts of one language variant as one string, for finding a glossary term on the disc."""

    def __init__(self, texts):
        self.keys, self.starts, pieces, at = [], [], [], 0
        for key, text in texts.items():
            if not LOCATION.match(key):
                continue
            self.keys.append(key)
            self.starts.append(at)
            pieces.append(text)
            at += len(text) + 1
        self.joined = '\x00'.join(pieces)

    def find(self, piece):
        at = self.joined.find(piece)
        if at < 0:
            return None
        i = bisect.bisect_right(self.starts, at) - 1
        return self.keys[i], at - self.starts[i]


def parts_of(text, corpus):
    """The replacement `text` as parts: 'w' + s / b for spaces and {BR}s, 'd<from>.<len>@<place>' for
    a piece of a disc text (the longest found first). None when a piece is neither."""
    parts, i = [], 0
    while i < len(text):
        if text[i] == ' ' or text.startswith('{BR}', i):
            letters = ''
            while i < len(text) and (text[i] == ' ' or text.startswith('{BR}', i)):
                letters += 's' if text[i] == ' ' else 'b'
                i += 1 if text[i] == ' ' else 4
            parts.append('w' + letters)
            continue
        if corpus is None:
            return None
        end = len(text)
        while end > i:
            found = corpus.find(text[i:end])
            if found:
                parts.append('d%d.%d@%s' % (found[1], end - i, found[0]))
                i = end
                break
            end -= 1
        else:
            return None
    return parts or ['w']


def make_edits(base, final, corpus=None):
    """The edits from `base` to `final` ('pos,len,part,...' items, positions in characters of the
    token form), or None when they need words (corpus None: line breaks and spaces only). The words
    are compared first; every stretch between two kept words that changed is one edit."""
    wa, wb = words_of(base), words_of(final)
    items = []

    def edit(a0, a1, b0, b1):
        if base[a0:a1] == final[b0:b1]:
            return True
        parts = parts_of(final[b0:b1], corpus)
        if parts is None:
            return False
        items.append('%d,%d,%s' % (a0, a1 - a0, ','.join(parts)))
        return True

    pa = pb = 0
    matcher = difflib.SequenceMatcher(None, [w[2] for w in wa], [w[2] for w in wb], autojunk=False)
    for op, i1, i2, j1, j2 in matcher.get_opcodes():
        if op != 'equal':
            continue
        for k in range(i2 - i1):
            word_a, word_b = wa[i1 + k], wb[j1 + k]
            if not edit(pa, word_a[0], pb, word_b[0]):
                return None
            pa, pb = word_a[1], word_b[1]
    if not edit(pa, len(base), pb, len(final)):
        return None
    return ' '.join(items)


def apply_edits(base, edits, texts):
    """The text the edits make of `base` (the game's rule, pal_import.cpp apply_edits); `texts` gives
    a place's token-form text. Raises MapError for edits that do not fit."""
    out, at = [], 0
    for item in edits.split(' ') if edits else []:
        cells = item.split(',')
        if len(cells) < 3:
            raise MapError('bad edit ' + item)
        pos, length = int(cells[0]), int(cells[1])
        if pos < at or pos + length > len(base):
            raise MapError('edit outside its text: ' + item)
        out.append(base[at:pos])
        for part in cells[2:]:
            if part.startswith('w'):
                out.append(''.join(' ' if c == 's' else '{BR}' for c in part[1:]))
            else:
                span, place = part[1:].split('@', 1)
                start, size = (int(x) for x in span.split('.'))
                text = texts(place)
                if text is None or start + size > len(text):
                    raise MapError('edit names a missing piece: ' + part)
                out.append(text[start:start + size])
        at = pos + length
    out.append(base[at:])
    return ''.join(out)


def fan_rows_by_key(path):
    """{(id, english_hash): (translation, flags)} and the keys in order, of a shipped fan catalog."""
    _, header, rows = imp.read_tsv(path)
    if not header or len(header) < 2 or header[1] != 'english_hash':
        raise MapError('%s: not in the shipped form (id, english_hash, translation, flags)' % path)
    out, order = {}, []
    for cells in rows:
        cells = cells + [''] * (4 - len(cells))
        key = (cells[0], cells[1])
        if key not in out:
            order.append(key)
        out[key] = (cells[2], cells[3])
    return out, order


def map_rows(lang, result, fan):
    """The map rows of one language: [id, english_hash, source, base_hash, edits, flags, result_hash,
    ps2_english_hash] per catalog row."""
    texts, eng = result.ps2[result.variant], result.ps2['eng']
    first_place = {}
    for key, text in texts.items():
        if LOCATION.match(key):
            first_place.setdefault(text, key)
    corpus = Corpus(texts)
    out = []
    for row in result.rows:
        english_hash = imp.row_hash(row)
        if row.origin == 'ps2':
            off = None
            for candidate in [row.text] + [t for t, _ in getattr(result_aligned(result, row.english), 'variants', [])]:
                place = first_place.get(candidate)
                if place is None:
                    continue
                edits = make_edits(candidate, row.text) if candidate != row.text else ''
                if edits is not None:
                    off = (place, candidate, edits)
                    break
            if off is None:
                raise MapError('%s: no place on the disc gives "%s" (%s)' % (lang, row.english, row.id or 'content'))
            place, base, edits = off
            ps2_hash = h16(eng[place]) if place in eng else '-'
            # (No edits: the result's hash checks the text; the PS2 English as the catalog's: '='.)
            out.append([row.id, english_hash, place, h16(base) if edits else '-', edits, row.flags, h16(row.text),
                        '=' if ps2_hash == english_hash else ps2_hash])
            continue
        plain = fan.get((row.id, english_hash))
        if plain is None:
            raise MapError('%s: fan row %s %s is not in the fan catalog' % (lang, row.id or 'content', english_hash))
        if row.text == plain[0] and row.flags == plain[1]:
            out.append([row.id, english_hash, 'fan', '-', '', '-', '-', '-'])
            continue
        edits = make_edits(plain[0], row.text, corpus)
        if edits is None:
            raise MapError('%s: the glossary terms of "%s" are not on the disc' % (lang, row.english))
        out.append([row.id, english_hash, 'fan', h16(plain[0]), edits, row.flags, h16(row.text), '-'])
    return out


def result_aligned(result, english):
    return result.aligned.get(english) if hasattr(result, 'aligned') else None


def replay(lang, rows, texts, eng, fan, fan_order, revision):
    """The game's import of one language from the map rows (src/i18n/pal_import.cpp does the same):
    the shipped catalog's text and the count of rows whose hashes failed."""
    with_fan = fan is not None
    lines = [imp.shipped_title(lang, with_fan)]
    if revision:
        lines.append('# revision=' + revision)
    lines.append('id\tenglish_hash\ttranslation\tflags')
    failed, named = 0, set()
    for rid, english_hash, source, base_hash, edits, flags, result_hash, ps2_hash in rows:
        named.add((rid, english_hash))
        fan_row = fan.get((rid, english_hash)) if fan else None
        if source == 'fan':
            if fan_row is None:
                continue
            if base_hash == '-':
                lines.append('\t'.join((rid, english_hash, fan_row[0], fan_row[1])))
                continue
            text = None
            if h16(fan_row[0]) == base_hash:
                try:
                    text = apply_edits(fan_row[0], edits, texts.get)
                except MapError:
                    text = None
            if text is None or h16(text) != result_hash:
                failed += 1
                lines.append('\t'.join((rid, english_hash, fan_row[0], fan_row[1])))
            else:
                lines.append('\t'.join((rid, english_hash, text, flags)))
            continue
        base = texts.get(source)
        text = None
        want_eng = english_hash if ps2_hash == '=' else ps2_hash
        if (base is not None and (base_hash == '-' or h16(base) == base_hash)
                and (want_eng == '-' or h16(eng.get(source, '')) == want_eng)):
            try:
                text = apply_edits(base, edits, texts.get)
            except MapError:
                text = None
        if text is None or h16(text) != result_hash:
            failed += 1
            if fan_row is not None:
                lines.append('\t'.join((rid, english_hash, fan_row[0], fan_row[1])))
            continue
        lines.append('\t'.join((rid, english_hash, text, flags)))
    if fan:
        covered = {h for _, h in named}
        for key in fan_order:
            if key not in named and key[1] not in covered:
                lines.append('\t'.join((key[0], key[1]) + fan[key]))
    return '\n'.join(lines) + '\n', failed


def check_map(text):
    """Problems of a map's text: anything but places, positions, flags and hashes (the map is
    committed: it must hold no text of the disc)."""
    problems = []
    for n, line in enumerate(text.split('\n'), 1):
        if not line or line.startswith('#'):
            continue
        cells = line.split('\t')
        kind = cells[0]
        if kind == 'row':
            if line == HEADER:
                continue
            if len(cells) != 10:
                problems.append('line %d: %d cells' % (n, len(cells)))
                continue
            _, lang, rid, english_hash, source, base_hash, edits, flags, result_hash, ps2_hash = cells
            ok = (lang in LANGS and (rid == '' or LOCATION.match(rid)) and re.match(r'^[0-9a-f]{16}$', english_hash)
                  and (source == 'fan' or LOCATION.match(source)) and HASH.match(base_hash) and FLAGS.match(flags)
                  and HASH.match(result_hash) and HASH.match(ps2_hash))
            for item in edits.split(' ') if edits else []:
                parts = item.split(',')
                if len(parts) < 3 or not parts[0].isdigit() or not parts[1].isdigit() or not all(PART.match(p) for p in parts[2:]):
                    ok = False
            if not ok:
                problems.append('line %d: not a map row' % n)
        elif kind == 'revision':
            if len(cells) != 2 or not re.match(r'^[0-9a-f]{1,64}$', cells[1]):
                problems.append('line %d: bad revision' % n)
        elif kind == 'disc':
            if len(cells) != 2 or not re.match(r'^[A-Z]{4}_\d{3}\.\d{2}$', cells[1]):
                problems.append('line %d: bad disc' % n)
        elif kind == 'dbstage':
            if len(cells) != 2 or not re.match(r'^[a-z0-9_]+$', cells[1]):
                problems.append('line %d: bad dbstage' % n)
        elif kind == 'fan':
            if len(cells) != 3 or cells[1] not in LANGS or not re.match(r'^[0-9a-f]{64}$', cells[2]):
                problems.append('line %d: bad fan line' % n)
        elif kind == 'language':
            if (len(cells) != 7 or cells[1] not in LANGS or cells[2] != CODES[cells[1]] or cells[3] != NAMES[cells[1]]
                    or cells[4] not in imp.LANGS.values() or not cells[5].isdigit() or not re.match(r'^[0-9a-f]{64}$', cells[6])):
                problems.append('line %d: bad language line' % n)
        else:
            problems.append('line %d: unknown line' % n)
    return problems


def write_map(path, revision, serial, db_stage, fan_sha, languages):
    """languages: [(lang, variant, rows, output text)]."""
    lines = [TITLE.rstrip('\n'), 'revision\t' + revision, 'disc\t' + serial, 'dbstage\t' + db_stage]
    if fan_sha:
        lines.append('fan\tde\t' + fan_sha)
    for lang, variant, rows, output in languages:
        lines.append('\t'.join(('language', lang, CODES[lang], NAMES[lang], variant, str(len(rows)),
                                hashlib.sha256(output.encode('utf-8')).hexdigest())))
    lines.append(HEADER)
    for lang, _, rows, _ in languages:
        lines.extend('\t'.join(['row', lang] + row) for row in rows)
    text = '\n'.join(lines) + '\n'
    problems = check_map(text)
    if problems:
        raise MapError('the map would hold more than places and hashes: ' + '; '.join(problems[:5]))
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)
    return text


def option_map(values, name):
    out = {}
    for value in values or []:
        lang, _, path = value.partition('=')
        if lang not in LANGS or not path:
            raise MapError('--%s takes <lang>=<file> (lang de, es or it)' % name)
        out[lang] = path
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--iso', required=True)
    ap.add_argument('--data', required=True, help='the extracted GameCube disc')
    ap.add_argument('--source', required=True, help='the English corpus (dw4_l10n export)')
    ap.add_argument('--fan', required=True, help="German: the shipped fan translation (data/lang/de/game.tsv)")
    ap.add_argument('--out', required=True, help='the map (data/lang/pal_map.tsv)')
    ap.add_argument('--work', required=True, help='a local folder for the catalogs, the reports and the expected files')
    ap.add_argument('--l10n-tool')
    ap.add_argument('--overrides', action='append', metavar='LANG=FILE')
    ap.add_argument('--glossary', action='append', metavar='LANG=FILE')
    ap.add_argument('--langs', default=','.join(LANGS))
    ap.add_argument('--low-priority', action='store_true')
    args = ap.parse_args(argv)
    if args.low_priority:
        imp.low_priority()
    overrides, glossaries = option_map(args.overrides, 'overrides'), option_map(args.glossary, 'glossary')
    langs = [lang for lang in args.langs.split(',') if lang]
    if any(lang not in LANGS for lang in langs):
        raise MapError('--langs: de, es, it')
    fan, fan_order = fan_rows_by_key(args.fan)
    with open(args.fan, 'rb') as f:
        fan_sha = hashlib.sha256(f.read()).hexdigest()
    languages, revision, serial, status = [], '', None, 0
    for lang in langs:
        folder = os.path.join(args.work, lang)
        os.makedirs(folder, exist_ok=True)
        run_args = imp.parser().parse_args([
            '--iso', args.iso, '--data', args.data, '--source', args.source, '--lang', lang,
            '--out', os.path.join(folder, 'game.tsv'), '--ship-out', os.path.join(folder, 'expected.tsv'),
            '--report', os.path.join(folder, 'report.txt')]
            + (['--fan', args.fan] if lang == 'de' else [])
            + (['--l10n-tool', args.l10n_tool] if args.l10n_tool else [])
            + (['--overrides', overrides[lang]] if lang in overrides else [])
            + (['--glossary', glossaries[lang]] if lang in glossaries else []))
        result = run_with_alignment(run_args)
        status |= result.status
        revision, serial, db_stage = result.revision, result.serial, result.db_stage
        rows = map_rows(lang, result, fan if lang == 'de' else {})
        with open(run_args.ship_out, encoding='utf-8', newline='') as f:
            expected = f.read()
        texts, eng = result.ps2[result.variant], result.ps2['eng']
        output, failed = replay(lang, rows, texts, eng, fan if lang == 'de' else None, fan_order, revision)
        if failed or output != expected:
            raise MapError('%s: the replayed map differs from the catalog (%d rows failed their hashes)' % (lang, failed))
        languages.append((lang, result.variant, rows, output))
        print('%s: %d map rows, %d official, %d fan (%d with edits); the replay gives the catalog byte for byte' % (
            lang, len(rows), sum(1 for r in rows if r[2] != 'fan'), sum(1 for r in rows if r[2] == 'fan'),
            sum(1 for r in rows if r[2] == 'fan' and r[3] != '-')), flush=True)
    if not serial:
        raise MapError('the image has no SYSTEM.CNF naming its executable')
    write_map(args.out, revision, serial, db_stage, fan_sha if 'de' in langs else '', languages)
    print('%s written' % args.out)
    return status


def run_with_alignment(run_args):
    """imp.run with the alignment kept (map_rows looks at a text's official variants)."""
    kept = {}
    original = imp.align

    def align(*a, **k):
        kept['aligned'] = original(*a, **k)
        return kept['aligned']

    imp.align = align
    try:
        result = imp.run(run_args)
    finally:
        imp.align = original
    result.aligned = kept.get('aligned', {})
    return result


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (MapError, imp.FormatError, OSError, RuntimeError, UnicodeError) as e:
        print('pal_map: %s' % e, file=sys.stderr)
        sys.exit(1)
