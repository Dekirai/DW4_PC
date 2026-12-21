"""Golden vectors of the character tables (0.2.6 database lane, DB-A2): data/online/record_golden.json.

A third, independent implementation of the mapping between the rows of the character tables (migration
character_tables: online_slots, online_forms, online_devices, online_disks, online_cards and the account's story
rows) and the game's 3316-byte character record (layout gdje-v4.1, docs/SAVES.md "Character record"). The C# one is
server/DW4Online/src/DW4Online.Domain/Save/CharacterRows.cs (CharacterRowMapper with RecordCodec), the C++ side is
the client's save code (src/save_data.cpp save::encode / decode, ItemDevice::pack / unpack, kPartnerRows). Both test
suites (server/DW4Online/tests/DW4Online.Tests/RecordGoldenTests.cs, tests/record_golden_tests.cpp) read the file:
the rows of a vector must give its record byte for byte, and the record its rows.

  vectors  synthetic characters, together every field of the record (the design's table 5.1): "rows" as the tables
           hold them, "record" the non-zero runs of the 3316 bytes ([offset, hex]; every other byte is 0), "sha256"
           of the whole record. "rows_back" (only where it differs) are the rows the record gives back: the order
           numbers (sort) of devices and disks become their places 1..n.
  edges    one value of a vector changed in the record ([offset, i32 or byte]): "exact" when the tables hold it, else
           the codes the server lists ("clamped:<code>" / "refused:<code>"); the ranges of table 5.1.

Usage: python record_golden.py [--check]   (paths relative to the repository)
"""
from __future__ import annotations

import copy
import hashlib
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "data" / "online" / "record_golden.json"

SIZE = 3316
MODELS = ["p_agumon", "p_vmon", "p_girumon", "p_dorumon", "p_weregaru", "p_hekabut", "p_wargrey", "p_angelr",
          "p_beelzeb", "p_alpha", "p_bwargrey", "p_impdrafm", "p_impdrapm", "p_metalgaru", "p_dukecrim", "p_susanoo"]
KINDS = ["weapon", "armor1", "armor2", "abChip"]
MAX_RECORD = {"weapon": 276, "armor1": 31, "armor2": 44, "abChip": 185}
# The equipment lists: (equip, record offset, places).
EQUIP = [("weapon", 732, 3), ("weapon_chip", 744, 5), ("core", 764, 1), ("core_chip", 768, 5), ("board", 788, 1)]
DEVICES_AT, DISKS_AT, CARDS_AT, BANK_AT, BANK_BITS_AT = 100, 244, 292, 344, 728
FLAGS_AT, KEYS_AT, COUNTERS_AT = 792, 1816, 1828
REACHED_AT, LEVEL_AT, EXP_AT, SKILL_AT, BOOST_AT = 1892, 1908, 1972, 2036, 2612


def put32(b: bytearray, at: int, v: int) -> None:
    struct.pack_into(">i", b, at, v)


def get32(b: bytes, at: int) -> int:
    return struct.unpack_from(">i", b, at)[0]


def word(d: dict) -> int:
    w = d["record_no"] | (0x400 if d.get("equip") else 0) | KINDS.index(d["kind"]) << 12 | d["mods"] << 16 | d["plus"] << 20
    if d.get("favorite"):
        w |= 0x800
    return w - (1 << 32) if w >= 1 << 31 else w


def ordered(items: list[dict]) -> list[dict]:
    return [d for _, d in sorted(enumerate(items), key=lambda x: (x[1]["sort"], x[0]))]


