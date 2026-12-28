"""Unit test of analyze_pads.py on synthetic pad logs (no game, no data).

    python tools/pads/test_analyze_pads.py        (or python -m unittest discover -s tools/pads -p "test_*.py")
"""
import io
import os
import contextlib
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import analyze_pads as ap  # noqa: E402

OFF = (False, (0.0, 0.0, 0.0, 0.0), 0)


def pad(buttons=0, lx=0, ly=0, rx=0, ry=0):
    """A connected pad with sticks given in wire units."""
    return (True, (lx / 74.0, ly / 74.0, rx / 74.0, ry / 74.0), buttons)


class Fixture(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()

    def tearDown(self):
        self.dir.cleanup()

    def roundtrip(self, steps, extra=b""):
        path = os.path.join(self.dir.name, "pads.bin")
        ap.write_log(path, steps)
        if extra:
            with open(path, "ab") as f:
                f.write(extra)
        return path

    def analyze(self, steps, **kw):
        a = ap.Analysis(**kw)
        read, cut = ap.read_log(self.roundtrip(steps))
        a.add(read, cut)
        return a.report()


class FormatTests(Fixture):
    def test_the_record_is_the_games_88_bytes(self):
        self.assertEqual(ap.RECORD_SIZE, 88)
        # One record byte for byte as game_main.cpp writes it: u32 frame, then per pad u8, 4 x f32, u32; little endian.
        raw = struct.pack("<I", 7)
        for slot in range(4):
            raw += struct.pack("<B4fI", 1 if slot < 2 else 0, 0.5, -1.0, 0.0, 0.25, 0x4000 if slot == 1 else 0)
        path = os.path.join(self.dir.name, "one.bin")
        with open(path, "wb") as f:
            f.write(raw)
        steps, cut = ap.read_log(path)
        self.assertEqual(cut, 0)
        self.assertEqual(len(steps), 1)
        frame, pads = steps[0]
        self.assertEqual(frame, 7)
        self.assertEqual(pads[0], (True, (37, -74, 0, 19), 0))  # 0.25 * 74 = 18.5 rounds away from zero, as std::round
        self.assertEqual(pads[1][2], 0x4000)
        self.assertFalse(pads[2][0])

    def test_a_cut_off_record_is_ignored_and_counted(self):
        path = self.roundtrip([(1, [pad(), pad(), OFF, OFF])], extra=b"\x01\x02\x03")
        steps, cut = ap.read_log(path)
        self.assertEqual((len(steps), cut), (1, 3))

    def test_units_follow_the_wire(self):
        self.assertEqual(ap.unit(1.5), 74)
        self.assertEqual(ap.unit(-2.0), -74)
        self.assertEqual(ap.unit(float("nan")), 0)
        self.assertEqual(ap.unit(10 / 74.0), 10)


class PredictionTests(Fixture):
    def test_repeat_last_pad_rates(self):
        # Slot 0 presses A on ticks 3-4; slot 1's left stick moves by one unit every tick from tick 1.
        steps = []
        for t in range(11):
            a = pad(0x4000 if t in (3, 4) else 0)
            b = pad(lx=t)
            steps.append((100 + t, [a, b, OFF, OFF]))
        r = self.analyze(steps)
        self.assertEqual(r["ticks"], 10)
        s0 = r["slots"][0]["mispredicted_percent"]
        self.assertEqual(s0["buttons"], 20.0)  # ticks 3 (press) and 5 (release)
        self.assertEqual(s0["left_stick"], 0.0)
        s1 = r["slots"][1]["mispredicted_percent"]
        self.assertEqual(s1["left_stick"], 100.0)
        self.assertEqual(s1["right_stick"], 0.0)
        # Hysteresis 1: a one-unit step is held until the stick moved two units from the sent value.
        self.assertEqual(s1["sticks"]["h1"], 50.0)
        self.assertEqual(s1["sticks"]["h2"], 30.0)
        self.assertEqual(s1["sticks"]["h3"], 20.0)
        # Rollback triggers: all slots (slot 1 changes every tick); without slot 1 only slot 0's two.
        rb = r["rollbacks_per_second"]
        self.assertEqual(rb["all slots"]["h0"]["percent_of_ticks"], 100.0)
        self.assertEqual(rb["without slot 1"]["h0"]["percent_of_ticks"], 20.0)
        self.assertEqual(rb["without slot 0"]["h0"]["ticks_per_second"], 60.0)

    def test_hysteresis_snaps_to_centre_and_rim(self):
        self.assertEqual(ap.hold(2, 0, 3), 0)
        self.assertEqual(ap.hold(72, 74, 3), 74)
        self.assertEqual(ap.hold(-72, -74, 3), -74)
        self.assertEqual(ap.hold(10, 12, 3), 10)
        self.assertEqual(ap.hold(10, 14, 3), 14)
        self.assertEqual(ap.hold(10, 12, 0), 12)

    def test_run_lengths(self):
        # Slot 0: B held 0 for ticks 0-4, pressed at 5-6, 0 again from 7 to 12.
        steps = [(t, [pad(0x8000 if t in (5, 6) else 0), pad(), OFF, OFF]) for t in range(13)]
        s0 = self.analyze(steps)["slots"][0]
        self.assertEqual(s0["holds"]["count"], 3)  # ticks 1-4, 6, 8-12
        self.assertEqual(s0["holds"]["max"], 5)
        self.assertEqual(s0["bursts"]["count"], 2)  # tick 5, tick 7
        self.assertEqual(s0["bursts"]["max"], 1)

    def test_gaps_solo_ticks_and_joins_do_not_predict(self):
        steps = [(0, [pad(), pad(), OFF, OFF]), (1, [pad(), pad(), OFF, OFF]),
                 # a frame gap: no prediction for frame 5
                 (5, [pad(0x10), pad(), OFF, OFF]), (6, [pad(0x10), pad(), OFF, OFF]),
                 # solo (one member): not counted, and the next group tick starts a segment
                 (7, [pad(0x20), OFF, OFF, OFF]), (8, [pad(0x40), pad(), OFF, OFF]), (9, [pad(0x40), pad(), OFF, OFF]),
                 # slot 2 joins: its first tick is not a misprediction
                 (10, [pad(0x40), pad(), pad(0x4000), OFF]), (11, [pad(0x40), pad(), pad(0x4000), OFF])]
        r = self.analyze(steps)
        self.assertEqual(r["segments"], 3)
        self.assertEqual(r["ticks"], 5)  # 1, 6, 9, 10, 11
        self.assertEqual(r["slots"][0]["mispredicted_percent"]["pad"]["h0"], 0.0)
        self.assertEqual(r["slots"][2]["ticks"], 1)
        self.assertEqual(r["rollbacks_per_second"]["all slots"]["h0"]["percent_of_ticks"], 0.0)
        # With solo ticks counted the step from 7 to 8 is a misprediction of slot 0.
        r1 = self.analyze(steps, min_members=1)
        self.assertGreater(r1["slots"][0]["mispredicted_percent"]["buttons"], 0.0)

    def test_batches_count_one_rollback_each(self):
        # A change on every tick 0..11: batch 4 makes three rollbacks (frames 4-7, 8-11, and frame 1-3's batch).
        steps = [(t, [pad(lx=t * 5), pad(), OFF, OFF]) for t in range(12)]
        r = self.analyze(steps, batch=4)
        e = r["rollbacks_per_second"]["all slots"]["h0"]
        self.assertEqual(e["percent_of_ticks"], 100.0)
        seconds = 11 / 60.0
        self.assertAlmostEqual(e["rollbacks_per_second"], round(3 / seconds, 2))

    def test_the_command_line_prints_a_report(self):
        steps = [(t, [pad(0x4000 if t % 4 == 0 else 0), pad(lx=t % 3), OFF, OFF]) for t in range(120)]
        path = self.roundtrip(steps)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(ap.main([path, path, "--own-slot", "0"]), 0)
        text = out.getvalue()
        self.assertIn("slot 0 (own): 119 ticks", text)
        self.assertIn("== all files", text)
        self.assertIn("<- the own slot left out", text)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            ap.main([path, "--json"])
        self.assertIn('"rollbacks_per_second"', out.getvalue())


if __name__ == "__main__":
    unittest.main()
