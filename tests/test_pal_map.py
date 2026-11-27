"""Synthetic tests for tools/l10n/pal_map.py (the PAL import map, docs/L10N_PS2.md 8) and, when
DW4_L10N names a dw4_l10n executable, for the game's own import (`dw4_l10n pal-import`, the code
the game runs): on made-up ISO / AFS / IGB discs it must write byte for byte the catalogs the map
was made from. No original data needed or included."""
import contextlib
import hashlib
import importlib.util
import io
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).parents[1]


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


fixtures = load("test_ps2_pal_import", ROOT / "tests" / "test_ps2_pal_import.py")
pm = load("pal_map", ROOT / "tools" / "l10n" / "pal_map.py")
TOOL = os.environ.get("DW4_L10N", "")

# A Spanish pack: the German one's texts with a "・" slash cell (the Spanish and Italian packs' slash).
SPN = {
    "stg01": {"FONT01": [("mswk1", "Linea uno・dos"), ("mswk2", "Pulsa " + fixtures.A_BUTTON + " ahora"),
                         ("mswk3", "Dos" + fixtures.CRLF + "lineas"), ("mswk4", "Mismas palabras"),
                         ("mswk5", "Tarjeta"), ("mswk6", "El perro"), ("mswk7", "Raro"), ("mswk9", "Valor:")]
              + [(n, "Es " + d) for n, _, _, d in fixtures.EXTRA]},
    "stg02": {"FONT01": [("mswk4", "Otras palabras"), ("mswk12", "Comprar?")]},
}
# Words of the made-up official texts that must never reach the map.
DISC_WORDS = ("Schlichte", "Zeile", "Gleiche", "Worte", "Zwei", "Zeilen", "Holzst", "Haut", "Linea", "Mismas", "Kaufen")


def shipped_fan(full_path, out_path):
    """The synthetic full fan catalog in the shipped form (as dw4_l10n ship writes it)."""
    lines = ["# DW4_PC German fan translation (test)", "id\tenglish_hash\ttranslation\tflags"]
    for line in full_path.read_text(encoding="utf-8").split("\n"):
        cells = line.split("\t")
        if not line or line.startswith("#") or cells[0] == "id" or len(cells) < 3 or not cells[2]:
            continue
        lines.append("\t".join((cells[0], hashlib.sha256(cells[1].encode()).hexdigest()[:16], cells[2], cells[3] if len(cells) > 3 else "")))
    out_path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    return out_path


