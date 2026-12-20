#!/bin/bash
# The Appraisal Keeper reached and talked to with the pad (FUSION_LOOTBOX design 4.2), hidden and silent:
#   keeper_talk.sh BUILD OUTDIR
# BUILD: a build folder with dw4_game; DW4_DATA (required): the game data. The game starts in stagml12 (Main Lobby:
# Central Area) with a fresh card folder, plays input/keeper_talk.txt (walk up to n_digilfm#2, A) at low priority, no
# error boxes, muted, DW4_TRACE_TEXT on; the log's text lines are checked in order by their window fonts (the game's own
# words stay out of this file): the name over the talk, the talk, the question, the port's menu lines. Exit 0 when all
# are there, 3 when one is missing.
here=$(cd "$(dirname "$0")" && pwd)
[ -n "$DW4_DATA" ] || { echo "keeper_talk.sh: set DW4_DATA to the game data" >&2; exit 2; }
win() { if command -v cygpath > /dev/null; then cygpath -w "$1"; else echo "$1"; fi; }
build=$(cd "$1" && pwd) out=$(mkdir -p "$2" && cd "$2" && pwd)
exe=$build/dw4_game; [ -x "$exe.exe" ] && exe=$exe.exe
card=$out/cards_keeper
rm -rf "$card"; mkdir -p "$card/Card A" "$card/Card B"
( cd "$out" && env DW4_NO_ERROR_BOX=1 DW4_TRACE_TEXT=1 nice -n 19 "$exe" --data "$DW4_DATA" --stage stagml12 --loading fast \
  --smoke-test "${FRAMES:-1600}" --mute --card-dir "$(win "$card")" --input "$(win "$here/input/keeper_talk.txt")" \
  > "$out/keeper_talk.log" 2>&1 )
code=$?
rm -rf "$card"
echo "keeper_talk: game exit $code"
missing=0 at=0
while IFS= read -r want; do
  line=$(grep -an -F -- "$want" "$out/keeper_talk.log" | awk -F: -v at="$at" '$1 > at { print $1; exit }')
  if [ -z "$line" ]; then echo "  missing (after line $at): $want"; missing=1; else echo "  line $line: $want"; at=$line; fi
done <<'EOF2'
TALKFONT03/font00:
TALKFONT02/font00:
TALKFONT02/font01:
STWINFONT29/font001: Upgrade a Weapon.
STWINFONT29/font002: Buy a Loot Box.
EOF2
[ $missing -eq 0 ] && [ $code -eq 0 ] && { echo "keeper_talk: passed"; exit 0; }
echo "keeper_talk: FAILED"; exit 3
