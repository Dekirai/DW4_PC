#!/bin/bash
# Loot boxes at the Appraisal Keeper in the game (FUSION_LOOTBOX design 4.2), hidden and silent:
#   loot_box.sh BUILD OUTDIR
# BUILD: a build folder with dw4_game and dw4_loot_box_tests; DW4_DATA (required): the game data. The test program's save
# section writes the run's save with the port's save writer (OUTDIR/box_run.gci: Agumon at level 87, 35 devices, 35,000
# bits, 9,500 X-Data, the box number at a lucky weapon); the game plays input/loot_box.txt from a new game with player 1
# from that save (DW4_CARD_RECORD), its own fresh card folder, at low priority, no error boxes, muted, DW4_TRACE_TEXT on,
# and takes pictures of every new page (OUTDIR/box/shot_FRAME.bmp: the first page, the four odds pages, the question with
# the X-Data warning, its choice, the result, Buy another one., the full folder's note, the first page after, the menu;
# game pictures: keep them out of git). The log's menu texts are checked in order; exit 0 when all are there, 3 when one
# is missing.
here=$(cd "$(dirname "$0")" && pwd)
[ -n "$DW4_DATA" ] || { echo "loot_box.sh: set DW4_DATA to the game data" >&2; exit 2; }
win() { if command -v cygpath > /dev/null; then cygpath -w "$1"; else echo "$1"; fi; }
build=$(cd "$1" && pwd) out=$(mkdir -p "$2" && cd "$2" && pwd)
exe=$build/dw4_game; [ -x "$exe.exe" ] && exe=$exe.exe
tests=$build/dw4_loot_box_tests; [ -x "$tests.exe" ] && tests=$tests.exe
"$tests" "$DW4_DATA" save "$(win "$out/box_run.gci")" > "$out/box_save.log" 2>&1 || { cat "$out/box_save.log"; exit 1; }
card=$out/cards_box
rm -rf "$card" "$out/box"; mkdir -p "$card/Card A" "$card/Card B" "$out/box"
( cd "$out" && env DW4_NO_ERROR_BOX=1 DW4_TRACE_TEXT=1 DW4_CARD_RECORD="$(win "$out/box_run.gci"):0" nice -n 19 "$exe" \
  --data "$DW4_DATA" --smoke-test "${FRAMES:-7300}" --mute --card-dir "$(win "$card")" --input "$(win "$here/input/loot_box.txt")" \
  --screenshot "$(win "$out/box/shot.bmp")" --screenshot-frames "${SHOTS:-5180,5370,5510,5650,5790,6090,6240,6450,6610,6810,6970,7110}" \
  > "$out/loot_box.log" 2>&1 )
code=$?
rm -rf "$card"
echo "loot_box: game exit $code, $(ls "$out/box" | wc -l) pictures"
# The expected lines in order (the menu texts of DW4_TRACE_TEXT).
missing=0 at=0
while IFS= read -r want; do
  line=$(grep -an -F -- "$want" "$out/loot_box.log" | awk -F: -v at="$at" '$1 > at { print $1; exit }')
  if [ -z "$line" ]; then echo "  missing (after line $at): $want"; missing=1; else echo "  line $line: $want"; at=$line; fi
done <<'EOF2'
player 1 loaded card record 0
Buy a Loot Box.
Show the odds.
What is in it
How good it is
Grades, level 87
Mod Chip, 4 kinds
Buy it.
Open Box No. 
X-Data over 9,999 is lost.
Yes, open it.
Grade
Buy another one.
Buy it.
Appraise an Item.
EOF2
[ $missing -eq 0 ] && [ $code -eq 0 ] && { echo "loot_box: passed"; exit 0; }
echo "loot_box: FAILED"; exit 3