def compose(rows: dict) -> bytes:
    """The record of the rows."""
    b = bytearray(SIZE)
    s = rows["slot"]
    forms = {f["form"]: f for f in rows["forms"]}
    b[0] = 1
    b[1:4] = s["lootboxes_opened"].to_bytes(3, "big")
    struct.pack_into(">I", b, 4, s["unique_id"])
    model = MODELS[s["current_form"]].encode("latin-1")
    b[8:8 + len(model)] = model
    struct.pack_into(">H", b, 40, 0xFFFF)
    units = s["player_name"].encode("utf-16-be")
    assert 2 <= len(units) <= 16
    b[42:42 + len(units)] = units
    put32(b, 72, forms[s["current_form"]]["level"])
    for at, key in [(76, "hp"), (80, "max_hp_saved"), (84, "mp"), (88, "max_mp_saved"), (92, "xdata"), (96, "bits"),
                    (BANK_BITS_AT, "bank_bits")]:
        put32(b, at, s[key])
    folder = ordered([d for d in rows["devices"] if d["folder"] == "folder"])
    bank = ordered([d for d in rows["devices"] if d["folder"] == "bank"])
    assert len(folder) <= 36 and len(bank) <= 96
    for i in range(36):
        put32(b, DEVICES_AT + 4 * i, word(folder[i]) if i < len(folder) else -1)
    for i in range(96):
        put32(b, BANK_AT + 4 * i, word(bank[i]) if i < len(bank) else -1)
    for equip, at, places in EQUIP:
        for k in range(places):
            index = [i for i, d in enumerate(folder) if d.get("equip") == equip and d.get("equip_pos") == k + 1]
            put32(b, at + 4 * k, index[0] if index else -1)
    disks = ordered(rows["disks"])
    assert len(disks) <= 12
    for i in range(12):
        put32(b, DISKS_AT + 4 * i, disks[i]["record_no"] | 4 << 12 | disks[i]["count"] << 16 if i < len(disks) else -1)
    for card in rows["cards"]:
        b[CARDS_AT + card] = 1
    story = rows["story"]
    for no, value in story["flags"]:
        b[FLAGS_AT + no] = value
    for no, value in story["keys"]:
        b[KEYS_AT + no] = value
    for no, value in story["counters"]:
        put32(b, COUNTERS_AT + 4 * no, value)
    for f in range(16):
        form = forms[f]
        b[REACHED_AT + f] = form["reached"]
        put32(b, LEVEL_AT + 4 * f, form["level"])
        put32(b, EXP_AT + 4 * f, form["exp"])
        for k in range(9):
            put32(b, SKILL_AT + 36 * f + 4 * k, form["skills"][k])
        for k in range(11):
            put32(b, BOOST_AT + 44 * f + 4 * k, form["boosts"][k])
    return bytes(b)


def decompose(b: bytes) -> dict:
    """The rows of a record the tables hold as it is (no clamps), in the canonical order."""
    current = MODELS.index(b[8:40].rstrip(b"\0").decode("latin-1"))
    name = b[42:58].decode("utf-16-be").split("\0")[0]
    slot = {"player_name": name, "current_form": current, "hp": get32(b, 76), "mp": get32(b, 84), "xdata": get32(b, 92),
            "bits": get32(b, 96), "bank_bits": get32(b, BANK_BITS_AT), "lootboxes_opened": int.from_bytes(b[1:4], "big"),
            "max_hp_saved": get32(b, 80), "max_mp_saved": get32(b, 88), "unique_id": struct.unpack_from(">I", b, 4)[0]}
    forms = [{"form": f, "reached": b[REACHED_AT + f], "level": get32(b, LEVEL_AT + 4 * f), "exp": get32(b, EXP_AT + 4 * f),
              "skills": [get32(b, SKILL_AT + 36 * f + 4 * k) for k in range(9)],
              "boosts": [get32(b, BOOST_AT + 44 * f + 4 * k) for k in range(11)]} for f in range(16)]
    equipped = {}
    for equip, at, places in EQUIP:
        for k in range(places):
            index = get32(b, at + 4 * k)
            if index != -1:
                equipped[index] = (equip, k + 1)
    devices = []
    for folder, at, count in [("folder", DEVICES_AT, 36), ("bank", BANK_AT, 96)]:
        for i in range(count):
            w = get32(b, at + 4 * i) & 0xFFFFFFFF
            if w == 0xFFFFFFFF:
                break
            assert (w >> 12) & 0xF < 4
            d = {"folder": folder, "sort": i + 1, "kind": KINDS[(w >> 12) & 0xF], "record_no": w & 0x3FF,
                 "mods": (w >> 16) & 0xF, "plus": (w >> 20) & 0x7FF}
            if w & 0x800:
                d["favorite"] = True
            place = equipped.get(i) if folder == "folder" else None
            assert bool(w & 0x400) == (place is not None)
            if place:
                d["equip"], d["equip_pos"] = place
            devices.append(d)
    disks = []
    for i in range(12):
        w = get32(b, DISKS_AT + 4 * i)
        disks.append({"sort": i + 1, "record_no": w & 0x3FF, "count": (w >> 16) & 0xF})
    cards = [n for n in range(50) if b[CARDS_AT + n]]
    story = {"flags": [[n, b[FLAGS_AT + n]] for n in range(1024) if b[FLAGS_AT + n]],
             "keys": [[n, b[KEYS_AT + n]] for n in range(12) if b[KEYS_AT + n]],
             "counters": [[n, get32(b, COUNTERS_AT + 4 * n)] for n in range(16) if get32(b, COUNTERS_AT + 4 * n)]}
    return {"slot": slot, "forms": forms, "devices": devices, "disks": disks, "cards": cards, "story": story}


