"""Pad recordings for the rollback prediction (docs/SEAMLESS.md 6.13.9).

Reads DW4_PAD_LOG files (the pad log of the test tools; little endian, no header): per step a u32 host frame, then four
pads of connected u8, left x / y and right x / y as f32, buttons u32 (88 bytes). Online the game writes it after the
session handed out the sealed pads, so one file holds the pads of every member of the instance.

The prediction measured is the rollback design's: every slot repeats its last sealed pad (6.13.6). Per slot it prints

- the misprediction rate: the share of ticks whose pad differs from the tick before, for the buttons, the left stick,
  the right stick and the whole pad (sticks compared in the wire's units, round(v * 74), SEAMLESS.md 6.4);
- the same with a stick hysteresis of 1-3 units: a stick axis keeps its sent value until it moved more than N units
  from it, or reached the centre (0) or the rim (+-74), so the simulation would see the held value;
- the run lengths: ticks a pad stays unchanged (holds) and consecutive ticks in which it changes (bursts);

and the ticks per second that would start a rollback: a tick where any other member's pad differs from the
prediction. The recording machine's own pad never mispredicts on that machine, so the rate is printed with every
slot left out in turn (--own-slot marks the recording machine's slot), and with --batch K for sealed pads that arrive
K ticks at a time (one rollback per batch with a misprediction).

Only ticks with at least --min-members connected slots count (default 2: a solo game is not online play), and only
ticks whose step directly follows the one before (a frame gap, a load without steps or a new session starts a new
segment, whose first tick has no prediction).

    python tools/pads/analyze_pads.py FILE [FILE ...] [--own-slot N] [--min-members M] [--batch K] [--json]
"""
import argparse
import json
import math
import os
import struct
import sys

RECORD = struct.Struct("<I" + "B4fI" * 4)
RECORD_SIZE = RECORD.size  # 88
STICK_STEPS = 74
TICKS_PER_SECOND = 60.0
HYSTERESIS = (0, 1, 2, 3)
SLOTS = 4


def unit(value):
    """One stick axis in the wire's units (pad_wire.cpp's quantize_axis)."""
    if not math.isfinite(value):
        return 0
    scaled = max(-1.0, min(1.0, value)) * STICK_STEPS
    rounded = int(math.floor(abs(scaled) + 0.5))  # (std::round: halves away from zero)
    return max(-STICK_STEPS, min(STICK_STEPS, rounded if scaled >= 0 else -rounded))


def read_log(path):
    """The steps of a pad log: [(frame, [(connected, (lx, ly, rx, ry) in units, buttons) x 4])], plus the bytes of an
    incomplete last record (a recording cut off by a crash)."""
    with open(path, "rb") as f:
        data = f.read()
    steps = []
    whole = len(data) - len(data) % RECORD_SIZE
    for offset in range(0, whole, RECORD_SIZE):
        v = RECORD.unpack_from(data, offset)
        pads = []
        for slot in range(SLOTS):
            connected, lx, ly, rx, ry, buttons = v[1 + slot * 6:7 + slot * 6]
            pads.append((connected != 0, (unit(lx), unit(ly), unit(rx), unit(ry)), buttons))
        steps.append((v[0], pads))
    return steps, len(data) - whole


def write_log(path, steps):
    """Writes steps as the game does (tests): [(frame, [(connected, (lx, ly, rx, ry) floats, buttons) x 4])]."""
    with open(path, "wb") as f:
        for frame, pads in steps:
            values = [frame]
            for connected, sticks, buttons in pads:
                values += [1 if connected else 0] + [float(x) for x in sticks] + [buttons]
            f.write(RECORD.pack(*values))


def hold(previous, value, n):
    """A stick axis with hysteresis n: the value the simulation would see."""
    if n == 0 or value == previous:
        return value
    if abs(value - previous) > n or value == 0 or abs(value) == STICK_STEPS:
        return value
    return previous


def runs_summary(lengths):
    if not lengths:
        return {"count": 0}
    s = sorted(lengths)

    def pct(p):
        return s[min(len(s) - 1, int(p * len(s)))]

    buckets = [(1, 1), (2, 2), (3, 4), (5, 8), (9, 16), (17, 32), (33, 64), (65, 10 ** 12)]
    hist = {}
    for lo, hi in buckets:
        name = str(lo) if lo == hi else ("%d-%d" % (lo, hi) if hi < 10 ** 12 else "%d+" % lo)
        hist[name] = sum(1 for x in s if lo <= x <= hi)
    return {"count": len(s), "mean": round(sum(s) / len(s), 2), "median": pct(0.5), "p10": pct(0.1), "p90": pct(0.9),
            "max": s[-1], "histogram": hist}


