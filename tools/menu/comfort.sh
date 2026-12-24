#!/bin/bash
# The comfort update's pictures and the lobby fast travel in the game (docs/DEVELOPMENT.md, "The comfort update"), hidden
# and silent:
#   comfort.sh BUILD OUTDIR [field|lobby|sign|travel|press]
# BUILD: a build folder with dw4_game; DW4_DATA (required): the game data. field, lobby and sign play their pads twice, the
# comfort switches off and on, and compare the fingerprint lines of every 10th step: they must be the same (the pictures
# only look). sign: two players switch their weapons on a keeper's sign and beside it; on the sign the picture is the same
# with and without the weapon window, for it stays away there. travel plays with the switch twice (the same lines, and the three parts one after the other) and once
# without it (it stays in the Terminal Area). press: F1's row "Open fast travel" and a loaded state, its button counted
# in the pad log (scripts/c1_travel.txt). The story stands in its phase 4 (flag 4; 501 and 502: the lobby's first scenes
# are over). Every run has its own fresh card folder, low priority and no error boxes.
# OUTDIR gets the logs and pictures (game pictures: keep them out of git): NAME_off and NAME_on side by side; the frames
# are in SHOTS below. DW4_COMFORT_ENV="NAME=VALUE ..." goes to every run (DW4_WINDOW=1920x1080 DW4_WIDESCREEN=1,
# DW4_LANGUAGE=de, DW4_PLAYERS=4). Exit 0 when every check passed, else 3.
here=$(cd "$(dirname "$0")" && pwd)
[ -n "$DW4_DATA" ] || { echo "comfort.sh: set DW4_DATA to the game data" >&2; exit 2; }
[ $# -ge 2 ] || { echo "usage: comfort.sh BUILD OUTDIR [field|lobby|sign|travel|press]" >&2; exit 2; }
win() { if command -v cygpath > /dev/null; then cygpath -w "$1"; else echo "$1"; fi; }
build=$(cd "$1" && pwd) out=$(mkdir -p "$2" && cd "$2" && pwd) only=$3
exe=$build/dw4_game; [ -x "$exe.exe" ] && exe=$exe.exe
hud="DW4_CHARGE_BAR=1 DW4_WEAPON_WINDOW=1 DW4_STAT_ICONS=1 DW4_ITEM_NEEDS=1 DW4_TEAM_ARROWS=1"
failed=0
bad() { echo "  $1"; failed=1; }

# play NAME PADS STAGE FRAMES SHOTS [VARIABLES...]
play() {
  local name=$1 pads=$2 stage=$3 frames=$4 shots=$5; shift 5
  local card=$out/cards_$name
  rm -rf "$card" "$out/$name"; mkdir -p "$card/Card A" "$card/Card B" "$out/$name"
  ( cd "$out" && env DW4_NO_ERROR_BOX=1 DW4_TRACE_FINGERPRINT=10 DW4_TRACE_EVENTS=1 DW4_TRACE_TEXT=1 "$@" $DW4_COMFORT_ENV nice -n 19 "$exe" \
    --data "$DW4_DATA" --stage "$stage" --flag 4=1 --flag 501=1 --flag 502=1 --loading fast --smoke-test "$frames" --mute --card-dir "$(win "$card")" \
    --input "$(win "$here/input/$pads.txt")" --screenshot "$(win "$out/$name/shot.bmp")" --screenshot-frames "$shots" \
    > "$out/$name.log" 2>&1 )
  local code=$?
  rm -rf "$card"
  grep -a "\] fingerprint " "$out/$name.log" | tr -d '\r' > "$out/$name.prints"
  echo "$name: game exit $code, $(wc -l < "$out/$name.prints") fingerprints, $(ls "$out/$name" | wc -l) pictures"
  [ $code -eq 0 ] || bad "$name: the game ended with $code"
  [ -s "$out/$name.prints" ] || bad "$name: no fingerprint lines"
}
same() {
  if cmp -s "$out/$1.prints" "$out/$2.prints"; then echo "  $1 and $2: every fingerprint the same"
  else bad "$1 and $2 differ, first at: $(diff "$out/$1.prints" "$out/$2.prints" | sed -n 2p)"; fi
}

if [ -z "$only" ] || [ "$only" = field ]; then
  shots=980,1060,1225,1300,1375,1470,1700,1880,1930,2200,2330,2900
  play field_off comfort_field dng101b1 3200 $shots DW4_PLAYERS=2
  play field_on comfort_field dng101b1 3200 $shots DW4_PLAYERS=2 $hud
  same field_off field_on
  told=$(grep -a -c "event weapon_switched slot=0" "$out/field_on.log")
  [ "$told" -eq 6 ] || bad "field_on: $told switches of player 1 instead of 6"
  grep -a -q "event weapon_switched slot=1 value=-1" "$out/field_on.log" || bad "field_on: no switch of player 2"
fi
if [ -z "$only" ] || [ "$only" = lobby ]; then
  shots=1060,1260,1360,1560,1660,2460,2700,2800,2920,3880,4000,4120
  play lobby_off comfort_lobby stagml13 4700 $shots
  play lobby_on comfort_lobby stagml13 4700 $shots $hud
  same lobby_off lobby_on
fi
if [ -z "$only" ] || [ "$only" = sign ]; then
  shots=1390,1430,1530,1690,1780,1930,2030
  play sign_off comfort_sign stagml13 2100 $shots DW4_PLAYERS=2 DW4_LOBBY_TRAVEL=1
  play sign_on comfort_sign stagml13 2100 $shots DW4_PLAYERS=2 DW4_LOBBY_TRAVEL=1 $hud
  same sign_off sign_on
  told=$(grep -a -c "event weapon_switched" "$out/sign_on.log")
  [ "$told" -eq 4 ] || bad "sign_on: $told switches instead of 4"
  for shot in 1430 1530; do
    cmp -s "$out/sign_off/shot_$shot.bmp" "$out/sign_on/shot_$shot.bmp" || bad "sign_on: something stands over the sign in frame $shot"
  done
  for shot in 1930 2030; do
    cmp -s "$out/sign_off/shot_$shot.bmp" "$out/sign_on/shot_$shot.bmp" && bad "sign_on: no weapon window beside the sign in frame $shot"
  done
fi
if [ -z "$only" ] || [ "$only" = travel ]; then
  shots=1000,1100,2000,2200,2700,3000,3800,4000
  play travel_on comfort_travel stagml11 4300 $shots DW4_LOBBY_TRAVEL=1
  play travel_again comfort_travel stagml11 4300 $shots DW4_LOBBY_TRAVEL=1
  play travel_off comfort_travel stagml11 4300 $shots
  same travel_on travel_again
  at=0
  for want in "Fast Travel" "Terminal Area" "Central Area" "Shop Area"; do
    line=$(grep -an -F -- "$want" "$out/travel_on.log" | awk -F: -v at="$at" '$1 > at { print $1; exit }')
    if [ -z "$line" ]; then bad "travel_on: missing (after line $at): $want"; else echo "  line $line: $want"; at=$line; fi
  done
  grep -a -q -F "Fast Travel" "$out/travel_off.log" && bad "travel_off: a window opened without the switch"
fi
if [ -z "$only" ] || [ "$only" = press ]; then
  card=$out/cards_press
  rm -rf "$card" "$out/press"; mkdir -p "$card/Card A" "$card/Card B" "$out/press"
  ( cd "$out" && env DW4_NO_ERROR_BOX=1 DW4_MENU_STYLE=console DW4_LOBBY_TRAVEL=1 DW4_TRACE_TEXT=1 DW4_PAD_LOG="$(win "$out/press.pads")" \
    $DW4_COMFORT_ENV nice -n 19 "$exe" --data "$DW4_DATA" --stage stagml11 --flag 4=1 --flag 501=1 --flag 502=1 --loading fast --smoke-test 30000 \
    --mute --card-dir "$(win "$card")" --menu-script "$(win "$here/scripts/c1_travel.txt")" --screenshot "$(win "$out/press/shot.bmp")" \
    > "$out/press.log" 2>&1 )
  code=$?
  rm -rf "$card"
  # (88 bytes a step: the frame, then player 1's connected, four sticks and the buttons; D-pad Down is 0x40.)
  held=$(od -An -v -tx1 -w88 "$out/press.pads" | awk '$22 == "40" { n++ } END { print n + 0 }')
  echo "press: game exit $code, the button in $held steps"
  [ $code -eq 0 ] || { bad "press: the game ended with $code"; grep -a "FAILED" "$out/press.log" | head -5; }
  [ "$held" -eq 6 ] || bad "press: $held steps with the button instead of 6 (three each time)"
  grep -a -q -F "Fast Travel" "$out/press.log" || bad "press: no window"
fi
[ $failed -eq 0 ] && { echo "comfort: passed"; exit 0; }
echo "comfort: FAILED"; exit 3