class MapTests(unittest.TestCase):
    def make(self, langs="de,es", **discs):
        tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, tmp, True)
        gc, image, source, fan = fixtures.build_discs(tmp, spn=SPN, **discs)
        fan = shipped_fan(fan, tmp / "fan_shipped.tsv")
        out, work = tmp / "pal_map.tsv", tmp / "work"
        with contextlib.redirect_stdout(io.StringIO()):
            status = pm.main(["--iso", str(image), "--data", str(gc), "--source", str(source), "--fan", str(fan),
                              "--out", str(out), "--work", str(work), "--langs", langs])
        self.assertEqual(status, 0)
        return tmp, image, fan, out, work

    def test_map_holds_no_disc_text(self):
        tmp, image, fan, out, work = self.make()
        text = out.read_text(encoding="utf-8")
        self.assertEqual(pm.check_map(text), [])
        for word in DISC_WORDS:
            self.assertNotIn(word, text)
        self.assertIn("disc\tSLES_534.05", text)
        expected = (work / "de" / "expected.tsv").read_text(encoding="utf-8")
        self.assertIn("\tSchlichte Zeile ä\t", expected)  # (the catalog has it: it is made from the disc)
        self.assertIn("\tLinea uno/dos\t", (work / "es" / "expected.tsv").read_text(encoding="utf-8"))
        # A bad map row is found.
        self.assertTrue(pm.check_map(text.replace("\tfan\t", "\tGleiche Worte\t", 1)))
        self.assertTrue(pm.check_map(text + "row\tde\t\t0123456789abcdef\tstg01/mswk1\t-\t0,1,dHallo\t\t-\t-\n"))

    def test_edits(self):
        base = "Eins zwei{BR}drei vier"
        final = "Eins{BR}zwei drei{BR}vier"
        edits = pm.make_edits(base, final)
        self.assertEqual(pm.apply_edits(base, edits, {}.get), final)
        self.assertIsNone(pm.make_edits("Eins zwei", "Eins drei"))  # words: not without a disc text
        corpus = pm.Corpus({"stg01/mswk1": "Ausrüst. Skill Hieb", "db:t:0:NAME": "Bonus"})
        edits = pm.make_edits("Ab Hieb-Skill 3", "Ausrüst. Skill Hieb 3", corpus)
        self.assertEqual(edits, "0,14,d0.19@stg01/mswk1,ws")
        self.assertEqual(pm.apply_edits("Ab Hieb-Skill 3", edits, {"stg01/mswk1": "Ausrüst. Skill Hieb"}.get), "Ausrüst. Skill Hieb 3")
        with self.assertRaises(pm.MapError):
            pm.apply_edits("short", "3,9,ws", {}.get)

    def test_replay_falls_back(self):
        tmp, image, fan, out, work = self.make(langs="de")
        rows = [line.split("\t")[2:] for line in out.read_text(encoding="utf-8").split("\n")
                if line.startswith("row\tde\t")]
        fan_rows, order = pm.fan_rows_by_key(str(fan))
        texts = {"stg01/mswk1": "Andere Zeile"}  # the disc's text differs: its hash fails
        output, failed = pm.replay("de", rows, texts, {}, fan_rows, order, "abc123")
        self.assertGreater(failed, 0)
        self.assertIn("\tFan eins\t", output)  # the fan row in its place