class Analysis:
    """Counts over one or more pad logs."""

    def __init__(self, min_members=2, batch=1):
        self.min_members = min_members
        self.batch = max(1, batch)
        self.steps = 0
        self.ticks = 0  # ticks with a prediction (counted ticks after the first of a segment)
        self.segments = 0
        self.truncated = 0
        self.slots = [self._slot() for _ in range(SLOTS)]
        # rollback triggers: key (left-out slot or None, hysteresis) -> ticks / batches with a misprediction
        self.trigger_ticks = {}
        self.trigger_batches = {}

    @staticmethod
    def _slot():
        return {"ticks": 0, "buttons": 0, "left": 0, "right": 0, "any": {n: 0 for n in HYSTERESIS},
                "sticks": {n: 0 for n in HYSTERESIS}, "holds": [], "bursts": [], "_hold": 0, "_burst": 0}

    def _close_runs(self, slot):
        st = self.slots[slot]
        if st["_hold"]:
            st["holds"].append(st["_hold"])
        if st["_burst"]:
            st["bursts"].append(st["_burst"])
        st["_hold"] = st["_burst"] = 0

    def add(self, steps, truncated=0):
        self.truncated += truncated
        prev_frame = None
        prev = None  # the previous counted step's pads and held sticks per hysteresis
        batches = {}
        for frame, pads in steps:
            self.steps += 1
            members = sum(1 for p in pads if p[0])
            follows = prev is not None and frame == prev_frame + 1
            prev_frame = frame
            if members < self.min_members:
                if prev is not None:
                    for slot in range(SLOTS):
                        self._close_runs(slot)
                prev = None
                continue
            if not follows:
                for slot in range(SLOTS):
                    self._close_runs(slot)
                self.segments += 1
                prev = {"pads": pads, "held": {n: [p[1] for p in pads] for n in HYSTERESIS}}
                continue
            self.ticks += 1
            changed = {}  # (slot, n) -> the pad differs from the prediction
            held_now = {n: [] for n in HYSTERESIS}
            for slot in range(SLOTS):
                connected, sticks, buttons = pads[slot]
                was_connected, _, was_buttons = prev["pads"][slot]
                for n in HYSTERESIS:
                    before = prev["held"][n][slot]
                    held_now[n].append(tuple(hold(b, v, n) for b, v in zip(before, sticks)))
                if not (connected and was_connected):
                    # (A slot that joins or leaves: membership is the relay's event, not a prediction.)
                    self._close_runs(slot)
                    continue
                st = self.slots[slot]
                st["ticks"] += 1
                b = buttons != was_buttons
                st["buttons"] += b
                before0 = prev["held"][0][slot]
                st["left"] += sticks[:2] != before0[:2]
                st["right"] += sticks[2:] != before0[2:]
                for n in HYSTERESIS:
                    s = held_now[n][slot] != prev["held"][n][slot]
                    st["sticks"][n] += s
                    st["any"][n] += b or s
                    changed[slot, n] = b or s
                if changed[slot, 0]:
                    if st["_hold"]:
                        st["holds"].append(st["_hold"])
                        st["_hold"] = 0
                    st["_burst"] += 1
                else:
                    if st["_burst"]:
                        st["bursts"].append(st["_burst"])
                        st["_burst"] = 0
                    st["_hold"] += 1
            for left_out in [None] + list(range(SLOTS)):
                for n in HYSTERESIS:
                    hit = any(changed.get((slot, n), False) for slot in range(SLOTS) if slot != left_out)
                    key = (left_out, n)
                    self.trigger_ticks[key] = self.trigger_ticks.get(key, 0) + hit
                    if hit:
                        batches.setdefault(key, set()).add(frame // self.batch)
            prev = {"pads": pads, "held": held_now}
        for slot in range(SLOTS):
            self._close_runs(slot)
        for key, found in batches.items():
            self.trigger_batches[key] = self.trigger_batches.get(key, 0) + len(found)

    def report(self):
        seconds = self.ticks / TICKS_PER_SECOND
        out = {"steps": self.steps, "ticks": self.ticks, "minutes": round(seconds / 60.0, 2), "segments": self.segments,
               "truncated_bytes": self.truncated, "min_members": self.min_members, "batch": self.batch, "slots": {},
               "rollbacks_per_second": {}}

        def rate(k, n):
            return round(100.0 * k / n, 3) if n else None

        for slot, st in enumerate(self.slots):
            n = st["ticks"]
            if not n:
                continue
            out["slots"][slot] = {
                "ticks": n,
                "mispredicted_percent": {
                    "buttons": rate(st["buttons"], n), "left_stick": rate(st["left"], n), "right_stick": rate(st["right"], n),
                    "sticks": {"h%d" % h: rate(st["sticks"][h], n) for h in HYSTERESIS},
                    "pad": {"h%d" % h: rate(st["any"][h], n) for h in HYSTERESIS}},
                "holds": runs_summary(st["holds"]),
                "bursts": runs_summary(st["bursts"])}
        for (left_out, h), k in sorted(self.trigger_ticks.items(), key=lambda x: (x[0][0] is not None, x[0][0] or 0, x[0][1])):
            name = "all slots" if left_out is None else "without slot %d" % left_out
            entry = out["rollbacks_per_second"].setdefault(name, {})
            entry["h%d" % h] = {
                "ticks_per_second": round(k / seconds, 2) if seconds else None,
                "percent_of_ticks": rate(k, self.ticks),
                "rollbacks_per_second": round(self.trigger_batches.get((left_out, h), 0) / seconds, 2) if seconds else None}
        return out


def print_report(name, r, own_slot):
    print("== %s" % name)
    print("steps %d, counted ticks %d (%.2f min), segments %d, members >= %d%s" % (
        r["steps"], r["ticks"], r["minutes"], r["segments"], r["min_members"],
        ", %d bytes of a cut-off record ignored" % r["truncated_bytes"] if r["truncated_bytes"] else ""))
    if not r["ticks"]:
        print("no ticks with %d or more members" % r["min_members"])
        return
    for slot, s in r["slots"].items():
        m = s["mispredicted_percent"]
        mark = " (own)" if own_slot == int(slot) else ""
        print("slot %s%s: %d ticks" % (slot, mark, s["ticks"]))
        print("  mispredicted %%: buttons %s, left stick %s, right stick %s, pad %s" % (
            m["buttons"], m["left_stick"], m["right_stick"], m["pad"]["h0"]))
        print("  sticks with hysteresis 0/1/2/3 units: %s" % " / ".join(str(m["sticks"]["h%d" % h]) for h in HYSTERESIS))
        print("  pad with hysteresis 0/1/2/3 units: %s" % " / ".join(str(m["pad"]["h%d" % h]) for h in HYSTERESIS))
        for kind in ("holds", "bursts"):
            k = s[kind]
            if k["count"]:
                print("  %s: %d, mean %s, median %s, p10 %s, p90 %s, max %s; %s" % (
                    "unchanged runs" if kind == "holds" else "changing runs", k["count"], k["mean"], k["median"], k["p10"],
                    k["p90"], k["max"], ", ".join("%s:%d" % x for x in k["histogram"].items())))
    print("rollback triggers (ticks per second; rollbacks per second with batch %d), hysteresis 0/1/2/3:" % r["batch"])
    for name, e in r["rollbacks_per_second"].items():
        slot = None if name == "all slots" else int(name.rsplit(" ", 1)[1])
        if slot is not None and str(slot) not in r["slots"] and slot not in r["slots"]:
            continue
        mark = "  <- the own slot left out" if own_slot is not None and slot == own_slot else ""
        print("  %-15s %s%s" % (name, " / ".join("%s (%s)" % (e["h%d" % h]["ticks_per_second"], e["h%d" % h]["rollbacks_per_second"])
                                                for h in HYSTERESIS), mark))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("files", nargs="+")
    ap.add_argument("--own-slot", type=int, choices=range(SLOTS), help="the recording machine's slot (marked in the report)")
    ap.add_argument("--min-members", type=int, default=2, help="count ticks with at least this many connected slots (default 2)")
    ap.add_argument("--batch", type=int, default=1, help="sealed pads arrive this many ticks at a time (default 1)")
    ap.add_argument("--json", action="store_true", help="print the reports as JSON")
    a = ap.parse_args(argv)
    reports = {}
    total = Analysis(a.min_members, a.batch)
    for path in a.files:
        steps, truncated = read_log(path)
        one = Analysis(a.min_members, a.batch)
        one.add(steps, truncated)
        total.add(steps, truncated)
        reports[os.path.basename(path)] = one.report()
    if len(a.files) > 1:
        reports["all files"] = total.report()
    if a.json:
        print(json.dumps(reports, indent=1))
    else:
        for name, r in reports.items():
            print_report(name, json.loads(json.dumps(r)), a.own_slot)
    return 0


if __name__ == "__main__":
    sys.exit(main())
