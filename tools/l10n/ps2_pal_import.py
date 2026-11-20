#!/usr/bin/env python3
"""Build a language catalog (game.tsv) from the official text of the PAL
PlayStation 2 release (SLES-53405: English, German, Spanish, Italian).

    python -I tools/l10n/ps2_pal_import.py --iso <the player's PS2 image> \
        --data <extracted GameCube disc> --source work/l10n/source/game_en.tsv \
        --lang de --fan local/lang/de/game_fan.tsv --out local/lang/de/game.tsv \
        --l10n-tool build/Game/dw4_l10n.exe [--overrides FILE] [--glossary FILE] \
        [--report FILE] [--ship-out FILE] [--accept-reworded] [--language-ini NAME] [--low-priority]

docs/L10N_PS2.md describes the formats and the method; in short:

* The PS2 image is read in place (ISO 9660, the CRI AFS archives, the IGB
  documents by offset): nothing is extracted or written next to it. The
  GameCube disc (the extracted folder every l10n tool takes as --data) gives
  each catalog text its sources (`<stage>/<mswkName>` pack strings and
  `db:<table>:<row>:<column>` database cells).
* Every catalog text of the --source export (dw4_l10n export) is looked up at
  its sources on the PS2 `eng` pack; when that English is the same (exactly,
  or after quote / white space normalization, or in letters and digits; or
  the same text stands elsewhere on the disc; or the PS2 only added the
  words "button" / "stick" / "the" after a button glyph, or changed an
  article or "when" / "as"), the language pack's text at the same place is
  taken. Several different translations of one English text give a content
  row (the most frequent one) and `<stage>/<mswkName>` id rows for the others.
* Left to the --fan catalog (else English): memory card texts whose PS2
  English differs (the PAL ones describe the PS2 card), card names (no
  translation on the disc), texts the PS2 reworded (unless --accept-reworded),
  texts without a counterpart, texts with platform cells, other button / icon
  tokens, other numbers or other Greek rank letters than the English, and
  texts the lint rejects. A string is never mixed: it is the official text or
  the fan text.
* --overrides (a local list: English text, then `fan`, `official` or
  `place:<id>`) settles single texts by hand; --glossary (local: regular
  expression, then replacement) puts the official terms into the fan rows
  that stand in for official texts.
* With --l10n-tool the catalog goes through `dw4_l10n wrap` and `lint`: an
  official text keeps its words; only its line breaks move where a box needs
  it (never through a hyphenated word), then a squeeze flag where the lint
  asks for one; a text that still does not pass falls back to the fan row.
  The exit status is 1 when the final lint does not pass.
* --fan takes the full form or the shipped one (data/lang/de/game.tsv: its
  rows get their English text back from the export by hash). --ship-out
  writes the result in the shipped form too: byte for byte what the game's
  own import makes from the map (tools/l10n/pal_map.py, docs/L10N_PS2.md 8).

The notes column says where a row came from (`ps2 <match>` or `fan`); the
--report file lists every decision. Everything this tool writes is derived
from the game: keep it local (local/, work/). The tool holds no game text.
"""
import argparse
import collections
import difflib
import hashlib
import os
import re
import struct
import subprocess
import sys
import tempfile
import unicodedata

SECTOR = 2048
MAX_MEMBER = 64 * 1024 * 1024
LANGS = {'de': 'ger', 'es': 'spn', 'it': 'ita'}
LANGUAGE_NAMES = {'de': 'German', 'es': 'Spanish', 'it': 'Italian'}
DB_COLUMNS = ('NAME', 'TXT', 'EXPLANATION')
PACK_PATH = re.compile(r'^([^/]+)/separate/([a-z]+)_pack\.igb$')


class FormatError(ValueError):
    pass


# ----------------------------------------------------------------------------- files by offset

class Region:
    """A bounded, read-only view [base, base + size) of an open binary file."""

    def __init__(self, f, base, size):
        self.f, self.base, self.size = f, base, size

    def read(self, offset, length):
        if offset < 0 or length < 0 or offset > self.size or length > self.size - offset:
            raise FormatError('read outside its region')
        self.f.seek(self.base + offset)
        data = self.f.read(length)
        if len(data) != length:
            raise FormatError('file ended inside a region')
        return data


def file_size(f):
    f.seek(0, os.SEEK_END)
    return f.tell()