def runs(b: bytes) -> list:
    out, i = [], 0
    while i < len(b):
        if b[i] == 0:
            i += 1
            continue
        j = i
        while j < len(b) and (b[j] != 0 or (j + 3 < len(b) and any(b[j:j + 4]))):
            j += 1
        out.append([i, b[i:j].hex().upper()])
        i = j
    return out


def form(f: int, reached: int = 0, level: int = 1, exp: int = 0, skills=None, boosts=None) -> dict:
    return {"form": f, "reached": reached, "level": level, "exp": exp, "skills": skills or [1] * 9, "boosts": boosts or [0] * 11}


def device(folder: str, sort: int, kind: str, record_no: int, mods: int = 0, plus: int = 0, equip=None, pos=None) -> dict:
    d = {"folder": folder, "sort": sort, "kind": kind, "record_no": record_no, "mods": mods, "plus": plus}
    if equip:
        d["equip"], d["equip_pos"] = equip, pos
    return d


def full_width(ascii_name: str) -> str:
    return "".join(chr(0x3000) if c == " " else chr(ord(c) - 0x21 + 0xFF01) for c in ascii_name)


def fresh(name: str, current: int, unique: int) -> dict:
    """A character as a new game writes it: its rookie reached at level 1, every disk slot holding its disk, none held."""
    return {
        "slot": {"player_name": full_width(name), "current_form": current, "hp": 520, "mp": 180, "xdata": 0, "bits": 0,
                 "bank_bits": 0, "lootboxes_opened": 0, "max_hp_saved": 520, "max_mp_saved": 180, "unique_id": unique},
        "forms": [form(f, 1 if f == current else 0) for f in range(16)],
        "devices": [],
        "disks": [{"sort": i + 1, "record_no": i, "count": 0} for i in range(12)],
        "cards": [],
        "story": {"flags": [], "keys": [], "counters": []},
    }


def vectors() -> list[dict]:
    out = []

    v = fresh("Rumi", 0, 0x00012345)
    out.append({"name": "a new Agumon", "rows": v})

    # Every equipment place, the highest record of each kind, Mods 5, +2047, bank devices.
    v = fresh("Tamer", 3, 0x0C0D42D7)
    v["slot"].update(hp=13532, mp=12270, max_hp_saved=13532, max_mp_saved=12270, xdata=530, bits=2059734, bank_bits=7)
    v["forms"][3] = form(3, 1, 88, 1745778, [251, 230, 260, 1815, 99, 120, 140, 160, 180], [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11])
    v["forms"][0] = form(0, 1, 12, 41000)
    v["devices"] = [
        device("folder", 1, "weapon", 269, 0, 0, "weapon", 1),
        device("folder", 2, "weapon", 276, 5, 2047, "weapon", 2),
        device("folder", 3, "weapon", 0, 3, 1, "weapon", 3),
        device("folder", 4, "armor1", 31, 1, 20, "core", 1),
        device("folder", 5, "armor2", 44, 2, 7, "board", 1),
    ] + [device("folder", 6 + k, "abChip", 185 - k, 0, 0, "weapon_chip", k + 1) for k in range(5)] \
      + [device("folder", 11 + k, "abChip", k, 0, 0, "core_chip", k + 1) for k in range(5)] + [
        device("folder", 16, "abChip", 100, 4, 999),
        device("bank", 1, "armor2", 3, 2, 7),
        device("bank", 2, "weapon", 276),
        device("bank", 3, "armor1", 0, 5, 2047),
    ]
    v["disks"] = [{"sort": i + 1, "record_no": 11 - i, "count": i % 10} for i in range(12)]
    v["cards"] = [0, 5, 49]
    out.append({"name": "every equipment place", "rows": v})

    # The highest values the tables take (table 5.1), full folders, every card, every form reached.
    v = fresh("ABCDEFGH", 15, 0xFFFFFFFF)
    v["slot"].update(hp=99999, mp=99999, max_hp_saved=999999, max_mp_saved=999999, xdata=9999, bits=9999999,
                     bank_bits=9999999, lootboxes_opened=16777215)
    v["forms"] = [form(f, 1, 999, 2147483647, [2147483647, 0, 1, 2, 3, 30000, 9999, 8, 9], [99999] * 11) for f in range(16)]
    v["devices"] = [device("folder", i + 1, KINDS[i % 4], i % 30, i % 6, (i * 61) % 2048) for i in range(36)] + \
                   [device("bank", i + 1, KINDS[i % 4], (i * 7) % 31, (i + 1) % 6, 2047 - i) for i in range(96)]
    v["disks"] = [{"sort": i + 1, "record_no": i, "count": 9} for i in range(12)]
    v["cards"] = list(range(50))
    out.append({"name": "the highest values", "rows": v})

    # The story rows: flags 0-255, the key items, counters with signs.
    v = fresh("Mo", 1, 7)
    v["story"] = {"flags": [[0, 1], [1, 255], [406, 1], [407, 2], [408, 3], [503, 1], [1023, 128]],
                  "keys": [[0, 1], [11, 255]],
                  "counters": [[0, 1], [7, -5], [14, -2147483648], [15, 2147483647]]}
    out.append({"name": "story flags keys and counters", "rows": v})

    # The full-width name with a space and a digit; HP 0 (the game refills it at load), every value at its lowest.
    v = fresh("Ab 1", 2, 1)
    v["slot"].update(hp=0, mp=0, max_hp_saved=0, max_mp_saved=0)
    v["forms"][2] = form(2, 1, 1, 0, [0] * 9, [0] * 11)
    out.append({"name": "the lowest values", "rows": v})

    # Order numbers that are not the places: the record follows sort (then the rows' order); back come places 1..n.
    v = fresh("Sort", 0, 99)
    v["devices"] = [device("folder", 30, "abChip", 7, 0, 0, "core_chip", 1), device("folder", 5, "armor1", 2, 1, 0, "core", 1),
                    device("folder", 5, "weapon", 9, 0, 0, "weapon", 1), device("bank", 90, "weapon", 1), device("bank", -3, "weapon", 2)]
    v["disks"] = [{"sort": 12 - i, "record_no": i, "count": 1} for i in range(12)]
    out.append({"name": "order numbers that are not the places", "rows": v})
    return out


