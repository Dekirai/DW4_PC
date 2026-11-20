"""Synthetic tests for tools/l10n/ps2_pal_import.py: hand-made ISO 9660, AFS and
IGB containers with made-up strings; no original data needed or included."""
import contextlib
import importlib.util
import io
import os
import shutil
import struct
import tempfile
import unittest
from pathlib import Path

spec = importlib.util.spec_from_file_location(
    "ps2_pal_import", Path(__file__).parents[1] / "tools" / "l10n" / "ps2_pal_import.py")
imp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(imp)

# ---------------------------------------------------------------------------- a tiny IGB v6 writer

FIELD_TYPES = ["igUnsignedIntMetaField", "igIntMetaField", "igShortMetaField", "igBoolMetaField",
               "igStringMetaField", "igObjectRefMetaField", "igMemoryRefMetaField"]
FT = {name: i for i, name in enumerate(FIELD_TYPES)}
U32, I32, I16, BOOL, STR, OREF, MREF = ("igUnsignedIntMetaField", 4), ("igIntMetaField", 4), \
    ("igShortMetaField", 2), ("igBoolMetaField", 1), ("igStringMetaField", 4), ("igObjectRefMetaField", 4), \
    ("igMemoryRefMetaField", 4)
# name: (parent, slots, [(slot, field)])
TYPES = {
    "igObjectDirEntry": (None, 12, [(11, U32)]),
    "igMemoryDirEntry": (None, 14, [(7, U32), (10, I32), (11, BOOL), (12, I32), (13, I32)]),
    "igObject": (None, 2, []),
    "igObjectList": ("igObject", 5, [(2, U32), (3, U32), (4, MREF)]),
    "igNamedObject": ("igObject", 3, [(2, STR)]),
    "igNamedObjectList": ("igObjectList", 5, []),
    "beNDMWAfsSetupInfo": ("igObject", 7, [(2, STR), (5, OREF), (6, OREF)]),
    "beNDMWAfsSetupDataList": ("igObjectList", 5, []),
    "beNDMWAfsSetupData": ("igObject", 4, [(2, STR), (3, I32)]),
    "igAdxAfsFileList": ("igObjectList", 5, []),
    "igAdxAfsFile": ("igObject", 6, [(2, STR), (3, OREF), (4, I16), (5, I16)]),
    "beFontInfo": ("igObject", 8, [(2, STR), (7, OREF)]),
    "beUnicodeObj": ("igObject", 4, [(2, STR), (3, MREF)]),
    "beUnicodeObjList": ("igObjectList", 5, []),
    "beDBManagerInfo": ("igObject", 8, [(2, STR), (7, OREF)]),
    "beDataBase": ("igObject", 14, [(12, OREF), (13, OREF)]),
    "beDBStr": ("igObject", 3, [(2, STR)]),
}
# A type's field list holds its ancestors' fields too (the record layout is the whole object's).
for _name in TYPES:
    _parent, _slots, _fields = TYPES[_name]
    if _parent:
        TYPES[_name] = (_parent, _slots, TYPES[_parent][2] + _fields)
TYPE_NAMES = list(TYPES)
TI = {name: i for i, name in enumerate(TYPE_NAMES)}
NULL = 0xFFFFFFFF


def pad4(b):
    return b + b"\0" * (-len(b) % 4)