def iso_files(f):
    """{UPPER-CASE PATH: (offset, size)} of every file of an ISO 9660 image."""
    total = file_size(f)
    if total < 17 * SECTOR:
        raise FormatError('too small for ISO 9660')
    f.seek(16 * SECTOR)
    pvd = f.read(SECTOR)
    if pvd[0] != 1 or pvd[1:6] != b'CD001':
        raise FormatError('no ISO 9660 primary volume descriptor')
    out = {}

    def walk(lba, size, prefix, depth):
        if depth > 8 or size > 16 * 1024 * 1024 or lba * SECTOR + size > total:
            raise FormatError('bad ISO 9660 directory')
        f.seek(lba * SECTOR)
        data = f.read(size)
        i = 0
        while i < len(data):
            n = data[i]
            if n == 0:
                i = (i // SECTOR + 1) * SECTOR
                continue
            if n < 34 or i + n > len(data):
                raise FormatError('bad ISO 9660 directory record')
            rec = data[i:i + n]
            i += n
            extent, length = struct.unpack_from('<I', rec, 2)[0], struct.unpack_from('<I', rec, 10)[0]
            name = rec[33:33 + rec[32]]
            if name in (b'\x00', b'\x01'):
                continue
            text = name.decode('ascii', 'replace').split(';')[0].rstrip('.').upper()
            if not text or text in ('.', '..') or any(c in text for c in '/\\:'):
                raise FormatError('bad ISO 9660 file name')
            if rec[25] & 2:
                walk(extent, length, prefix + text + '/', depth + 1)
            else:
                if extent * SECTOR + length > total:
                    raise FormatError('file outside the image: ' + text)
                if len(out) > 100000:
                    raise FormatError('too many files')
                out[prefix + text] = (extent * SECTOR, length)

    root = pvd[156:156 + 34]
    walk(struct.unpack_from('<I', root, 2)[0], struct.unpack_from('<I', root, 10)[0], '', 0)
    return out


class Afs:
    """A CRI AFS archive: 'AFS\\0', count, (offset, size) pairs (little-endian)."""

    def __init__(self, region):
        head = region.read(0, 8)
        if head[:4] != b'AFS\x00':
            raise FormatError('not an AFS archive')
        count = struct.unpack_from('<I', head, 4)[0]
        if count > 1 << 20:
            raise FormatError('AFS entry count too large')
        table = region.read(8, 8 * count)
        self.entries = []
        for i in range(count):
            offset, size = struct.unpack_from('<II', table, 8 * i)
            if offset > region.size or size > region.size - offset:
                raise FormatError('AFS entry outside its archive')
            self.entries.append((offset, size))
        self.region = region

    def read(self, index, limit=MAX_MEMBER):
        offset, size = self.entries[index]
        if size > limit:
            raise FormatError('AFS member too large')
        return self.region.read(offset, size)


# ----------------------------------------------------------------------------- IGB (Alchemy v6)

class Igb:
    """The parts of an IGB v6 document the importer needs: object types,
    references, object fields (parsed on demand) and memory blocks."""

    def __init__(self, data):
        try:
            self._parse(data)
        except struct.error as e:  # a field that runs past its buffer
            raise FormatError('IGB: truncated (%s)' % e) from None

    def _parse(self, data):
        if len(data) < 48:
            raise FormatError('IGB: no header')
        if struct.unpack_from('<I', data, 40)[0] == 0xFADA:
            self.o = '<'
        elif struct.unpack_from('>I', data, 40)[0] == 0xFADA:
            self.o = '>'
        else:
            raise FormatError('IGB: no 0xFADA cookie')
        self.data = data
        words = struct.unpack_from(self.o + '12I', data, 0)
        (entry_size, entry_count, otype_size, otype_count, object_size, object_count, memory_size,
         memory_count, ftype_size, ftype_count, _, version_flags) = words
        if version_flags & 0xFFFF != 6:
            raise FormatError('IGB: only version 6')
        flags = version_flags & 0xFFFF0000
        if ftype_count > 4096 or otype_count > 65536 or entry_count > 1 << 20 or object_count > 1 << 20:
            raise FormatError('IGB: counts over the limits')
        if ftype_size < 12 * ftype_count or otype_size < 24 * otype_count:
            raise FormatError('IGB: type tables smaller than their counts')
        # Field types.
        block = self._slice(48, ftype_size)
        names = 12 * ftype_count
        self.field_types = []
        for i in range(ftype_count):
            length = self._u32(block, 12 * i)
            self.field_types.append(self._name(block, names, length))
            names += length
        fields_end = 48 + ftype_size
        align = self._u32(data, fields_end)
        if align < 4:
            raise FormatError('IGB: bad alignment block')
        start = fields_end + align
        block = self._slice(start, otype_size)
        dynamic = 24 * otype_count
        self.types = []  # (name, parent, [(field type name, slot, size)])
        for i in range(otype_count):
            length, _, _, nfields = struct.unpack_from(self.o + '4I', block, 24 * i)
            parent = struct.unpack_from(self.o + 'i', block, 24 * i + 16)[0]
            name = self._name(block, dynamic, length)
            dynamic += length
            if parent >= i or nfields > (len(block) - dynamic) // 6:
                raise FormatError('IGB: bad object type')
            fields = []
            for _ in range(nfields):
                ftype, slot, size = struct.unpack_from(self.o + '3H', block, dynamic)
                if ftype >= ftype_count:
                    raise FormatError('IGB: unknown field type')
                fields.append((self.field_types[ftype], slot, size))
                dynamic += 6
            self.types.append((name, parent, fields))
        cursor = start + otype_size
        if not flags & 0x20000000:
            raise FormatError('IGB: non-shared directory entries')
        for bit in (0x40000000, 0x10000000):  # external directories, memory pool names
            if flags & bit:
                cursor += self._sized(cursor)
        # Directory entries.
        entries = []
        position, end = cursor, cursor + entry_size
        self._slice(cursor, entry_size)
        for _ in range(entry_count):
            type_index = self._u32(data, position)
            fields, length = self._record(position, type_index)
            entries.append((self.types[type_index][0], fields))
            position += length
        if position != end:
            raise FormatError('IGB: directory size')
        cursor = end
        # The reference index.
        size = self._sized(cursor)
        count = self._u32(data, cursor + 4)
        if count != object_count + memory_count or size != 8 + 2 * count:
            raise FormatError('IGB: reference index')
        self.refs = []  # (True, object index) or (False, memory index)
        self.objects = []  # [type index, record offset, fields or None]
        memory_sizes = []
        for i in range(count):
            entry = struct.unpack_from(self.o + 'H', data, cursor + 8 + 2 * i)[0]
            if entry >= len(entries):
                raise FormatError('IGB: reference to an unknown entry')
            kind, fields = entries[entry]
            if kind == 'igObjectDirEntry':
                self.refs.append((True, len(self.objects)))
                self.objects.append([self._field_u32(fields, 11), 0, None])
            elif kind == 'igMemoryDirEntry':
                self.refs.append((False, len(memory_sizes)))
                memory_sizes.append(self._field_u32(fields, 7))
            else:
                raise FormatError('IGB: unsupported directory entry ' + kind)
        cursor += size
        self.info_list = None
        if flags & 0x80000000:
            root = self._u32(data, cursor)
            cursor += 4
            self.info_list = None if root == 0xFFFFFFFF else root
        # Objects (their fields are parsed when asked for).
        position, end = cursor, cursor + object_size
        self._slice(cursor, object_size)
        for obj in self.objects:
            if obj[0] >= len(self.types) or self._u32(data, position) != obj[0]:
                raise FormatError('IGB: object record type')
            length = self._u32(data, position + 4)
            if length < 8 or position + length > end:
                raise FormatError('IGB: object record length')
            obj[1] = position
            position += length
        if position != end:
            raise FormatError('IGB: object block size')
        cursor = end
        # Memory blocks.
        self.memories = []
        for size in memory_sizes:
            padded = (size + 3) & ~3
            self._slice(cursor, padded)
            self.memories.append((cursor, size))
            cursor += padded
        if cursor > len(data):
            raise FormatError('IGB: memory block outside the input')

    # -- helpers
    def _slice(self, offset, length):
        if offset < 0 or length < 0 or offset + length > len(self.data):
            raise FormatError('IGB: truncated')
        return memoryview(self.data)[offset:offset + length]

    def _u32(self, buf, offset):
        if offset + 4 > len(buf):
            raise FormatError('IGB: truncated')
        return struct.unpack_from(self.o + 'I', buf, offset)[0]

    def _sized(self, offset):
        size = self._u32(self.data, offset)
        self._slice(offset, size)
        if size < 8:
            raise FormatError('IGB: short block')
        return size

    @staticmethod
    def _name(block, offset, length):
        if length == 0 or length > 4096 or offset + length > len(block):
            raise FormatError('IGB: bad type name')
        raw = bytes(block[offset:offset + length])
        if raw[-1] != 0:
            raise FormatError('IGB: type name not terminated')
        return raw.rstrip(b'\x00').decode('latin-1')

    def _record(self, offset, type_index):
        if type_index >= len(self.types):
            raise FormatError('IGB: unknown record type')
        length = self._u32(self.data, offset + 4)
        fields, position = {}, 8
        for ftype, slot, size in self.types[type_index][2]:
            if ftype == 'igStringMetaField':
                size = 4 + self._u32(self.data, offset + position)
            fields[slot] = (ftype, offset + position, size)
            position += (size + 3) & ~3
        if position != length:
            raise FormatError('IGB: record size disagrees with its fields')
        self._slice(offset, length)
        return fields, length

    def _field_u32(self, fields, slot):
        if slot not in fields or fields[slot][2] != 4:
            raise FormatError('IGB: directory field %d' % slot)
        return self._u32(self.data, fields[slot][1])

    # -- objects
    def _object(self, ref):
        if ref is None or ref >= len(self.refs) or not self.refs[ref][0]:
            raise FormatError('IGB: not an object reference')
        obj = self.objects[self.refs[ref][1]]
        if obj[2] is None:
            obj[2] = self._record(obj[1], obj[0])[0]
        return obj

    def type_name(self, ref):
        return self.types[self._object(ref)[0]][0]

    def is_a(self, ref, name):
        index, seen = self._object(ref)[0], 0
        while index >= 0:
            seen += 1
            if seen > len(self.types):
                raise FormatError('IGB: cyclic type ancestry')
            if self.types[index][0] == name:
                return True
            index = self.types[index][1]
        return False

    def object_refs(self, name):
        """References of the objects whose type is exactly `name`."""
        out = []
        for ref, (is_object, index) in enumerate(self.refs):
            if is_object and self.types[self.objects[index][0]][0] == name:
                out.append(ref)
        return out

    def _field(self, ref, slot, kind=None):
        field = self._object(ref)[2].get(slot)
        if field is None or (kind and field[0] != kind):
            return None
        return field

    def string(self, ref, slot):
        """An inline string's bytes without its NUL terminator, or None."""
        field = self._field(ref, slot, 'igStringMetaField')
        if not field:
            return None
        _, offset, size = field
        raw = bytes(self.data[offset + 4:offset + size])
        return raw.rstrip(b'\x00')

    def scalar(self, ref, slot, fmt):
        field = self._field(ref, slot)
        if not field or field[2] != struct.calcsize(fmt):
            raise FormatError('IGB: field %d is not a %s' % (slot, fmt))
        return struct.unpack_from(self.o + fmt, self.data, field[1])[0]

    def ref(self, ref, slot):
        field = self._field(ref, slot, 'igObjectRefMetaField')
        if not field:
            return None
        value = self._u32(self.data, field[1])
        if value == 0xFFFFFFFF:
            return None
        self._object(value)
        return value

    def memory(self, ref, slot):
        field = self._field(ref, slot, 'igMemoryRefMetaField')
        if not field:
            return b''
        value = self._u32(self.data, field[1])
        if value == 0xFFFFFFFF:
            return b''
        if value >= len(self.refs) or self.refs[value][0]:
            raise FormatError('IGB: not a memory reference')
        offset, size = self.memories[self.refs[value][1]]
        return bytes(self.data[offset:offset + size])

    def elements(self, ref):
        """The elements of an igObjectList (None for null ones)."""
        if ref is None or not self.is_a(ref, 'igObjectList'):
            return []
        count, capacity = self.scalar(ref, 2, 'I'), self.scalar(ref, 3, 'I')
        data = self.memory(ref, 4)
        if count > capacity or 4 * count > len(data):
            raise FormatError('IGB: bad object list')
        out = []
        for i in range(count):
            value = struct.unpack_from(self.o + 'I', data, 4 * i)[0]
            if value == 0xFFFFFFFF:
                out.append(None)
            else:
                self._object(value)
                out.append(value)
        return out

    def list(self, ref, slot):
        return self.elements(self.ref(ref, slot))


def read_catalog(doc):
    """The resource catalog (ndmw.igb): ([(archive name, entries)], {logical path: (archive, entry)})."""
    setup = [r for r in doc.elements(doc.info_list) if r is not None and doc.is_a(r, 'beNDMWAfsSetupInfo')]
    if len(setup) != 1:
        raise FormatError('catalog: no single beNDMWAfsSetupInfo')
    setup = setup[0]
    archives = []
    for r in doc.list(setup, 6):
        name = (doc.string(r, 2) or b'').decode('latin-1')
        if not name.lower().endswith('.afs') or any(c in name for c in '/\\:'):
            raise FormatError('catalog: bad archive name')
        archives.append((name, doc.scalar(r, 3, 'i')))
    files = {}
    for r in doc.list(setup, 5):
        parts = [(doc.string(d, 2) or b'').decode('latin-1') for d in doc.list(r, 3) if d is not None]
        parts.append((doc.string(r, 2) or b'').decode('latin-1'))
        if any(not p or p in ('.', '..') or any(c in p for c in '/\\:') for p in parts):
            raise FormatError('catalog: bad path')
        archive, entry = doc.scalar(r, 4, 'h'), doc.scalar(r, 5, 'h')
        if entry != -1:
            if not 0 <= archive < len(archives) or not 0 <= entry < archives[archive][1]:
                raise FormatError('catalog: location out of range')
            files.setdefault('/'.join(parts), (archive, entry))
    return archives, files


class Mount:
    """A disc's resources by logical path: the catalog plus its AFS archives."""

    def __init__(self, catalog_bytes, open_region):
        self.archive_names, self.files = read_catalog(Igb(catalog_bytes))
        self.archives = []
        for name, count in self.archive_names:
            afs = Afs(open_region(name))
            if len(afs.entries) != count:
                raise FormatError('archive %s: %d entries, the catalog says %d' % (name, len(afs.entries), count))
            self.archives.append(afs)

    def read(self, path):
        archive, entry = self.files[path]
        return self.archives[archive].read(entry)


def mount_iso(f):
    """A PS2 image: NDMW.IGB and the archives are ISO 9660 files of its root."""
    files = iso_files(f)

    def find(name):
        found = files.get(name.upper())
        if not found:
            raise FormatError('the image has no ' + name)
        return found

    offset, size = find('NDMW.IGB')
    if size > MAX_MEMBER:
        raise FormatError('NDMW.IGB too large')
    return Mount(Region(f, offset, size).read(0, size), lambda name: Region(f, *find(name)))


def iso_serial(f):
    """The executable SYSTEM.CNF boots ('SLES_534.05'), or None."""
    found = iso_files(f).get('SYSTEM.CNF')
    if not found or found[1] > 4096:
        return None
    text = Region(f, *found).read(0, found[1]).decode('latin-1')
    m = re.search(r'BOOT2\s*=\s*cdrom0:\\([^;\r\n]+)', text)
    return m.group(1).upper() if m else None


def mount_folder(root, handles):
    """An extracted GameCube disc: <root>/files/ndmw.igb (or <root>/ndmw.igb) and the archives."""
    data = os.path.join(root, 'files') if os.path.isdir(os.path.join(root, 'files')) else root
    listing = {n.lower(): n for n in os.listdir(data)}

    def open_file(name):
        real = listing.get(name.lower())
        if not real:
            raise FormatError('%s has no %s' % (data, name))
        f = open(os.path.join(data, real), 'rb')
        handles.append(f)
        return Region(f, 0, file_size(f))

    catalog = open_file('ndmw.igb')
    return Mount(catalog.read(0, min(catalog.size, MAX_MEMBER)), open_file)


# ----------------------------------------------------------------------------- game text

def pack_texts(doc):
    """[(font info name, list index, string name, UTF-16 text)] of a language pack."""
    out = []
    for info in doc.object_refs('beFontInfo'):
        fname = (doc.string(info, 2) or b'').decode('latin-1')
        for index, item in enumerate(doc.list(info, 7)):
            if item is None:
                continue
            name = (doc.string(item, 2) or b'').decode('latin-1')
            raw = doc.memory(item, 3)
            text = raw[:len(raw) // 2 * 2].decode('utf-16-le', 'replace').split('\x00')[0]
            out.append((fname, index, name, text))
    return out


def db_cells(doc):
    """{'db:<table>:<row>:<column>': raw bytes} of the database display columns."""
    out = {}
    for info in doc.object_refs('beDBManagerInfo'):
        table = (doc.string(info, 2) or b'').decode('latin-1')
        base = doc.ref(info, 7)
        if base is None:
            continue
        names = [(doc.string(n, 2) or b'').decode('latin-1') if n is not None else '?' for n in doc.list(base, 12)]
        values = doc.list(base, 13)
        if not names:
            continue
        for row in range(len(values) // len(names)):
            for column, name in enumerate(names):
                if name in DB_COLUMNS:
                    value = values[row * len(names) + column]
                    out['db:%s:%d:%s' % (table, row, name)] = (doc.string(value, 2) or b'') if value is not None else b''
    return out


TOKENS = {
    0x226A: 'A', 0x226B: 'B', 0x2220: 'B2', 0x2252: 'X', 0x2312: 'Y', 0x22A5: 'START', 0x221A: 'L', 0x4E9C: 'R',
    0x2235: 'Z', 0x2261: 'DPAD', 0x2207: 'STICK', 0x5A03: 'CSTICK', 0x2208: 'I_WEAPON', 0x220B: 'I_ARMOR1',
    0x2228: 'I_ARMOR2', 0x2227: 'I_CHIP', 0x00B6: 'I_DATA', 0x2282: 'I_FIRE', 0x2283: 'I_ICE', 0x222A: 'I_THUNDER',
    0x2229: 'I_DARK', 0x2286: 'I_EQUIPPED',
}

# The game's Shift-JIS table (src/engine/ui.cpp): (first code, first code point, run length).
SJIS_RUNS = (
    (0x8140, 0x3000, 1), (0x8141, 0x3001, 2), (0x8143, 0xFF0C, 1), (0x8144, 0xFF0E, 1), (0x8145, 0x30FB, 1),
    (0x8146, 0xFF1A, 1), (0x8148, 0xFF1F, 1), (0x8149, 0xFF01, 1), (0x814F, 0xFF3E, 1), (0x8151, 0xFF3F, 1),
    (0x815B, 0x30FC, 1), (0x8160, 0xFF5E, 1), (0x8162, 0xFF5C, 1), (0x8163, 0x2026, 1), (0x8166, 0x2019, 1),
    (0x8168, 0x201D, 1), (0x8169, 0xFF08, 2), (0x8171, 0x3008, 2), (0x8175, 0x300C, 4), (0x817B, 0xFF0B, 1),
    (0x817C, 0xFF0D, 1), (0x817E, 0x00D7, 1), (0x8187, 0x221E, 1), (0x8195, 0xFF06, 1), (0x819B, 0x25CB, 1),
    (0x81A0, 0x25A1, 1), (0x81A2, 0x25B3, 1), (0x81AA, 0x2191, 1), (0x81AB, 0x2193, 1), (0x81B8, 0x2208, 1),
    (0x81B9, 0x220B, 1), (0x81BA, 0x2286, 1), (0x81BC, 0x2282, 2), (0x81BE, 0x222A, 1), (0x81BF, 0x2229, 1),
    (0x81C8, 0x2227, 1), (0x81C9, 0x2228, 1), (0x81DA, 0x2220, 1), (0x81DB, 0x22A5, 1), (0x81DC, 0x2312, 1),
    (0x81DE, 0x2207, 1), (0x81DF, 0x2261, 1), (0x81E0, 0x2252, 1), (0x81E1, 0x226A, 2), (0x81E3, 0x221A, 1),
    (0x81E6, 0x2235, 1), (0x81F7, 0x00B6, 1), (0x824F, 0xFF10, 10), (0x8260, 0xFF21, 26), (0x8281, 0xFF41, 26),
    (0x829F, 0x3041, 79), (0x82F0, 0x3092, 2), (0x8340, 0x30A1, 63), (0x8380, 0x30E0, 16), (0x8392, 0x30F2, 3),
    (0x83BF, 0x03B1, 5), (0x889F, 0x4E9C, 1), (0x88A1, 0x5A03, 1), (0x88A2, 0x00B5, 1), (0x88A3, 0x00BF, 1),
    (0x88A4, 0x00C3, 5), (0x88A9, 0x00D1, 1), (0x88AA, 0x00D5, 2), (0x88AC, 0x00D8, 1), (0x88AD, 0x00DC, 1),
    (0x88AE, 0x00DF, 2), (0x88B0, 0x00E2, 3), (0x88B3, 0x00E7, 6), (0x88B9, 0x00EE, 2), (0x88BB, 0x00F1, 2),
    (0x88BD, 0x00F4, 3), (0x88C0, 0x00F9, 1), (0x88C1, 0x00FB, 2), (0x88C3, 0x00E1, 1), (0x88C4, 0x00ED, 1),
    (0x88C5, 0x00F3, 1), (0x88C6, 0x00FA, 1), (0x88C7, 0x00C2, 1), (0x88C8, 0x00CA, 1), (0x88C9, 0x00D4, 1),
    (0x88CA, 0x00CB, 1), (0x88CB, 0x00CF, 1), (0x88CC, 0x00C1, 1), (0x88CD, 0x00C9, 1), (0x88CE, 0x00CD, 1),
    (0x88CF, 0x00D3, 1), (0x88D0, 0x00DA, 1), (0x88D1, 0x00C0, 1), (0x88D2, 0x00C8, 1), (0x88D3, 0x00CC, 1),
    (0x88D4, 0x00D2, 1), (0x88D5, 0x00D9, 1), (0x88D6, 0x00B0, 1), (0x88D7, 0x00A1, 1), (0x88D8, 0x00A3, 1),
    (0x88D9, 0x00A7, 1), (0x8A71, 0x8D6B, 1))
SLOT_FIRST, SLOT_LAST = 0x88A2, 0x88D9


def sjis_char(code):
    for first, point, run in SJIS_RUNS:
        if first <= code < first + run:
            return chr(point + code - first)
    return None


def db_text(raw, unmapped):
    """Database bytes through the game's table; codes it lacks go to `unmapped` (and are dropped)."""
    out, i = [], 0
    while i < len(raw):
        c = raw[i]
        if c < 0x80 or i + 1 >= len(raw):
            out.append(chr(c))
            i += 1
            continue
        code = (c << 8) | raw[i + 1]
        i += 2
        ch = sjis_char(code)
        if ch is None:
            unmapped[code] += 1
        else:
            out.append(ch)
    return ''.join(out)


def slot_letter(ch):
    """The Latin letter a PAL glyph-slot kanji draws (its Shift-JIS code in the game's
    0x88A2..0x88D9 range), or None."""
    o = ord(ch)
    if o < 0x3400 or o in (0x4E9C, 0x5A03):
        return None
    try:
        raw = ch.encode('cp932')
    except UnicodeEncodeError:
        return None
    if len(raw) != 2:
        return None
    code = (raw[0] << 8) | raw[1]
    return sjis_char(code) if SLOT_FIRST <= code <= SLOT_LAST else None


def unslot(text):
    return ''.join(slot_letter(c) or c for c in text)


def encode(text, slash_cells=('あ',)):
    """UTF-16 game text in the catalog's token form (docs/L10N.md, format 1)."""
    out, i = [], 0
    while i < len(text):
        c = text[i]
        if c == '\r' and i + 1 < len(text) and text[i + 1] == '\n':
            out.append('{BR}')
            i += 2
            continue
        if c == '\r':
            out.append('{CR}')
        elif c == '\n':
            out.append('{LF}')
        elif c == '\t':
            out.append('{TAB}')
        elif c in slash_cells:
            out.append('/')
        elif c == 'い':
            out.append(';')
        elif ord(c) in TOKENS:
            out.append('{' + TOKENS[ord(c)] + '}')
        else:
            out.append(c)
        i += 1
    return ''.join(out)


def foreign_cells(text):
    """Kana and CJK characters left in a token-form text: platform term cells of the PS2 font
    (they draw PS2 words there) or text that is not Latin."""
    return sorted({c for c in text if 0x3040 <= ord(c) <= 0x30FF or 0x3400 <= ord(c) <= 0x9FFF})


NORM_MAP = str.maketrans({'’': "'", '‘': "'", '“': '"', '”': '"', '…': '...', '　': ' '})


def norm(text):
    text = re.sub(r'\{(BR|LF|CR|TAB)\}', ' ', text.translate(NORM_MAP))
    return re.sub(r'\s+', ' ', text).strip()


def unaccent(text):
    """Letters without their accents ('cliché' -> 'cliche')."""
    return ''.join(c for c in unicodedata.normalize('NFKD', text) if not unicodedata.combining(c))


def loose(text):
    return re.sub(r'[^0-9a-z]+', '', unaccent(norm(text)).lower())


PLATFORM_WORDS = {'button', 'buttons', 'stick', 'the'}
# Words whose exchange does not change what a text says ('a' -> 'an', 'When ... increase' ->
# 'As ... increase'): a PS2 correction of them keeps the translation.
FUNCTION_WORDS = {'a', 'an', 'the', 'when', 'as'}


def words(text):
    return [w.lower() for w in re.findall(r"\{[A-Z0-9_]+\}|[0-9A-Za-z'À-ÿ°]+", norm(text))]


def word_changes(gc, ps2):
    """The difflib opcodes (op, GameCube words, PS2 words) that differ, or None when equal."""
    a, b = words(gc), words(ps2)
    if a == b:
        return None
    return [(op, a[i1:i2], b[j1:j2]) for op, i1, i2, j1, j2 in
            difflib.SequenceMatcher(None, a, b, autojunk=False).get_opcodes() if op != 'equal']


def platform_wording(gc, ps2):
    """True when the PS2 English only adds 'button(s)' / 'stick' / 'the' to the GameCube English
    (it names the PS2 pad's buttons after their glyphs)."""
    changes = word_changes(gc, ps2)
    return changes is not None and all(op == 'insert' and set(new) <= PLATFORM_WORDS for op, _, new in changes)


def minor_wording(gc, ps2):
    """True when the PS2 English only exchanges, adds or drops single function words ('a' / 'an',
    'when' / 'as'): the same statement, so the same translation."""
    changes = word_changes(gc, ps2)
    return changes is not None and all(len(old) <= 1 and len(new) <= 1 and set(old + new) <= FUNCTION_WORDS
                                       for _, old, new in changes)


GLYPH_NAMES = set(TOKENS.values())


def glyph_tokens(text):
    """The button / icon tokens of a token-form text in order (the engine rejects a row whose
    sequence differs from its English text's)."""
    return [t for t in re.findall(r'\{([A-Z0-9_]+)\}', text) if t in GLYPH_NAMES]


# Number words of the English and of the translations, for the number check (a number written out
# on one side and in digits on the other is the same number).
NUMBER_WORDS = {
    'en': {'one': 1, 'once': 1, 'first': 1, 'two': 2, 'twice': 2, 'second': 2, 'three': 3, 'third': 3,
           'four': 4, 'fourth': 4, 'five': 5, 'fifth': 5, 'six': 6, 'seven': 7, 'eight': 8, 'nine': 9,
           'ten': 10, 'eleven': 11, 'twelve': 12},
    'de': {'ein': 1, 'eine': 1, 'einen': 1, 'einem': 1, 'einer': 1, 'eines': 1, 'eins': 1, 'einmal': 1,
           'erste': 1, 'ersten': 1, 'erster': 1, 'erstes': 1, 'zwei': 2, 'zweimal': 2, 'zweite': 2, 'zweiten': 2,
           'drei': 3, 'dreimal': 3, 'dritte': 3, 'dritten': 3, 'vier': 4, 'viermal': 4, 'vierte': 4, 'fünf': 5,
           'fünfmal': 5, 'sechs': 6, 'sieben': 7, 'acht': 8, 'neun': 9, 'zehn': 10, 'elf': 11, 'zwölf': 12},
    'es': {'un': 1, 'uno': 1, 'una': 1, 'primer': 1, 'primero': 1, 'primera': 1, 'dos': 2, 'segundo': 2,
           'segunda': 2, 'tres': 3, 'tercer': 3, 'tercero': 3, 'cuatro': 4, 'cinco': 5, 'seis': 6, 'siete': 7,
           'ocho': 8, 'nueve': 9, 'diez': 10, 'once': 11, 'doce': 12},
    'it': {'un': 1, 'uno': 1, 'una': 1, 'primo': 1, 'prima': 1, 'due': 2, 'secondo': 2, 'tre': 3, 'terzo': 3,
           'quattro': 4, 'cinque': 5, 'sei': 6, 'sette': 7, 'otto': 8, 'nove': 9, 'dieci': 10, 'undici': 11,
           'dodici': 12},
}
for _lang, _tens in (('en', 'twenty thirty forty fifty sixty seventy eighty ninety hundred thousand'),
                     ('de', 'zwanzig dreißig vierzig fünfzig sechzig siebzig achtzig neunzig hundert tausend'),
                     ('es', 'veinte treinta cuarenta cincuenta sesenta setenta ochenta noventa cien mil'),
                     ('it', 'venti trenta quaranta cinquanta sessanta settanta ottanta novanta cento mille')):
    for _i, _word in enumerate(_tens.split()):
        NUMBER_WORDS[_lang][_word] = (_i + 2) * 10 if _i < 8 else (100, 1000)[_i - 8]
        if _lang == 'it' and _i < 8:
            NUMBER_WORDS[_lang][_word[:-1]] = (_i + 2) * 10  # elided before a vowel: quarant'anni
NUMBER_WORDS['es']['ciento'] = 100
THOUSANDS = re.compile(r'(?<!\d)(?<!\d[.,])\d{1,3}(?:[.,]\d{3})+(?!\d|[.,]\d)')


def numbers(text):
    """The numbers written in digits outside the tokens ({I_ARMOR2}); thousands separators dropped,
    leading zeros ignored."""
    text = re.sub(r'\{[A-Z0-9_]+\}', ' ', text)
    text = THOUSANDS.sub(lambda m: re.sub(r'[.,]', '', m.group(0)), text)
    return collections.Counter(int(n) for n in re.findall(r'\d+', text))


def number_words(text, lang):
    table = NUMBER_WORDS.get(lang, {})
    return collections.Counter(table[w] for w in re.findall(r'[a-zäöüßàèéìòùáíóúñ]+', text.lower()) if w in table)


def greek(text):
    return sorted(c for c in text if 'Α' <= c <= 'ω')


def numbers_agree(english, text, lang):
    """True when the translation has the English text's numbers: in digits, or a number the one side
    writes in digits written out on the other ('five' / '5')."""
    a, b = numbers(english), numbers(text)
    if a == b:
        return True
    missing, extra = a - b, b - a
    a_words, b_words = number_words(english, 'en'), number_words(text, lang)
    return all(b_words[n] >= k for n, k in missing.items()) and all(a_words[n] >= k for n, k in extra.items())


def ratio(a, b):
    return difflib.SequenceMatcher(None, a, b, autojunk=False).ratio()


# ----------------------------------------------------------------------------- reading the discs

def db_stage_of(stages):
    """The stage whose language packs give the database (the tables are the same in every pack)."""
    return 'dng101b1' if 'dng101b1' in stages else (stages[0] if stages else None)


def read_ps2(mount, variants, log):
    """{variant: {id: token-form text}}, slots {(stage, font info, index): id} (eng),
    unmapped database codes. Pack ids are '<stage>/<name>', database ids 'db:...'."""
    texts = {v: {} for v in variants}
    slots = {}
    unmapped = collections.Counter()
    db_done = set()
    stages = sorted({m.group(1) for m in map(PACK_PATH.match, mount.files) if m and m.group(1) != 'stag0000'})
    # The database tables are the same in every pack: read them from dng101b1's (or the first) pack.
    db_stage = db_stage_of(stages)
    for stage in stages:
        for v in variants:
            path = '%s/separate/%s_pack.igb' % (stage, v)
            if path not in mount.files:
                continue
            doc = Igb(mount.read(path))
            slash = ('あ', '・') if v in ('spn', 'ita') else ('あ',)
            for fname, index, name, text in pack_texts(doc):
                key = stage + '/' + name
                if key not in texts[v]:
                    texts[v][key] = encode(unslot(text), slash)
                if v == 'eng':
                    slots.setdefault((stage, fname, index), key)
            if stage == db_stage and v not in db_done:
                db_done.add(v)
                for key, raw in db_cells(doc).items():
                    texts[v][key] = encode(db_text(raw, unmapped))
        log('PS2 %s: %s' % (stage, ' '.join('%s %d' % (v, len(texts[v])) for v in variants)))
    return texts, slots, unmapped


def read_gc(mount, log):
    """{id: token-form English} of the GameCube usa packs and database, and {id: slot}."""
    texts, slots = {}, {}
    unmapped = collections.Counter()
    stages = sorted({m.group(1) for m in map(PACK_PATH.match, mount.files) if m and m.group(1) != 'stag0000'})
    db_stage = db_stage_of(stages)
    for stage in stages:
        path = '%s/separate/usa_pack.igb' % stage
        if path not in mount.files:
            continue
        doc = Igb(mount.read(path))
        for fname, index, name, text in pack_texts(doc):
            key = stage + '/' + name
            if key not in texts:
                texts[key] = encode(text)
                slots[key] = (stage, fname, index)
        if stage == db_stage:
            for key, raw in db_cells(doc).items():
                texts[key] = encode(db_text(raw, unmapped))
    log('GameCube: %d texts' % len(texts))
    return texts, slots


# ----------------------------------------------------------------------------- catalogs

def read_tsv(path):
    """(comment lines, header cells or None, rows as cell lists)."""
    comments, header, rows = [], None, []
    with open(path, encoding='utf-8') as f:
        for line in f.read().split('\n'):
            line = line.rstrip('\r')
            if not line:
                continue
            if line.startswith('#'):
                comments.append(line)
                continue
            cells = line.split('\t')
            if header is None and not rows and cells[0] == 'id':
                header = cells
                continue
            rows.append(cells)
    return comments, header, rows


def read_source(path):
    comments, header, rows = read_tsv(path)
    col = {name: i for i, name in enumerate(header or [])}
    if 'english' not in col or 'class' not in col:
        raise FormatError('%s: not a dw4_l10n export (no english / class columns)' % path)
    revision = next((c.split('=', 1)[1].strip() for c in comments if c.startswith('# revision=')), '')
    out = []
    for cells in rows:
        def cell(name):
            i = col.get(name)
            return cells[i] if i is not None and i < len(cells) else ''
        if cell('id') not in ('', '*'):
            continue
        out.append({'english': cell('english'), 'class': cell('class'), 'where': cell('where')})
    return revision, out


def english_hash(text):
    """The shipped form's key of a token-form text (i18n::english_hash): the first 16 hex digits of
    the SHA-256 of its UTF-8."""
    return hashlib.sha256(text.encode('utf-8')).hexdigest()[:16]


# A shipped-form fan row whose English text is not in the export keeps its hash under this key.
UNRESOLVED = '\x00'


def read_fan(path, source):
    """The rows ([id, english, translation, flags, notes...]) of a fan catalog in the full or the
    shipped form (docs/L10N.md 2). A shipped row gets its English text back from the export by
    hash; one whose hash the export lacks is kept as UNRESOLVED + hash (it goes into the shipped
    output only, as it stands)."""
    _, header, rows = read_tsv(path)
    if not header or len(header) < 2 or header[1] != 'english_hash':
        return rows
    by_hash = {}
    for row in source:
        by_hash.setdefault(english_hash(row['english']), row['english'])
    out = []
    for cells in rows:
        if len(cells) < 3:
            continue
        out.append([cells[0], by_hash.get(cells[1], UNRESOLVED + cells[1])] + cells[2:4])
    return out


def row_hash(row):
    return row.english[1:] if row.english.startswith(UNRESOLVED) else english_hash(row.english)


def shipped_title(lang, with_fan):
    """The first line of the shipped catalog the game's PAL import writes (and --ship-out)."""
    return ("# DW4_PC: the official %s text of the PAL PlayStation 2 release, imported from the player's own disc "
            "(docs/L10N_PS2.md), %s where the disc has none. Derived from the game: local only, never share it."
            % (LANGUAGE_NAMES[lang], 'the DW4_PC fan translation' if with_fan else 'English'))


def shipped_text(rows, lang, revision, with_fan):
    """The catalog in the shipped form (id, english_hash, translation, flags): what the game's PAL
    import writes, byte for byte (src/i18n/pal_import.cpp)."""
    lines = [shipped_title(lang, with_fan)]
    if revision:
        lines.append('# revision=' + revision)
    lines.append('id\tenglish_hash\ttranslation\tflags')
    lines.extend('\t'.join((row.id, row_hash(row), row.text, row.flags)) for row in rows)
    return '\n'.join(lines) + '\n'


# ----------------------------------------------------------------------------- alignment

class Official:
    """The official translation of one catalog text."""

    def __init__(self, kind, variants, ps2_english):
        self.kind = kind              # exact, normalized, loose, elsewhere, platform_wording, minor_wording, reworded, override
        self.variants = variants      # [(translation, [GameCube pack ids or None])], most frequent first
        self.ps2_english = ps2_english
        self.choice = 0               # which variant is the content row


def align(source, gc_texts, gc_slots, ps2, ps2_slots, lang_variant, accept_reworded=False):
    """{english: Official or (reason string)} for every source row."""
    eng, lang = ps2['eng'], ps2[lang_variant]
    by_text = collections.defaultdict(list)
    for key, text in gc_texts.items():
        by_text[text].append(key)
    ps2_by_text, ps2_by_norm = collections.defaultdict(list), collections.defaultdict(list)
    for key, text in eng.items():
        ps2_by_text[text].append(key)
        ps2_by_norm[norm(text)].append(key)
    result = {}
    for row in source:
        english, cls = row['english'], row['class']
        if cls == 'card':
            result[english] = 'card name (no translation on the disc)'
            continue
        sources = list(by_text.get(english, []))
        if row['where'] in sources:  # the export's first place first
            sources.remove(row['where'])
            sources.insert(0, row['where'])
        cands = []  # (GameCube id, PS2 id)
        for key in sources:
            if key in eng:
                cands.append((key, key))
            elif key in gc_slots and gc_slots[key] in ps2_slots:
                cands.append((key, ps2_slots[gc_slots[key]]))
        kind, matched = None, []
        tests = (('exact', lambda e: e == english), ('normalized', lambda e: norm(e) == norm(english)),
                 ('loose', lambda e: loose(e) == loose(english) and loose(e) != ''))
        if cls == 'memcard':
            # A memory card text is taken only where the PS2 has the same English at its own place:
            # the others describe the PS2 card (its name, slots and wording).
            for name, test in tests[:2]:
                matched = [c for c in cands if test(eng[c[1]])]
                if matched:
                    kind = name
                    break
            if not kind:
                result[english] = 'memory card text with other PS2 English (the PAL ones describe the PS2 card)'
                continue
        for name, test in tests if not kind else ():
            matched = [c for c in cands if test(eng[c[1]])]
            if matched:
                kind = name
                break
        if not kind:
            hits = ps2_by_text.get(english) or ps2_by_norm.get(norm(english))
            if hits:
                kind, matched = 'elsewhere', [(None, h) for h in hits]
        if not kind:
            matched = [c for c in cands if platform_wording(english, eng[c[1]])]
            if matched:
                kind = 'platform_wording'
        if not kind:
            matched = [c for c in cands if minor_wording(english, eng[c[1]])]
            if matched:
                kind = 'minor_wording'
        if not kind and cands:
            best = max(cands, key=lambda c: ratio(norm(eng[c[1]]), norm(english)))
            if ratio(norm(eng[best[1]]), norm(english)) >= 0.75:
                if not accept_reworded:
                    result[english] = 'reworded on the PS2: ' + eng[best[1]]
                    continue
                kind, matched = 'reworded', [best]
            else:
                result[english] = 'other text at its place on the PS2: ' + eng[best[1]]
                continue
        if not kind:
            result[english] = 'no counterpart on the PS2'
            continue
        counts = collections.Counter()
        places = collections.defaultdict(list)
        for gc_key, ps2_key in matched:
            text = lang.get(ps2_key)
            if not text or (not norm(text) and norm(english)):  # nothing, or only blanks for a real text
                continue
            counts[text] += 1
            if gc_key and not gc_key.startswith('db:'):
                places[text].append(gc_key)
        if not counts:
            result[english] = 'no %s text at its place' % lang_variant
            continue
        order = [t for t, _ in counts.most_common()]
        result[english] = Official(kind, [(t, places[t]) for t in order], eng[matched[0][1]])
    return result


# ----------------------------------------------------------------------------- output rows

class Row:
    def __init__(self, id_, english, text, flags, notes, origin, key=None, mapped=False):
        self.id, self.english, self.text, self.flags = id_, english, text, flags
        self.notes, self.origin, self.key = notes, origin, key  # origin: 'ps2' or 'fan'
        self.mapped = mapped  # a fan row with glossary terms
        self.line = 0

    def cells(self):
        return [self.id, self.english, self.text, self.flags, self.notes]


def with_squeeze(flags, squeeze):
    """The comma separated flags with their squeeze= item replaced by `squeeze`."""
    items = [f for f in flags.split(',') if f.strip() and not f.strip().startswith('squeeze=')]
    return ','.join(items + [squeeze])


def read_glossary(path):
    """[(compiled pattern, replacement)] of a glossary file: <regular expression> TAB <replacement>."""
    rules = []
    with open(path, encoding='utf-8') as f:
        for n, line in enumerate(f.read().split('\n'), 1):
            line = line.rstrip('\r')
            if not line.strip() or line.startswith('#'):
                continue
            cells = line.split('\t')
            if len(cells) < 2:
                raise FormatError('%s:%d: <regular expression> TAB <replacement>' % (path, n))
            try:
                rules.append((re.compile(cells[0]), cells[1]))
            except re.error as e:
                raise FormatError('%s:%d: %s' % (path, n, e)) from None
    return rules


def apply_glossary(rules, text):
    for pattern, replacement in rules:
        text = pattern.sub(replacement, text)
    return text


class Builder:
    def __init__(self, source, aligned, fan_by_english, fan_order, glossary=()):
        self.source, self.aligned, self.fan, self.fan_order = source, aligned, fan_by_english, fan_order
        self.glossary = list(glossary)
        self.classes = {row['english']: row['class'] for row in source}
        self.fallback = {}     # english -> reason the official text is not used
        self.squeeze = {}      # (id, english) -> flag value
        self.text = {}         # (id, english) -> official text with moved line breaks
        self.dropped_ids = set()  # (id, english) id rows the lint rejected
        self.fan_text = {}     # (id, english) -> glossary fan text with moved line breaks
        self.fan_squeeze = {}  # (id, english) -> squeeze flag for a glossary fan text
        self.unmapped = set()  # english texts whose glossary fan rows the lint rejected

    def fan_rows(self, english, in_export=True):
        """The fan catalog's rows of a text; in the export (not a card name) with the glossary."""
        rows = []
        for c in self.fan.get(english, []):
            text, flags = c[2] if len(c) > 2 else '', c[3] if len(c) > 3 else ''
            notes = ('fan ' + ' '.join(c[4:])).strip()
            mapped = False
            if (in_export and self.glossary and self.classes.get(english) != 'card' and english not in self.unmapped):
                new = apply_glossary(self.glossary, text)
                if new != text:
                    key = (c[0], english)
                    text, mapped, notes = self.fan_text.get(key, new), True, (notes + ' glossary').strip()
                    if key in self.fan_squeeze:
                        flags = with_squeeze(flags, self.fan_squeeze[key])
            rows.append(Row(c[0], c[1], text, flags, notes, 'fan', mapped=mapped))
        return rows

    def official_rows(self, english, off):
        main, _ = off.variants[off.choice]
        rows = [Row('', english, self.text.get(('', english), main), self.squeeze.get(('', english), ''),
                    'ps2 ' + off.kind, 'ps2', english)]
        for i, (text, places) in enumerate(off.variants):
            if i == off.choice:
                continue
            for place in places:
                key = (place, english)
                if key in self.dropped_ids:
                    continue
                rows.append(Row(place, english, self.text.get(key, text), self.squeeze.get(key, ''),
                                'ps2 %s (variant)' % off.kind, 'ps2', english))
        return rows

    def rows(self):
        out, seen = [], set()
        for row in self.source:
            english = row['english']
            if english in seen:
                continue
            seen.add(english)
            off = self.aligned.get(english)
            if isinstance(off, Official) and english not in self.fallback:
                out.extend(self.official_rows(english, off))
            else:
                out.extend(self.fan_rows(english))
        for english in self.fan_order:  # fan rows for texts outside the export
            if english not in seen:
                seen.add(english)
                out.extend(self.fan_rows(english, in_export=False))
        return out


def write_catalog(path, comments, rows):
    lines = list(comments) + ['id\tenglish\ttranslation\tflags\tnotes']
    for row in rows:
        if row.english.startswith(UNRESOLVED):  # (a shipped fan row outside the export: --ship-out only)
            row.line = 0
            continue
        row.line = len(lines) + 1
        lines.append('\t'.join(row.cells()))
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')


def parse_lint(path):
    """{line: (verdict, detail, suggestion)} from `dw4_l10n lint --all --report`."""
    rank = {'OK': 0, 'SQUEEZED': 0, 'WARNING': 1, 'NEEDS_SQUEEZE': 2, 'ERROR': 3}
    out = {}
    with open(path, encoding='utf-8') as f:
        for line in f.read().split('\n'):
            cells = line.split('\t')
            m = re.match(r'^line (\d+)$', cells[0])
            if not m or len(cells) < 2:
                continue
            n = int(m.group(1))
            detail = cells[5] if len(cells) > 5 else ''
            suggestion = cells[6][len('suggested wrap: '):] if len(cells) > 6 and cells[6].startswith('suggested wrap: ') else ''
            if n not in out or rank.get(cells[1], 3) > rank.get(out[n][0], 3):
                out[n] = (cells[1], detail, suggestion)
    return out


def unwrapped(text):
    """A text without its line breaks, for comparing layouts: lines joined with a space, but a word
    hyphenated at a line break joins the next word without one ('Haus-{BR}tür' -> 'Haus-tür');
    blank lines and leading / trailing breaks stay (as newlines)."""
    lines = [line.strip(' ') for line in text.split('{BR}')]
    out = lines[0]
    for previous, line in zip(lines, lines[1:]):
        if not line or not previous:
            out += '\n' + line  # a blank line, a leading or a trailing break
        elif re.search(r'\w-$', out) and re.match(r'\w', line):
            out += line
        else:
            out += ' ' + line
    return re.sub(r' +', ' ', out)


def only_breaks_moved(old, new):
    """True when `new` has the words of `old` and only its line breaks moved: no word that `old`
    hyphenates at a line break written apart ('Haus-{BR}tür' -> 'Haus- tür'), no blank line or
    leading / trailing break added or dropped."""
    return unwrapped(old) == unwrapped(new)


def run_tool(args, log):
    proc = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8', errors='replace')
    if proc.returncode not in (0, 1):
        raise RuntimeError('%s failed (%d): %s' % (args[1], proc.returncode, proc.stdout[-400:]))
    return proc.stdout


def lint_loop(builder, comments, out_path, tool, source_path, data, log, report):
    """wrap -> lint -> squeeze flags / fan fallback until no official row (and no glossary fan row)
    is rejected; report['converged'] says whether that happened within the passes."""
    work = tempfile.mkdtemp(prefix='ps2import_', dir=os.path.dirname(os.path.abspath(out_path)))
    report['converged'] = False
    try:
        for attempt in range(6):
            rows = builder.rows()
            candidate = os.path.join(work, 'candidate.tsv')
            write_catalog(candidate, comments, rows)
            wrapped = os.path.join(work, 'wrapped.tsv')
            run_tool([tool, 'wrap', '--source', source_path, '--catalog', candidate, '--data', data, '--out', wrapped], log)
            _, _, wrapped_rows = read_tsv(wrapped)
            for row, cells in zip(rows, wrapped_rows):
                new = cells[2] if len(cells) > 2 else ''
                if not (row.origin == 'ps2' or row.mapped) or new == row.text:
                    continue
                key = (row.id, row.english)
                if only_breaks_moved(row.text, new):
                    (builder.text if row.origin == 'ps2' else builder.fan_text)[key] = new
                    row.text = new
                    report['wrapped'][key] = (row.id, row.english, new)
                else:
                    report['wrap_refused'][key] = (row.id, row.english, row.text, new)
            write_catalog(candidate, comments, rows)
            lint_report = os.path.join(work, 'lint.txt')
            summary = run_tool([tool, 'lint', '--source', source_path, '--catalog', candidate, '--data', data, '--all',
                                '--report', lint_report], log)
            verdicts = parse_lint(lint_report)
            changed = False
            for row in rows:
                if row.mapped and row.line in verdicts and verdicts[row.line][0] in ('NEEDS_SQUEEZE', 'ERROR'):
                    # A fan row with glossary terms: a squeeze flag, else the fan row as written.
                    verdict, detail, _ = verdicts[row.line]
                    key = (row.id, row.english)
                    m = re.search(r'squeeze=(0\.\d\d)', detail)
                    changed = True
                    if verdict == 'NEEDS_SQUEEZE' and m:
                        builder.fan_squeeze[key] = 'squeeze=' + m.group(1)
                        report['squeezed'].append((row.id, row.english, m.group(1)))
                    else:
                        builder.unmapped.add(row.english)
                        report['unmapped'].append((row.id, row.english, row.text, detail))
                    continue
                if row.origin != 'ps2' or row.line not in verdicts:
                    continue
                verdict, detail, _ = verdicts[row.line]
                key = (row.id, row.english)
                if verdict == 'NEEDS_SQUEEZE':
                    m = re.search(r'squeeze=(0\.\d\d)', detail)
                    if m:
                        builder.squeeze[key] = 'squeeze=' + m.group(1)
                        report['squeezed'].append((row.id, row.english, m.group(1)))
                        changed = True
                        continue
                if verdict in ('NEEDS_SQUEEZE', 'ERROR'):
                    changed = True
                    glyph = re.search(r"the font has no '(.)' \((U\+[0-9A-F]+)\)", detail)
                    if glyph:
                        report['glyphs'][glyph.group(2) + ' ' + glyph.group(1)] += 1
                    if row.id:
                        builder.dropped_ids.add(key)
                        report['rejected'].append((row.id, row.english, row.text, detail, 'id row dropped'))
                        continue
                    off = builder.aligned[row.english]
                    if off.choice + 1 < len(off.variants):
                        off.choice += 1
                        builder.text.pop(key, None)
                        builder.squeeze.pop(key, None)
                        report['rejected'].append((row.id, row.english, row.text, detail, 'next official variant'))
                    else:
                        builder.fallback[row.english] = 'lint: ' + detail
                        report['rejected'].append((row.id, row.english, row.text, detail, 'fan row (English without one)'))
            log('lint pass %d: %s' % (attempt + 1, summary.strip().replace('\n', ' | ')))
            if not changed:
                report['converged'] = True
                break
        rows = builder.rows()
        write_catalog(out_path, comments, rows)
        final = report['lint_path']
        summary = run_tool([tool, 'lint', '--source', source_path, '--catalog', out_path, '--data', data,
                            '--report', final], log)
        report['lint_summary'] = summary.strip()
        report['final_verdicts'] = parse_lint(final)
        return rows
    finally:
        for name in os.listdir(work):
            os.remove(os.path.join(work, name))
        os.rmdir(work)


# ----------------------------------------------------------------------------- main

def low_priority():
    if os.name == 'nt':
        try:
            import ctypes
            kernel = ctypes.windll.kernel32
            kernel.SetPriorityClass(kernel.GetCurrentProcess(), 0x40)  # IDLE_PRIORITY_CLASS
        except (AttributeError, OSError):
            pass
    else:
        try:
            os.nice(19)
        except OSError:
            pass


def write_language_ini(path, code, name, revision, template):
    """The pack's language.ini under another name (the committed one's settings, else a minimal one)."""
    head = ('; Written by tools/l10n/ps2_pal_import.py: game.tsv holds the official text of the\n'
            '; PAL PlayStation 2 release (local only; next to the program it takes the place of\n'
            '; data/lang/<code>/language.ini).\n')
    lines = []
    if template and os.path.isfile(template):
        with open(template, encoding='utf-8') as f:
            for line in f.read().split('\n'):
                line = line.rstrip('\r')
                if line.startswith(';') and not lines:
                    continue  # the committed file's own description
                if line.startswith('name='):
                    line = 'name=' + name
                lines.append(line)
        text = head + '\n'.join(lines).rstrip('\n') + '\n'
    else:
        text = head + ('[language]\ncode=%s\nname=%s\nrevision=%s\ntoken_format=1\n\n[files]\ngame=game.tsv\n'
                       % (code, name, revision))
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)


def read_overrides(path):
    """{English text: action} of an overrides file: <English text (token form)> TAB <action>, the action
    `fan` (the fan row), `official` (the official text although its numbers or Greek letters differ
    from the English) or `place:<id>` (the official text at that GameCube place, for every place)."""
    out = {}
    with open(path, encoding='utf-8') as f:
        for n, line in enumerate(f.read().split('\n'), 1):
            line = line.rstrip('\r')
            if not line.strip() or line.startswith('#'):
                continue
            cells = line.split('\t')
            action = cells[1].strip() if len(cells) > 1 else ''
            if action not in ('fan', 'official') and not re.match(r'^place:\S+$', action):
                raise FormatError('%s:%d: <English text> TAB fan | official | place:<stage>/<mswkName>' % (path, n))
            out[cells[0]] = action
    return out


def settle(aligned, builder, overrides, ps2, lang_variant, lang_code, gc_slots, ps2_slots, report):
    """The checks before the lint, after the overrides: a text with kana / kanji cells (the PS2 font's
    platform terms) goes to the fan row; variants that lost the closing ':', carry other button /
    icon tokens, other numbers or other Greek rank letters than the English are dropped (the fan
    row when none is left)."""
    lang = ps2[lang_variant]
    for english, action in overrides.items():
        if english not in aligned:
            report['override_problems'].append((english, action, 'not in the export'))
    for english in list(aligned):
        off, action = aligned[english], overrides.get(english)
        if action == 'fan':
            builder.fallback[english] = 'override: fan'
            report['override_used'].append((english, action))
            continue
        if action and action.startswith('place:'):
            place = action[len('place:'):]
            ps2_key = place if place in lang else ps2_slots.get(gc_slots.get(place))
            text = lang.get(ps2_key) if ps2_key else None
            if not text or not norm(text):
                report['override_problems'].append((english, action, 'no %s text at that place' % lang_variant))
            else:
                off = aligned[english] = Official('override', [(text, [])], ps2['eng'].get(ps2_key, ''))
                report['override_used'].append((english, action))
        if not isinstance(off, Official):
            if action == 'official':
                report['override_problems'].append((english, action, 'no official text to keep: ' + off))
            continue
        if action == 'official':
            report['override_used'].append((english, action))
        cells = sorted({c for text, _ in off.variants for c in foreign_cells(text)})
        if cells:
            builder.fallback[english] = 'platform or CJK cells: ' + ' '.join('U+%04X' % ord(c) for c in cells)
            continue
        checks = []
        if english.endswith(':'):  # the game appends a value to such a text (docs/L10N.md, rules for translators)
            checks.append(("lost the closing ':' the game appends a value to", lambda t: t.endswith(':')))
        tokens = glyph_tokens(english)
        checks.append(('other button / icon tokens than the English', lambda t: glyph_tokens(t) == tokens))
        if action != 'official':
            checks.append(('other numbers than the English', lambda t: numbers_agree(english, t, lang_code)))
            checks.append(('other Greek rank letters than the English', lambda t: greek(t) == greek(english)))
        for reason, test in checks:
            kept = [v for v in off.variants if test(v[0])]
            for text, places in off.variants:
                if not test(text) and kept:
                    report['variant_dropped'].append((english, text, ' '.join(places) or '-', reason))
            if not kept:
                builder.fallback[english] = reason
                break
            off.variants = kept


def parser():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--iso', required=True, help="the player's own PAL PS2 image (read in place)")
    ap.add_argument('--data', required=True, help='the extracted GameCube disc (as for dw4_l10n)')
    ap.add_argument('--source', required=True, help='the English corpus (dw4_l10n export)')
    ap.add_argument('--lang', default='de', choices=sorted(LANGS))
    ap.add_argument('--fan', help='the catalog to keep where the disc has no usable text, full or shipped form '
                    '(never the --out file)')
    ap.add_argument('--out', required=True)
    ap.add_argument('--ship-out', metavar='FILE', help='also write the result in the shipped form (id, english_hash, '
                    "translation, flags): what the game's own PAL import writes")
    ap.add_argument('--overrides', metavar='FILE', help='local list: <English text> TAB fan | official | place:<id>')
    ap.add_argument('--glossary', metavar='FILE', help='local list: <regular expression> TAB <replacement>, '
                    'applied to the fan rows that stand in for official texts')
    ap.add_argument('--report', help='decisions, fallbacks and lint changes (default: OUT.report.txt)')
    ap.add_argument('--l10n-tool', help='dw4_l10n executable: wrap + lint the result (exit 1 when it does not pass)')
    ap.add_argument('--lint-report', help="the final lint report (default: the report's name + _lint.txt)")
    ap.add_argument('--accept-reworded', action='store_true', help='also take texts the PS2 reworded (fuzzy)')
    ap.add_argument('--language-ini', metavar='NAME', help="write OUT's folder language.ini with this name")
    ap.add_argument('--low-priority', action='store_true', help='run (and run dw4_l10n) at idle priority')
    return ap


class Result:
    """What run() made: the rows, the exit status and what the map generator (pal_map.py) needs."""


def run(args, log=lambda text: print(text, flush=True)):
    """The import with parsed arguments (parser()); raises FormatError for refused inputs."""
    variant = LANGS[args.lang]
    revision, source = read_source(args.source)
    fan_by_english, fan_order = collections.defaultdict(list), []
    if args.fan:
        same_file = os.path.normcase(os.path.abspath(args.fan)) == os.path.normcase(os.path.abspath(args.out))
        if same_file or (os.path.exists(args.out) and os.path.samefile(args.fan, args.out)):
            raise FormatError('--fan and --out are the same file: the fan rows of the texts the disc covers would '
                              'be lost; keep the fan catalog as its own file and pass that as --fan')
        fan_cells = read_fan(args.fan, source)
        made = sum(1 for cells in fan_cells if len(cells) > 4 and cells[4].startswith('ps2 '))
        if made:
            raise FormatError('%s has %d rows this tool wrote (notes "ps2 ..."): pass the original fan catalog '
                              'as --fan' % (args.fan, made))
        for cells in fan_cells:
            if len(cells) < 2:
                continue
            if cells[1] not in fan_by_english:
                fan_order.append(cells[1])
            fan_by_english[cells[1]].append(cells)
    overrides = read_overrides(args.overrides) if args.overrides else {}
    glossary = read_glossary(args.glossary) if args.glossary else []
    handles = []
    try:
        with open(args.iso, 'rb') as iso:
            serial = iso_serial(iso)
            mount = mount_iso(iso)
            ps2, ps2_slots, unmapped = read_ps2(mount, ['eng', variant], lambda t: None)
            db_stage = db_stage_of(sorted({m.group(1) for m in map(PACK_PATH.match, mount.files) if m and m.group(1) != 'stag0000'}))
        gc_texts, gc_slots = read_gc(mount_folder(args.data, handles), log)
    finally:
        for f in handles:
            f.close()
    log('PS2: %d eng, %d %s texts' % (len(ps2['eng']), len(ps2[variant]), variant))
    if not ps2[variant]:
        raise FormatError('the image has no %s packs: is it the PAL release?' % variant)
    # The GameCube disc and the PS2 Englishes are copies in the other packs of a disc without the
    # translation (docs/L10N_PS2.md section 2): such packs are no source.
    texts = [(k, t) for k, t in ps2[variant].items() if not k.startswith('db:') and norm(t)]
    same = sum(1 for k, t in texts if ps2['eng'].get(k) == t)
    if not texts or 2 * same > len(texts):
        raise FormatError('the %s packs are English copies (%d of %d texts equal the eng pack): not the PAL '
                          'release' % (variant, same, len(texts)))
    named = [r['where'] for r in source if r['class'] != 'card' and (r['where'].startswith('db:') or '/' in r['where'])]
    missing = [w for w in named if w not in gc_texts]
    if not gc_texts or (named and 10 * len(missing) > len(named)):
        raise FormatError('%s lacks %d of the %d text sources the export names (e.g. %s): not the GameCube disc '
                          'the export was made from' % (args.data, len(missing), len(named), (missing or ['-'])[0]))
    aligned = align(source, gc_texts, gc_slots, ps2, ps2_slots, variant, args.accept_reworded)
    builder = Builder(source, aligned, fan_by_english, fan_order, glossary)
    report_path = args.report or args.out + '.report.txt'
    report = {'wrapped': {}, 'wrap_refused': {}, 'squeezed': [], 'rejected': [], 'glyphs': collections.Counter(),
              'unmapped': [], 'override_used': [], 'override_problems': [], 'variant_dropped': [],
              'lint_path': args.lint_report or os.path.splitext(report_path)[0] + '_lint.txt'}
    settle(aligned, builder, overrides, ps2, variant, args.lang, gc_slots, ps2_slots, report)
    for english, action, problem in report['override_problems']:
        log('warning: override %r (%s) not applied: %s' % (english, action, problem))
    comments = ['# DW4 game text: the official %s text of the PAL PlayStation 2 release (tools/l10n/ps2_pal_import.py)%s. '
                'Derived from the game: local only, never commit or share.' % (LANGUAGE_NAMES[args.lang], ', the fan catalog where it has none' if args.fan else '')]
    if revision:
        comments.append('# revision=' + revision)
    out_dir = os.path.dirname(os.path.abspath(args.out))
    os.makedirs(out_dir, exist_ok=True)
    if args.l10n_tool:
        rows = lint_loop(builder, comments, args.out, args.l10n_tool, args.source, args.data, log, report)
    else:
        rows = builder.rows()
        write_catalog(args.out, comments, rows)
    if args.ship_out:
        os.makedirs(os.path.dirname(os.path.abspath(args.ship_out)), exist_ok=True)
        with open(args.ship_out, 'w', encoding='utf-8', newline='\n') as f:
            f.write(shipped_text(rows, args.lang, revision, bool(args.fan)))
    if args.language_ini:
        template = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'data', 'lang', args.lang, 'language.ini')
        write_language_ini(os.path.join(out_dir, 'language.ini'), args.lang, args.language_ini, revision, template)
    write_report(report_path, args, source, aligned, builder, rows, report, unmapped)
    content = [r for r in rows if not r.id]
    counts = collections.Counter(r.origin for r in content)
    covered = {r.english for r in content}
    english_only = sum(1 for r in source if r['english'] not in covered)
    log('%s: %d official, %d fan (%d with glossary terms), %d English (of %d texts); %d id rows%s' % (
        args.out, counts['ps2'], counts['fan'], sum(1 for r in content if r.mapped), english_only,
        len({r['english'] for r in source}), sum(1 for r in rows if r.id and r.origin == 'ps2'),
        ('; ' + report['lint_summary'].replace('\n', ' | ')) if report.get('lint_summary') else ''))
    status = 0
    if not args.l10n_tool:
        log('warning: no --l10n-tool: the line widths are not checked (the button / icon tokens are)')
    else:
        if not report['converged']:
            print('ps2_pal_import: the wrap / lint passes did not settle', file=sys.stderr)
            status = 1
        if 'result: passed' not in report.get('lint_summary', ''):
            print('ps2_pal_import: the final lint did not pass (%s)' % report['lint_path'], file=sys.stderr)
            status = 1
    result = Result()
    result.rows, result.status, result.revision, result.serial, result.db_stage = rows, status, revision, serial, db_stage
    result.ps2, result.variant, result.source, result.fan = ps2, variant, source, fan_by_english
    return result


def main(argv=None):
    args = parser().parse_args(argv)
    if args.low_priority:
        low_priority()
    return run(args).status


def write_report(path, args, source, aligned, builder, rows, report, unmapped):
    kinds = collections.Counter()
    reasons = collections.Counter()
    lines = []
    content = {r.english: r for r in rows if not r.id}
    for row in source:
        english = row['english']
        off = aligned.get(english)
        used = content.get(english)
        origin = used.origin if used else 'english'
        if isinstance(off, Official) and english not in builder.fallback:
            kinds['official ' + off.kind] += 1
            note = off.kind + (' (%d variants)' % len(off.variants) if len(off.variants) > 1 else '')
        else:
            reason = builder.fallback.get(english) if isinstance(off, Official) else off
            reason = reason or 'not aligned'
            short = reason.split(': ')[0]
            reasons[short] += 1
            kinds[origin] += 1
            note = reason
        lines.append('%s\t%s\t%s\t%s' % (origin, row['class'], english, note))
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# ps2_pal_import report (%s): derived from the game, local only.\n' % args.lang)
        f.write('# rows: origin (ps2 / fan / english) <TAB> class <TAB> English <TAB> match or reason\n')
        for k, v in sorted(kinds.items()):
            f.write('# %-40s %d\n' % (k, v))
        f.write('# not official, by reason:\n')
        for k, v in reasons.most_common():
            f.write('#   %-60s %d\n' % (k, v))
        if unmapped:
            f.write('# database codes outside the game table: %s\n' % ' '.join('%04X x%d' % kv for kv in unmapped.most_common()))
        if report['glyphs']:
            f.write('# characters the port cannot draw: %s\n' % ' '.join('%s x%d' % kv for kv in report['glyphs'].most_common()))
        if report.get('lint_summary'):
            for line in report['lint_summary'].split('\n'):
                f.write('# lint: %s\n' % line)
        f.write('\n'.join(lines) + '\n')
        # Texts with several official translations, for a look at their meaning (the content row is
        # the most frequent one; a tie keeps the export's first place; --overrides settles one).
        variants = []
        for row in source:
            off = aligned.get(row['english'])
            if isinstance(off, Official) and row['english'] not in builder.fallback and len(off.variants) > 1:
                for i, (text, places) in enumerate(off.variants):
                    variants.append((row['english'], 'content row' if i == off.choice else 'id rows',
                                     text, ' '.join(places) or '(database or elsewhere: content row only)'))
        glossary = []
        for row in rows:
            if row.mapped:
                plain = next((c[2] for c in builder.fan.get(row.english, []) if c[0] == row.id and len(c) > 2), '')
                glossary.append((row.id, row.english, plain, row.text))
        for title, items in (('several official translations (English, use, text, places)', variants),
                             ('variants dropped by the checks (English, text, places, reason)', report['variant_dropped']),
                             ('overrides used', report['override_used']),
                             ('overrides not applied', report['override_problems']),
                             ('fan rows with glossary terms (id, English, fan text, with the terms)', glossary),
                             ('glossary terms the lint rejected (the fan row as written)', report['unmapped']),
                             ('line breaks moved (wrap)', list(report['wrapped'].values())),
                             ('wrap refused (other words or layout than line breaks)', list(report['wrap_refused'].values())),
                             ('squeeze flags', report['squeezed']), ('rejected by the lint', report['rejected'])):
            f.write('\n## %s: %d\n' % (title, len(items)))
            for item in items:
                f.write('\t'.join(str(x) for x in item) + '\n')


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (FormatError, OSError, RuntimeError, struct.error, UnicodeError) as e:
        print('ps2_pal_import: %s' % e, file=sys.stderr)
        sys.exit(1)