EDGES = [
    # (vector, what, offset, size, value, expect)
    ("a new Agumon", "BITS 9,999,999", 96, 4, 9999999, "exact"),
    ("a new Agumon", "BITS 10,000,000", 96, 4, 10000000, "clamped:bits_range"),
    ("a new Agumon", "BITS -1", 96, 4, -1, "clamped:bits_range"),
    ("a new Agumon", "BITS Bank 10,000,000", 728, 4, 10000000, "clamped:bank_bits_range"),
    ("a new Agumon", "HP 100,000", 76, 4, 100000, "clamped:hp_range"),
    ("a new Agumon", "MP -1", 84, 4, -1, "clamped:mp_range"),
    ("a new Agumon", "Max HP 1,000,000", 80, 4, 1000000, "clamped:max_hp_range"),
    ("a new Agumon", "the ¶ Data 10,020 (a pickup above the menu's cap)", 92, 4, 10020, "exact"),
    ("a new Agumon", "the ¶ Data -1", 92, 4, -1, "clamped:xdata_range"),
    ("a new Agumon", "form 5 level 0", 1908 + 20, 4, 0, "clamped:form_level"),
    ("a new Agumon", "form 5 level 1,000", 1908 + 20, 4, 1000, "clamped:form_level"),
    ("a new Agumon", "form 5 EXP -1", 1972 + 20, 4, -1, "clamped:form_exp"),
    ("a new Agumon", "form 5 skill -1", 2036 + 180, 4, -1, "clamped:form_skill"),
    ("a new Agumon", "form 5 boost 100,000", 2612 + 220, 4, 100000, "clamped:form_boost"),
    ("a new Agumon", "form 5 reached 2", 1892 + 5, 1, 2, "clamped:form_reached"),
    ("a new Agumon", "card 3 byte 2", 292 + 3, 1, 2, "clamped:card_value"),
    ("a new Agumon", "disk slot 4 empty", 244 + 16, 4, -1, "clamped:disk_empty"),
    ("a new Agumon", "disk slot 4 holds 10", 244 + 16, 4, 4 | 4 << 12 | 10 << 16, "clamped:disk_count"),
    ("a new Agumon", "Device Folder place 0 Mods 6", 100, 4, 6 << 16 | 3 << 12 | 1, "clamped:device_mods"),
    ("a new Agumon", "Device Folder place 0 favorite", 100, 4, 0x800 | 1, "exact"),
    ("a new Agumon", "Device Folder place 0 armor1 #31", 100, 4, 1 << 12 | 31, "exact"),
    ("a new Agumon", "Device Folder place 0 armor1 #32", 100, 4, 1 << 12 | 32, "refused:device_record"),
    ("a new Agumon", "Device Folder place 0 kind 4", 100, 4, 4 << 12, "refused:device_kind"),
    ("a new Agumon", "Device Folder place 0 says equipped", 100, 4, 0x400 | 5, "refused:device_equip_bit"),
    ("a new Agumon", "Device Folder place 1 after an empty place", 104, 4, 5, "refused:device_gap"),
    ("a new Agumon", "disk slot 0 holds disk 12", 244, 4, 12 | 4 << 12, "refused:disk_record"),
    ("a new Agumon", "disk slot 0 holds disk 1 twice", 244, 4, 1 | 4 << 12, "refused:disk_twice"),
    ("a new Agumon", "LEVEL not the current form's", 72, 4, 2, "refused:level_mismatch"),
    ("a new Agumon", "ISUSE 2", 0, 1, 2, "refused:record_unused"),
    ("a new Agumon", "the name marker 0", 40, 2, 0, "refused:name_marker"),
    ("a new Agumon", "padding byte 58", 58, 1, 1, "refused:padding"),
    ("a new Agumon", "padding byte 342", 342, 1, 1, "refused:padding"),
    ("a new Agumon", "the main slot names an empty place", 764, 4, 3, "refused:equip_index"),
]