class IgbWriter:
    def __init__(self):
        self.refs = []  # ("o", type, values) or ("m", bytes)

    def obj(self, type_name, **values):
        self.refs.append(("o", type_name, values))
        return len(self.refs) - 1

    def mem(self, data):
        self.refs.append(("m", data))
        return len(self.refs) - 1

    def lst(self, type_name, items):
        data = self.mem(b"".join(struct.pack("<I", NULL if r is None else r) for r in items))
        return self.obj(type_name, s2=len(items), s3=len(items), s4=data)

    @staticmethod
    def record(type_name, values):
        body = b""
        for slot, (ftype, size) in TYPES[type_name][2]:
            v = values.get("s%d" % slot)
            if ftype == "igStringMetaField":
                raw = (v or b"") + b"\0"
                body += pad4(struct.pack("<I", len(raw)) + raw)
            elif ftype in ("igObjectRefMetaField", "igMemoryRefMetaField"):
                body += struct.pack("<I", NULL if v is None else v)
            elif ftype == "igShortMetaField":
                body += pad4(struct.pack("<h", v or 0))
            elif ftype == "igBoolMetaField":
                body += pad4(struct.pack("<B", v or 0))
            elif ftype == "igIntMetaField":
                body += struct.pack("<i", v or 0)
            else:
                body += struct.pack("<I", v or 0)
        return struct.pack("<II", TI[type_name], 8 + len(body)) + body

    def build(self, root):
        names = b"".join(n.encode() + b"\0" for n in FIELD_TYPES)
        ftypes = b"".join(struct.pack("<III", len(n) + 1, 1, 0) for n in FIELD_TYPES) + names
        desc, dyn = b"", b""
        for name in TYPE_NAMES:
            parent, slots, fields = TYPES[name]
            desc += struct.pack("<IIIIiI", len(name) + 1, 1, 0, len(fields), -1 if parent is None else TI[parent], slots)
            dyn += name.encode() + b"\0" + b"".join(struct.pack("<HHH", FT[f[0]], s, f[1]) for s, f in fields)
        otypes = desc + dyn
        # Shared directory entries: one per object type, one per memory size.
        entries, entry_of = [], {}

        def entry(key, type_name, values):
            if key not in entry_of:
                entry_of[key] = len(entries)
                entries.append(self.record(type_name, values))
            return entry_of[key]

        index, objects, memories, nobj, nmem = [], b"", b"", 0, 0
        for ref in self.refs:
            if ref[0] == "o":
                index.append(entry(("o", ref[1]), "igObjectDirEntry", {"s11": TI[ref[1]]}))
                objects += self.record(ref[1], ref[2])
                nobj += 1
            else:
                index.append(entry(("m", len(ref[1])), "igMemoryDirEntry", {"s7": len(ref[1]), "s10": -1, "s12": -1, "s13": -1}))
                memories += pad4(ref[1])
                nmem += 1
        entry_block = b"".join(entries)
        index_block = struct.pack("<II", 8 + 2 * len(index), len(index)) + b"".join(struct.pack("<H", i) for i in index)
        header = struct.pack("<12I", len(entry_block), len(entries), len(otypes), len(TYPE_NAMES), len(objects), nobj,
                             len(memories), nmem, len(ftypes), len(FIELD_TYPES), 0xFADA, 0xA0000000 | 6)
        return (header + ftypes + struct.pack("<I", 4) + otypes + entry_block + index_block +
                struct.pack("<I", NULL if root is None else root) + objects + memories)


def pack_igb(fonts, db=None):
    """fonts: {font info name: [(string name, text)]}; db: {table: (columns, rows of bytes)}."""
    w = IgbWriter()
    infos = []
    for fname, strings in fonts.items():
        items = [w.obj("beUnicodeObj", s2=n.encode(), s3=w.mem(t.encode("utf-16-le") + b"\0\0")) for n, t in strings]
        infos.append(w.obj("beFontInfo", s2=fname.encode(), s7=w.lst("beUnicodeObjList", items)))
    for table, (columns, rows) in (db or {}).items():
        names = [w.obj("beDBStr", s2=c.encode()) for c in columns]
        values = [w.obj("beDBStr", s2=v) for row in rows for v in row]
        base = w.obj("beDataBase", s12=w.lst("igObjectList", names), s13=w.lst("igObjectList", values))
        infos.append(w.obj("beDBManagerInfo", s2=table.encode(), s7=base))
    return w.build(w.lst("igObjectList", infos))


def catalog_igb(paths, archives):
    """paths: {logical path: (archive, entry)}; archives: [(name, entries)]."""
    w = IgbWriter()
    files = []
    for path, (archive, entry) in paths.items():
        *dirs, base = path.split("/")
        dlist = w.lst("igNamedObjectList", [w.obj("igNamedObject", s2=d.encode()) for d in dirs])
        files.append(w.obj("igAdxAfsFile", s2=base.encode(), s3=dlist, s4=archive, s5=entry))
    data = [w.obj("beNDMWAfsSetupData", s2=n.encode(), s3=c) for n, c in archives]
    setup = w.obj("beNDMWAfsSetupInfo", s2=b"root", s5=w.lst("igAdxAfsFileList", files),
                  s6=w.lst("beNDMWAfsSetupDataList", data))
    return w.build(w.lst("igObjectList", [setup]))


def afs(members):
    count = len(members)
    offset = (8 + 8 * count + 8 + 2047) // 2048 * 2048
    table, body = b"", b""
    for m in members:
        table += struct.pack("<II", offset + len(body), len(m))
        body += m + b"\0" * (-len(m) % 2048)
    head = b"AFS\0" + struct.pack("<I", count) + table + struct.pack("<II", 0, 0)
    return head + b"\0" * (offset - len(head)) + body


