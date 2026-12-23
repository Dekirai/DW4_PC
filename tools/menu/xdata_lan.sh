#!/bin/bash
# The X-Data shop in a LAN game (0.3.0, tests/xdata_shop_tests.cpp has the rest), two hidden and silent games on this PC:
#   xdata_lan.sh BUILD OUTDIR
# BUILD: a build folder with dw4_game; DW4_DATA (required): the game data; PORT: the game's port on loopback (61146).
# A host and a guest start in the lobby's second part with 2,000 X-Data each (DW4_XDATA) and play input/xdata_lan_host.txt
# and input/xdata_lan_guest.txt: both talk to the Data Keeper at once, player 1's shop opens; he buys +10 Strength, then
# player 2 does. Exit 0 when both games end well, every window text (DW4_TRACE_TEXT, with its frame) and every
# fingerprint is the same on both, and the expected texts are there in order; 3 when not.
here=$(cd "$(dirname "$0")" && pwd)
[ -n "$DW4_DATA" ] || { echo "xdata_lan.sh: set DW4_DATA to the game data" >&2; exit 2; }
[ $# -eq 2 ] || { echo "xdata_lan.sh BUILD OUTDIR" >&2; exit 2; }
win() { if command -v cygpath > /dev/null; then cygpath -w "$1"; else echo "$1"; fi; }
build=$(cd "$1" && pwd) out=$(mkdir -p "$2" && cd "$2" && pwd)
exe=$build/dw4_game; [ -x "$exe.exe" ] && exe=$exe.exe
port=${PORT:-61146}
play() { # NAME ARGUMENTS: one game, its texts in NAME.log, its other lines in NAME.out
  local name=$1 card=$out/cards_lan_$1; shift
  rm -rf "$card"; mkdir -p "$card/Card A" "$card/Card B"
  ( cd "$out" && env DW4_NO_ERROR_BOX=1 DW4_TRACE_TEXT=1 DW4_TRACE_FINGERPRINT=60 DW4_PLAYERS=2 DW4_XDATA=2000 nice -n 19 "$exe" \
    --data "$DW4_DATA" --smoke-test "${FRAMES:-4600}" --mute --loading fast --card-dir "$(win "$card")" \
    --input "$(win "$here/input/xdata_lan_$name.txt")" "$@" > "$out/xdata_lan_$name.out" 2> "$out/xdata_lan_$name.log" )
  local code=$?
  rm -rf "$card"
  return $code
}
play host --host --players 2 --port "$port" --stage stagml12 &
host=$!
sleep 2
play guest --join "127.0.0.1:$port"; guest_code=$?
wait "$host"; host_code=$?
echo "xdata_lan: exit $host_code (host), $guest_code (guest)"
bad=0
fail() { echo "  $1"; bad=1; }
[ $host_code -eq 0 ] && [ $guest_code -eq 0 ] || { tail -n 3 "$out"/xdata_lan_*.out "$out"/xdata_lan_*.log; bad=1; }
grep -aq "started as player 1 of 2" "$out/xdata_lan_host.out" || fail "the host did not start as player 1 of 2"
grep -aq "started as player 2 of 2" "$out/xdata_lan_guest.out" || fail "the guest did not start as player 2 of 2"
grep -aiH "desync" "$out"/xdata_lan_*.out "$out"/xdata_lan_*.log && fail "the games are not the same"
# The same on both machines: every window text at its frame, every fingerprint.
same() { # WHAT PATTERN FILE AT LEAST
  grep -a -- "$2" "$out/xdata_lan_host.$3" | tr -d '\r' > "$out/xdata_lan_$1.host.txt"
  grep -a -- "$2" "$out/xdata_lan_guest.$3" | tr -d '\r' > "$out/xdata_lan_$1.guest.txt"
  local n; n=$(wc -l < "$out/xdata_lan_$1.host.txt")
  if cmp -s "$out/xdata_lan_$1.host.txt" "$out/xdata_lan_$1.guest.txt" && [ "$n" -ge "$4" ]; then echo "  $n $1 the same on both"
  else fail "$1 differ (or too few: $n): $(diff "$out/xdata_lan_$1.host.txt" "$out/xdata_lan_$1.guest.txt" | head -n 3)"; fi
}
same texts "\] text STWINFONT" log 100
same fingerprints "\] fingerprint " out 70
# The expected texts in order: a purchase of player 1, the same of player 2 (his own X-Data, his own boosts).
at=0
while IFS= read -r want; do
  line=$(grep -an -x -E -- "\[[0-9]+\] text $want" "$out/xdata_lan_texts.host.txt" | awk -F: -v at="$at" '$1 > at { print $1; exit }')
  if [ -z "$line" ]; then fail "missing (after line $at): $want"; else echo "  line $line: $want"; at=$line; fi
done <<'EOF2'
STWINFONT19/font000: 1
STWINFONT29/font100: Boosts: 0\. Price \+1 for every 5\.
STWINFONT29/font000: \+1 for 1 X-Data
STWINFONT29/font001: \+10 for 15 X-Data
STWINFONT29/font002: \+100 for 1,050 X-Data
STWINFONT41/font011: \+10
STWINFONT41/font012: 1985
STWINFONT06/font049: 1985
STWINFONT06/font049: 2000
STWINFONT19/font000: 1
STWINFONT29/font100: Boosts: 0\. Price \+1 for every 5\.
STWINFONT29/font001: \+10 for 15 X-Data
STWINFONT41/font011: \+10
STWINFONT41/font012: 1985
STWINFONT06/font049: 1985
EOF2
[ $bad -eq 0 ] && { echo "xdata_lan: passed"; exit 0; }
echo "xdata_lan: FAILED"; exit 3