def build() -> dict:
    vs = []
    for v in vectors():
        record = compose(v["rows"])
        back = decompose(record)
        assert compose(back) == record, v["name"]
        entry = {"name": v["name"], "rows": v["rows"]}
        if back != v["rows"]:
            entry["rows_back"] = back
        entry["record"] = runs(record)
        entry["sha256"] = hashlib.sha256(record).hexdigest().upper()
        vs.append(entry)
    names = {v["name"] for v in vs}
    edges = []
    for name, what, offset, size, value, expect in EDGES:
        assert name in names
        edges.append({"vector": name, "what": what, "offset": offset, "size": size, "value": value, "expect": expect})
    return {"format": "dw4-record-golden/1", "layout": "gdje-v4.1",
            "generated": "tools/online/record_golden.py (an independent mapping of the character tables)",
            "vectors": vs, "edges": edges}


def to_text(data: dict) -> str:
    def dump(x) -> str:
        return json.dumps(x, ensure_ascii=False, separators=(", ", ": "))
    lines = ["{"]
    for key in ["format", "layout", "generated"]:
        lines.append(f'  "{key}": {dump(data[key])},')
    lines.append('  "vectors": [')
    for i, v in enumerate(data["vectors"]):
        lines.append("    {")
        keys = list(v)
        for n, key in enumerate(keys):
            end = "," if n + 1 < len(keys) else ""
            if key in ("rows", "rows_back"):
                rows = v[key]
                lines.append(f'      "{key}": {{')
                parts = list(rows)
                for m, part in enumerate(parts):
                    tail = "," if m + 1 < len(parts) else ""
                    if part in ("forms", "devices") and rows[part]:
                        lines.append(f'        "{part}": [')
                        for k, item in enumerate(rows[part]):
                            lines.append("          " + dump(item) + ("," if k + 1 < len(rows[part]) else ""))
                        lines.append("        ]" + tail)
                    else:
                        lines.append(f'        "{part}": {dump(rows[part])}{tail}')
                lines.append("      }" + end)
            elif key == "record":
                lines.append('      "record": [')
                for k, run in enumerate(v[key]):
                    lines.append("        " + dump(run) + ("," if k + 1 < len(v[key]) else ""))
                lines.append("      ]" + end)
            else:
                lines.append(f'      "{key}": {dump(v[key])}{end}')
        lines.append("    }" + ("," if i + 1 < len(data["vectors"]) else ""))
    lines.append("  ],")
    lines.append('  "edges": [')
    for i, e in enumerate(data["edges"]):
        lines.append("    " + dump(e) + ("," if i + 1 < len(data["edges"]) else ""))
    lines.append("  ]")
    lines.append("}")
    return "\n".join(lines) + "\n"


def main() -> int:
    text = to_text(build())
    if "--check" in sys.argv:
        same = OUT.exists() and OUT.read_text(encoding="utf-8") == text
        print(f"{OUT}: {'equal' if same else 'DIFFERS'}")
        return 0 if same else 1
    OUT.write_text(text, encoding="utf-8", newline="\n")
    print(f"wrote {OUT}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