def iso(files):
    """A one-directory ISO 9660 image of {NAME: bytes}."""
    def record(name, lba, size, is_dir):
        n = len(name)
        rec = struct.pack("<BBI", 0, 0, lba) + struct.pack(">I", lba) + struct.pack("<I", size) + struct.pack(">I", size)
        rec += b"\0" * 7 + bytes([2 if is_dir else 0, 0, 0]) + struct.pack("<H", 1) + struct.pack(">H", 1)
        rec += bytes([n]) + name + (b"\0" if n % 2 == 0 else b"")
        return bytes([len(rec) + 1]) + rec[1:] if False else bytes([33 + n + (1 if n % 2 == 0 else 0)]) + rec[1:]

    lba = 19
    placed = {}
    for name, data in files.items():
        placed[name] = (lba, data)
        lba += (len(data) + 2047) // 2048
    root = record(b"\0", 18, 2048, True) + record(b"\1", 18, 2048, True)
    for name, (at, data) in placed.items():
        root += record(name.encode() + b";1", at, len(data), False)
    pvd = bytearray(2048)
    pvd[0:7] = b"\x01CD001\x01"
    pvd[156:156 + 34] = record(b"\0", 18, 2048, True)
    image = bytearray(16 * 2048) + pvd + bytearray(b"\xff" + b"CD001\x01" + b"\0" * 2041) + root.ljust(2048, b"\0")
    for name, (at, data) in placed.items():
        image += data + b"\0" * (-len(data) % 2048)
    return bytes(image)


# Made-up strings. 'ä' in the PAL packs is the glyph-slot kanji U+6893 (Shift-JIS 0x88B2).
SLOT_AE = "梓"
CRLF = "\r\n"
A_BUTTON = "≪"


def build_discs(tmp):
    gc = {
        "stg01": {"FONT01": [("mswk1", "Plain line one"), ("mswk2", "Press " + A_BUTTON + " now"),
                             ("mswk3", "Two" + CRLF + "lines"), ("mswk4", "Same words"),
                             ("mswk5", "Card slot text"), ("mswk6", "The cat sat on the mat today"),
                             ("mswk7", "Odd glyphs here"), ("mswk9", "Value:")]},
        "stg02": {"FONT01": [("mswk4", "Same words"), ("mswk8", "Only on the cube")]},
    }
    eng = {
        "stg01": {"FONT01": [("mswk1", "Plain line one"), ("mswk2", "Press " + A_BUTTON + " button now"),
                             ("mswk3", "Two" + CRLF + "lines"), ("mswk4", "Same words"),
                             ("mswk5", "Card slot text"), ("mswk6", "The dog sat on the mat today"),
                             ("mswk7", "Odd glyphs here"), ("mswk9", "Value:")]},
        "stg02": {"FONT01": [("mswk4", "Same words")]},
    }
    ger = {
        "stg01": {"FONT01": [("mswk1", "Schlichte Zeile " + SLOT_AE), ("mswk2", "Dr" + "按" + "cke " + A_BUTTON + " jetzt"),
                             ("mswk3", "Zwei" + CRLF + "Zeilen"), ("mswk4", "Gleiche Worte"),
                             ("mswk5", "Kartenん"), ("mswk6", "Der Hund"),
                             ("mswk7", "Seltsam ん"), ("mswk9", "Wert")]},
        "stg02": {"FONT01": [("mswk4", "Andere Worte")]},
    }
    db_cols = ["LABEL", "NAME", "TXT"]
    gc_db = {"weapon": (db_cols, [[b"k0", b"Stick of Wood", b"Hits things"]])}
    eng_db = {"weapon": (db_cols, [[b"k0", b"Stick of Wood", b"Hits things"]])}
    ger_db = {"weapon": (db_cols, [[b"k0", b"Holzst\x88\xc2ck", b"Haut zu"]])}  # 0x88C2 = u-umlaut
    # GameCube: an extracted folder.
    gc_members, gc_paths = [], {}
    for stage, fonts in gc.items():
        gc_paths["%s/separate/usa_pack.igb" % stage] = (0, len(gc_members))
        gc_members.append(pack_igb(fonts, gc_db if stage == "stg01" else None))
    folder = Path(tmp) / "gc" / "files"
    folder.mkdir(parents=True)
    (folder / "ndmw.igb").write_bytes(catalog_igb(gc_paths, [("ndmw.afs", len(gc_members))]))
    (folder / "ndmw.afs").write_bytes(afs(gc_members))
    # PS2: an ISO with upper-case names.
    members, paths = [], {}
    for variant, texts, db in (("eng", eng, eng_db), ("ger", ger, ger_db)):
        for stage, fonts in texts.items():
            paths["%s/separate/%s_pack.igb" % (stage, variant)] = (0, len(members))
            members.append(pack_igb(fonts, db if stage == "stg01" else None))
    image = iso({"NDMW.IGB": catalog_igb(paths, [("ndmw.afs", len(members))]), "NDMW.AFS": afs(members)})
    (Path(tmp) / "ps2.iso").write_bytes(image)
    source = Path(tmp) / "game_en.tsv"
    head = "# revision=abc123\nid\tenglish\ttranslation\tflags\tclass\twhere\n"
    body = "".join("\t%s\t\t\t%s\t%s\n" % (e, c, w) for e, c, w in (
        ("Plain line one", "dialog", "stg01/mswk1"), ("Press {A} now", "dialog", "stg01/mswk2"),
        ("Two{BR}lines", "dialog", "stg01/mswk3"), ("Same words", "ui_status", "stg01/mswk4"),
        ("Card slot text", "memcard", "stg01/mswk5"), ("The cat sat on the mat today", "dialog", "stg01/mswk6"),
        ("Odd glyphs here", "dialog", "stg01/mswk7"), ("Only on the cube", "dialog", "stg02/mswk8"),
        ("Stick of Wood", "db_name", "db:weapon:0:NAME"), ("Hits things", "db_txt", "db:weapon:0:TXT"),
        ("Blue Card", "card", "db:card:0:NAME"), ("Value:", "ui_status", "stg01/mswk9")))
    source.write_text(head + body, encoding="utf-8")
    fan = Path(tmp) / "fan.tsv"
    fan.write_text("# fan\nid\tenglish\ttranslation\tflags\tnotes\n" + "".join("\t%s\t%s\t%s\t%s\n" % r for r in (
        ("Plain line one", "Fan eins", "", ""), ("Card slot text", "Fan Karte", "", "a note"),
        ("The cat sat on the mat today", "Fan Katze", "squeeze=0.95", ""), ("Odd glyphs here", "Fan seltsam", "", ""),
        ("Blue Card", "Blaue Karte", "", ""), ("Lv", "St", "", ""), ("Value:", "Wert:", "", ""))), encoding="utf-8")
    return Path(tmp) / "gc", Path(tmp) / "ps2.iso", source, fan