@unittest.skipUnless(TOOL and Path(TOOL).is_file(), "DW4_L10N names no dw4_l10n executable")
class GameImportTests(unittest.TestCase):
    """The game's import (src/i18n/pal_import.cpp through dw4_l10n pal-import) on the same discs."""

    def run_tool(self, image, out, fan, map_path):
        return subprocess.run([TOOL, "pal-import", "--iso", str(image), "--map", str(map_path), "--fan", str(fan),
                               "--out", str(out)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8",
                              errors="replace")

    def test_byte_for_byte(self):
        tmp, image, fan, map_path, work = MapTests.make(self)
        proc = self.run_tool(image, tmp / "game", fan, map_path)
        self.assertEqual(proc.returncode, 0, proc.stdout)
        for lang, code in (("de", "de-pal"), ("es", "es-pal")):
            self.assertEqual((tmp / "game" / code / "game.tsv").read_bytes(), (work / lang / "expected.tsv").read_bytes(), lang)
            ini = (tmp / "game" / code / "language.ini").read_text(encoding="utf-8")
            self.assertIn("code=%s\n" % code, ini)
        self.assertIn("name=Deutsch (PAL)\n", (tmp / "game" / "de-pal" / "language.ini").read_text(encoding="utf-8"))

    def test_refusals(self):
        tmp, image, fan, map_path, work = MapTests.make(self)
        data = image.read_bytes()
        cases = []
        us = tmp / "us"
        us.mkdir()
        _, us_image, _, _ = fixtures.build_discs(us, serial="SLUS_211.65")
        cases.append((us_image, "North American"))
        other = tmp / "other.iso"
        other.write_bytes(fixtures.iso({"SYSTEM.CNF": b"BOOT2 = cdrom0:\\SLES_123.45;1\r\n"}))
        cases.append((other, "another game"))
        gc = tmp / "gc.iso"
        gc.write_bytes(b"GDJEB2" + b"\0" * 0x16 + bytes.fromhex("c2339f3d") + b"\0" * 4096)
        cases.append((gc, "GameCube"))
        junk = tmp / "junk.bin"
        junk.write_bytes(b"\x11" * 70000)
        cases.append((junk, "ISO 9660"))
        cut = tmp / "cut.iso"
        cut.write_bytes(data[:len(data) - 6000])
        cases.append((cut, "damaged"))
        for path, words in cases:
            with self.subTest(path=path.name):
                proc = self.run_tool(path, tmp / ("out_" + path.stem), fan, map_path)
                self.assertEqual(proc.returncode, 1, proc.stdout)
                self.assertIn(words, proc.stdout)
                self.assertFalse((tmp / ("out_" + path.stem)).exists())

    def test_changed_fan_row(self):
        """A fan row with a glossary term whose fan text was edited keeps its own wording; the disc is not blamed."""
        tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, tmp, True)
        gc, image, source, fan = fixtures.build_discs(tmp, spn=SPN)
        fan = shipped_fan(fan, tmp / "fan_shipped.tsv")
        terms = tmp / "terms.tsv"
        terms.write_text("# fan term -> official term\nKatze\tZeile\n", encoding="utf-8")
        map_path, work = tmp / "pal_map.tsv", tmp / "work"
        with contextlib.redirect_stdout(io.StringIO()):
            status = pm.main(["--iso", str(image), "--data", str(gc), "--source", str(source), "--fan", str(fan),
                              "--out", str(map_path), "--work", str(work), "--langs", "de", "--glossary", "de=" + str(terms)])
        self.assertEqual(status, 0)
        self.assertIn("\tFan Zeile\t", (work / "de" / "expected.tsv").read_text(encoding="utf-8"))
        proc = self.run_tool(image, tmp / "same", fan, map_path)
        self.assertIn("0 failed their hashes; the map's reference file", proc.stdout)
        edited = tmp / "fan_edited.tsv"
        edited.write_text(fan.read_text(encoding="utf-8").replace("\tFan Katze\t", "\tFan Katze!\t"), encoding="utf-8", newline="\n")
        proc = self.run_tool(image, tmp / "game", edited, map_path)
        self.assertIn("0 failed their hashes; 1 fan rows not the map's", proc.stdout)
        self.assertIn("\tFan Katze!\t", (tmp / "game" / "de-pal" / "game.tsv").read_text(encoding="utf-8"))
        ini = (tmp / "game" / "de-pal" / "language.ini").read_text(encoding="utf-8")
        self.assertIn("pal_map=" + hashlib.sha256(map_path.read_bytes()).hexdigest()[:16] + "\n", ini)

    def test_changed_text(self):
        tmp, image, fan, map_path, work = MapTests.make(self)
        data = bytearray(image.read_bytes())
        at = data.find("Gleiche Worte".encode("utf-16-le"))
        self.assertGreater(at, 0)
        while at >= 0:  # every copy of the text (the ger packs)
            data[at:at + 2] = "K".encode("utf-16-le")
            at = data.find("Gleiche Worte".encode("utf-16-le"), at + 2)
        changed = tmp / "changed.iso"
        changed.write_bytes(bytes(data))
        proc = self.run_tool(changed, tmp / "game", fan, map_path)
        self.assertEqual(proc.returncode, 1, proc.stdout)  # written, but not the reference
        self.assertIn("1 failed their hashes", proc.stdout)
        text = (tmp / "game" / "de-pal" / "game.tsv").read_text(encoding="utf-8")
        self.assertNotIn("Kleiche", text)  # the changed text is not taken
        # Most texts changed: a hash mismatch stops the import.
        data = bytearray(image.read_bytes())
        for word in ("Schlichte", "Zeile", "Zwei", "Andere", "Kaufen", "Wert", "Gleiche"):
            encoded = word.encode("utf-16-le")
            at = data.find(encoded)
            while at >= 0:
                data[at:at + 2] = "Q".encode("utf-16-le")
                at = data.find(encoded, at + 2)
        changed.write_bytes(bytes(data))
        proc = self.run_tool(changed, tmp / "game2", fan, map_path)
        self.assertEqual(proc.returncode, 1, proc.stdout)
        self.assertIn("hash mismatch", proc.stdout)


if __name__ == "__main__":
    unittest.main()
