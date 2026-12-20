#!/bin/bash
# Weapon fusion at the Appraisal Keeper in the game (FUSION_LOOTBOX design 3.4), hidden and silent:
#   weapon_fusion.sh BUILD OUTDIR
# BUILD: a build folder with dw4_game and dw4_weapon_fusion_tests; DW4_DATA (required): the game data. The test program's
# save section writes the run's save with the port's save writer (OUTDIR/fusion_run.gci); the game plays
# input/weapon_fusion.txt from a new game with player 1 from that save (DW4_CARD_RECORD), its own fresh card folder, at low
# priority, no error boxes, muted, DW4_TRACE_TEXT on, and takes pictures of every new page (OUTDIR/fusion/shot_FRAME.bmp:
# the menu, the list on both lines, the five with the warning and its choice, the five and its choice, done, the list
# after, the menu again, the weapon shop's menu afterwards; game pictures: keep them
# out of git). The log's menu texts are checked in order; exit 0 when all are there, 3 when one is missing.
here=$(cd "$(dirname "$0")" && pwd)
[ -n "$DW4_DATA" ] || { echo "weapon_fusion.sh: set DW4_DATA to the game data" >&2; exit 2; }
win() { if command -v cygpath > /dev/null; then cygpath -w "$1"; else echo "$1"; fi; }
build=$(cd "$1" && pwd) out=$(mkdir -p "$2" && cd "$2" && pwd)
exe=$build/dw4_game; [ -x "$exe.exe" ] && exe=$exe.exe
tests=$build/dw4_weapon_fusion_tests; [ -x "$tests.exe" ] && tests=$tests.exe
"$tests" "$DW4_DATA" save "$(win "$out/fusion_run.gci")" > "$out/fusion_save.log" 2>&1 || { cat "$out/fusion_save.log"; exit 1; }
card=$out/cards_fusion
rm -rf "$card" "$out/fusion"; mkdir -p "$card/Card A" "$card/Card B" "$out/fusion"
( cd "$out" && env DW4_NO_ERROR_BOX=1 DW4_TRACE_TEXT=1 DW4_CARD_RECORD="$(win "$out/fusion_run.gci"):0" nice -n 19 "$exe" \
  --data "$DW4_DATA" --smoke-test "${FRAMES:-6900}" --mute --card-dir "$(win "$card")" --input "$(win "$here/input/weapon_fusion.txt")" \
  --screenshot "$(win "$out/fusion/shot.bmp")" --screenshot-frames "${SHOTS:-4970,5140,5250,5390,5490,5790,5890,6030,6170,6290,6650}" \
  > "$out/weapon_fusion.log" 2>&1 )
code=$?
rm -rf "$card"
echo "weapon_fusion: game exit $code, $(ls "$out/fusion" | wc -l) pictures"
# The expected lines in order (the menu texts of DW4_TRACE_TEXT).
missing=0 at=0
while IFS= read -r want; do
  line=$(grep -an -F -- "$want" "$out/weapon_fusion.log" | awk -F: -v at="$at" '$1 > at { print $1; exit }')
  if [ -z "$line" ]; then echo "  missing (after line $at): $want"; missing=1; else echo "  line $line: $want"; at=$line; fi
done <<'EOF2'
player 1 loaded card record 0
Appraise an Item.
Upgrade a Weapon.
  x5
None of your Digimon can hold it yet.
No, go back.
+2 (the best of the five).
Yes, upgrade it.
 is yours.
Appraise an Item.
EOF2
[ $missing -eq 0 ] && [ $code -eq 0 ] && { echo "weapon_fusion: passed"; exit 0; }
echo "weapon_fusion: FAILED"; exit 3