class TextTests(unittest.TestCase):
    def test_slot_letters(self):
        self.assertEqual(imp.unslot("B" + SLOT_AE + "r"), "Bär")
        for cell, letter in (("袷", "ö"), ("按", "ü"), ("挨", "Ä"), ("旭", "ß")):
            self.assertEqual(imp.slot_letter(cell), letter)
        self.assertIsNone(imp.slot_letter("亜"))  # the R button glyph stays a token
        self.assertIsNone(imp.slot_letter("a"))

    def test_encode_tokens(self):
        self.assertEqual(imp.encode("a\r\nbあcい" + A_BUTTON + "亜\r\t\n"), "a{BR}b/c;{A}{R}{CR}{TAB}{LF}")
        self.assertEqual(imp.encode("x・y", ("あ", "・")), "x/y")
        self.assertEqual(imp.foreign_cells("ok ん 一"), ["ん", "一"])

    def test_db_text(self):
        bad = imp.collections.Counter()
        self.assertEqual(imp.db_text(b"M\x88\xb2rz\x81\xe1\x99\x99", bad), "März≪")
        self.assertEqual(dict(bad), {0x9999: 1})

    def test_platform_wording(self):
        self.assertTrue(imp.platform_wording("Press {A} to go", "Press the {A} button to go"))
        self.assertTrue(imp.platform_wording("Tilt {STICK}{BR}now", "Tilt {STICK} stick now"))
        self.assertFalse(imp.platform_wording("Press {A} to go", "Press {A} to run"))
        self.assertFalse(imp.platform_wording("same", "same"))

    def test_only_breaks_moved(self):
        self.assertTrue(imp.only_breaks_moved("one two{BR}three", "one{BR}two three"))
        self.assertFalse(imp.only_breaks_moved("one two", "one too"))
        self.assertFalse(imp.only_breaks_moved("eine Haus-{BR}tür", "eine{BR}Haus- tür"))
        self.assertTrue(imp.only_breaks_moved("eine Haus-{BR}tür hier", "eine{BR}Haus-{BR}tür hier"))


