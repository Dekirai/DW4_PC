#!/bin/bash
# The start weapons' Break and Sell in the game (docs/ROUND_WEAPON_NOTES.md), hidden and silent:
#   weapon_discard.sh BUILD OUTDIR
# BUILD: a build folder with dw4_game and dw4_weapon_discard_tests; DW4_DATA (required): the game data. The test program's
# save section writes the run's save with the port's save writer (OUTDIR/weapon_run.gci: Agumon, the start weapons T1 in
# socket 1, T2 and T3 unequipped, a weapon X, 1000 bits); the game plays input/weapon_discard.txt from a new game with
# player 1 from that save (DW4_CARD_RECORD), its own fresh card folder, at low priority, no error boxes, DW4_TRACE_TEXT on.
# The log's menu texts are checked in order; exit 0 when all are there, 3 when one is missing.
here=$(cd "$(dirname "$0")" && pwd)
[ -n "$DW4_DATA" ] || { echo "weapon_discard.sh: set DW4_DATA to the game data" >&2; exit 2; }
win() { if command -v cygpath > /dev/null; then cygpath -w "$1"; else echo "$1"; fi; }
build=$(cd "$1" && pwd) out=$(mkdir -p "$2" && cd "$2" && pwd)
exe=$build/dw4_game; [ -x "$exe.exe" ] && exe=$exe.exe
tests=$build/dw4_weapon_discard_tests; [ -x "$tests.exe" ] && tests=$tests.exe
"$tests" "$DW4_DATA" save "$(win "$out/weapon_run.gci")" > "$out/weapon_save.log" 2>&1 || { cat "$out/weapon_save.log"; exit 1; }
card=$out/cards_weapon
rm -rf "$card"; mkdir -p "$card/Card A" "$card/Card B"
( cd "$out" && env DW4_NO_ERROR_BOX=1 DW4_TRACE_TEXT=1 DW4_CARD_RECORD="$(win "$out/weapon_run.gci"):0" nice -n 19 "$exe" \
  --data "$DW4_DATA" --smoke-test "${FRAMES:-8400}" --mute --card-dir "$(win "$card")" --input "$(win "$here/input/weapon_discard.txt")" \
  > "$out/weapon_discard.log" 2>&1 )
code=$?
rm -rf "$card"
echo "weapon_discard: game exit $code"
# The expected lines in order (the menu texts of DW4_TRACE_TEXT).
missing=0 at=0
while IFS= read -r want; do
  line=$(grep -an -F -- "$want" "$out/weapon_discard.log" | awk -F: -v at="$at" '$1 > at { print $1; exit }')
  if [ -z "$line" ]; then echo "  missing (after line $at): $want"; missing=1; else echo "  line $line: $want"; at=$line; fi
done <<'EOF'
player 1 loaded card record 0
Equipped Item cannot be damaged.
Break Item?
Yes break this Item.
Do you want to sell this Item?
Sell this Item.
EOF
if grep -aq "This Item cannot be damaged" "$out/weapon_discard.log"; then
  echo "  unexpected: This Item cannot be damaged."; missing=1
fi
# After the sale the lists (the sell list's refresh, the Device Folder) show neither T2 nor T3 (Agumon's start weapons
# 275 and 274: INI_WEAPON2 / 3).
sold=$(grep -an -F "Sell this Item." "$out/weapon_discard.log" | tail -1 | cut -d: -f1)
if [ -n "$sold" ]; then
  if tail -n +$((sold + 1)) "$out/weapon_discard.log" | grep -aqE "text STWINFONT14/font[0-9]+: .*(Shot Pistol|Crush Arm)"; then
    echo "  unexpected: a sold or broken start weapon listed after the sale"; missing=1
  else
    echo "  after the sale: $(tail -n +$((sold + 1)) "$out/weapon_discard.log" | grep -aE "text STWINFONT14/font00[01]: [^ ]" | tail -2 | sed 's/^\[[0-9]*\] //' | tr '\n' ' ')"
  fi
fi
[ $missing -eq 0 ] && [ $code -eq 0 ] && { echo "weapon_discard: passed"; exit 0; }
echo "weapon_discard: FAILED"; exit 3