class ContainerTests(unittest.TestCase):
    def test_igb_pack_and_database(self):
        doc = imp.Igb(pack_igb({"F": [("m1", "Hi" + CRLF), ("m2", "")]}, {"t": (["NAME", "X"], [[b"n0", b"x0"], [b"n1", b"x1"]])}))
        self.assertEqual(imp.pack_texts(doc), [("F", 0, "m1", "Hi\r\n"), ("F", 1, "m2", "")])
        self.assertEqual(imp.db_cells(doc), {"db:t:0:NAME": b"n0", "db:t:1:NAME": b"n1"})

    def test_igb_rejects_damage(self):
        good = pack_igb({"F": [("m1", "Hi")]})
        for bad in (good[:40], good[:40] + b"\0\0\0\0" + good[44:], good[:44] + struct.pack("<I", 0xA0000005) + good[48:],
                    good[:len(good) // 2]):
            with self.subTest(size=len(bad)), self.assertRaises((imp.FormatError, struct.error)):
                doc = imp.Igb(bad)
                imp.pack_texts(doc)

    def test_iso_afs_catalog(self):
        member = pack_igb({"F": [("m1", "Hi")]})
        cat = catalog_igb({"s/separate/eng_pack.igb": (0, 0)}, [("ndmw.afs", 1)])
        image = iso({"NDMW.IGB": cat, "NDMW.AFS": afs([member])})
        mount = imp.mount_iso(io.BytesIO(image))
        self.assertEqual(sorted(mount.files), ["s/separate/eng_pack.igb"])
        self.assertEqual(mount.read("s/separate/eng_pack.igb"), member)
        with self.assertRaises(imp.FormatError):
            imp.mount_iso(io.BytesIO(iso({"NDMW.IGB": cat})))  # the archive is missing
        with self.assertRaises(imp.FormatError):
            imp.Afs(imp.Region(io.BytesIO(b"AFS\0" + struct.pack("<III", 1, 4096, 10)), 0, 16))


class ImportTests(unittest.TestCase):
    def run_import(self, *extra):
        tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, tmp, True)
        gc, image, source, fan = build_discs(tmp)
        out = Path(tmp) / "out" / "game.tsv"
        with contextlib.redirect_stdout(io.StringIO()):
            imp.main(["--iso", str(image), "--data", str(gc), "--source", str(source), "--fan", str(fan),
                      "--out", str(out), "--report", str(Path(tmp) / "report.txt")] + list(extra))
        rows = [l.split("\t") for l in out.read_text(encoding="utf-8").split("\n")
                if l and not l.startswith("#") and not l.startswith("id\t")]
        return tmp, {(r[0], r[1]): r for r in rows}, (Path(tmp) / "report.txt").read_text(encoding="utf-8")

    def test_rows(self):
        tmp, rows, report = self.run_import()
        get = lambda e, i="": rows[(i, e)][2]
        self.assertEqual(get("Plain line one"), "Schlichte Zeile ä")      # exact, slot decoded
        self.assertTrue(rows[("", "Plain line one")][4].startswith("ps2 exact"))
        self.assertEqual(get("Press {A} now"), "Drücke {A} jetzt")         # the PS2 only added "button"
        self.assertTrue(rows[("", "Press {A} now")][4].startswith("ps2 platform_wording"))
        self.assertEqual(get("Two{BR}lines"), "Zwei{BR}Zeilen")
        self.assertEqual(get("Card slot text"), "Fan Karte")                    # memory card: the fan row
        self.assertEqual(rows[("", "Card slot text")][4], "fan a note")
        self.assertEqual(rows[("", "The cat sat on the mat today")][2:4], ["Fan Katze", "squeeze=0.95"])  # reworded
        self.assertEqual(get("Odd glyphs here"), "Fan seltsam")                 # a platform cell: the fan row
        self.assertNotIn(("", "Only on the cube"), rows)                        # no counterpart, no fan row: English
        self.assertEqual(get("Stick of Wood"), "Holzstück")                # a database cell
        self.assertEqual(get("Hits things"), "Haut zu")
        self.assertEqual(get("Blue Card"), "Blaue Karte")                       # cards: the fan row
        self.assertEqual(get("Lv"), "St")                                       # fan rows outside the export stay
        self.assertEqual(get("Value:"), "Wert:")                                # the official text lost its ':'
        # Two translations of one English text: the content row plus an id row for the other place
        # (a tie keeps the export's first place).
        self.assertEqual(get("Same words"), "Gleiche Worte")
        self.assertEqual(get("Same words", "stg02/mswk4"), "Andere Worte")
        self.assertIn("reworded on the PS2: The dog sat on the mat today", report)
        self.assertIn("platform or CJK cells: U+3093", report)

    def test_accept_reworded(self):
        _, rows, _ = self.run_import("--accept-reworded")
        self.assertEqual(rows[("", "The cat sat on the mat today")][2], "Der Hund")

    def test_language_ini(self):
        tmp, _, _ = self.run_import("--language-ini", "Deutsch (PS2)")
        text = (Path(tmp) / "out" / "language.ini").read_text(encoding="utf-8")
        self.assertIn("name=Deutsch (PS2)", text)
        self.assertIn("code=de", text)

    def test_lint_loop(self):
        """The wrap / lint decisions with a stand-in for dw4_l10n."""
        tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, tmp, True)
        source = [{"english": e, "class": "dialog", "where": ""} for e in ("A b", "C d", "E f", "G h")]
        aligned = {"A b": imp.Official("exact", [("Eins zwei drei", [])], "A b"),
                   "C d": imp.Official("exact", [("Lang-{BR}wort hier", [])], "C d"),
                   "E f": imp.Official("exact", [("Zu breit", []), ("Schmal", ["s/m1"])], "E f"),
                   "G h": imp.Official("exact", [("Nichts passt", [])], "G h")}
        fan = {"G h": [["", "G h", "Fan G", ""]]}
        builder = imp.Builder(source, aligned, fan, ["G h"])
        calls = []

        def fake(args, log):
            calls.append(args[1])
            catalog = args[args.index("--catalog") + 1]
            _, _, rows = imp.read_tsv(catalog)
            if args[1] == "wrap":
                out = args[args.index("--out") + 1]
                with open(out, "w", encoding="utf-8") as f:
                    for r in rows:
                        if r[1] == "A b":
                            r[2] = "Eins{BR}zwei drei"
                        if r[1] == "C d" and "squeeze" not in r[3]:
                            r[2] = "Lang- wort{BR}hier"
                        f.write("\t".join(r) + "\n")
                return "wrap"
            lines, report = {}, args[args.index("--report") + 1]
            text = open(catalog, encoding="utf-8").read().split("\n")
            for n, line in enumerate(text, 1):
                c = line.split("\t")
                if len(c) < 3 or line.startswith("#") or c[0] == "id":
                    continue
                if c[2] == "Lang-{BR}wort hier" and "squeeze" not in c[3]:
                    lines[n] = "NEEDS_SQUEEZE\t101%\t\t\t101 % of the box: fits with squeeze=0.98 (the last resort)"
                elif c[2] in ("Zu breit", "Nichts passt"):
                    lines[n] = "ERROR\t130%\t\t\t130 % of the box: shorten it"
                else:
                    lines[n] = "OK\t50%\t\t\t"
            with open(report, "w", encoding="utf-8") as f:
                f.write("".join("line %d\t%s\n" % kv for kv in sorted(lines.items())) + "summary: x\nresult: passed\n")
            return "summary: x"

        original = imp.run_tool
        imp.run_tool = fake
        try:
            report = {"wrapped": {}, "wrap_refused": {}, "squeezed": [], "rejected": [],
                      "glyphs": imp.collections.Counter(), "lint_path": os.path.join(tmp, "lint.txt")}
            rows = imp.lint_loop(builder, ["# revision=x"], os.path.join(tmp, "game.tsv"), "tool", "src", "data",
                                 lambda t: None, report)
        finally:
            imp.run_tool = original
        got = {(r.id, r.english): (r.text, r.flags, r.origin) for r in rows}
        self.assertEqual(got[("", "A b")], ("Eins{BR}zwei drei", "", "ps2"))            # breaks moved
        self.assertEqual(got[("", "C d")], ("Lang-{BR}wort hier", "squeeze=0.98", "ps2"))  # wrap refused, squeezed
        self.assertEqual(got[("", "E f")], ("Schmal", "", "ps2"))                       # the next variant
        self.assertNotIn(("s/m1", "E f"), got)
        self.assertEqual(got[("", "G h")], ("Fan G", "", "fan"))                        # rejected: the fan row
        self.assertEqual(len(report["wrap_refused"]), 1)
        self.assertEqual(calls[-1], "lint")


if __name__ == "__main__":
    unittest.main()
