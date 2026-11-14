#!/bin/bash
# det_android.sh EXE NAME: work/dref/checks/det.sh on an Android device (docs/ANDROID.md, "The det runs on Android").
#
# EXE is a dw4_det executable (cmake/android.cmake, -DDW4_ANDROID_DET=ON) of the device's ABI; libSDL3.so is taken from
# the same build ($(dirname EXE)/_deps/sdl3-build/libSDL3.so, or SDL_LIB). Two runs of work/dref/scripts/
# newgame_dng101b1.txt (6000 frames) side by side with DW4_TRACE_FINGERPRINT=300 and DW4_AUDIO_DUMP, by adb shell
# (no app, no window: it runs while the device is locked); the logs and the WAVs are pulled and reduced by the same
# pipeline as det.sh (grep fingerprint | md5sum | cut -c1-8).
#
#   SERIAL   adb serial (default emulator-5580)
#   ADB      adb (default: adb on the PATH, else platform-tools of $ANDROID_SDK_ROOT, $ANDROID_HOME or the SDK's
#            default folder %LOCALAPPDATA%\Android\Sdk)
#   DATA     the disc image on the device (default: the app's own copy, read only:
#            /storage/emulated/0/Android/data/org.dw4pc.game/files/data/dw4.iso)
#   SCRIPT   the input script (default newgame_dng101b1.txt in work/dref/scripts: next to this copy in
#            work/dref/checks, else of this checkout, else of the repository's main worktree)
#   FRAMES   (default 6000)
#   OUT      local result folder (default: det/det_android_NAME next to the script in work/dref/checks,
#            else build/phc/det/det_android_NAME of the current folder)
#   KEEP=1   leave the device folder (default: the run's own folder is removed; the executables stay in
#            /data/local/tmp/dw4c for the next run, remove it with "adb shell rm -rf /data/local/tmp/dw4c")
# Everything on the device goes to /data/local/tmp/dw4c.
export PATH=/usr/bin:/mingw64/bin:/c/Windows/System32:/c/Windows:$PATH
export MSYS_NO_PATHCONV=1
exe=$1 name=$2
[ -f "$exe" ] && [ -n "$name" ] || { echo "usage: det_android.sh EXE NAME"; exit 2; }
SERIAL=${SERIAL:-emulator-5580}
here=$(cd "$(dirname "$0")" && pwd)
if [ -z "$ADB" ]; then
  if command -v adb > /dev/null 2>&1; then ADB=adb
  else
    for sdk in "$ANDROID_SDK_ROOT" "$ANDROID_HOME" "${LOCALAPPDATA:+$(cygpath -u "$LOCALAPPDATA")/Android/Sdk}"; do
      for candidate in "$sdk/platform-tools/adb.exe" "$sdk/platform-tools/adb"; do
        [ -n "$sdk" ] && [ -x "$candidate" ] && { ADB=$candidate; break 2; }
      done
    done
  fi
  [ -n "$ADB" ] || { echo "det_android.sh: no adb found (set ADB)"; exit 2; }
fi
ADB="$ADB -s $SERIAL"
DATA=${DATA:-/storage/emulated/0/Android/data/org.dw4pc.game/files/data/dw4.iso}
if [ -z "$SCRIPT" ]; then
  main_tree=$(cd "$here" && git worktree list --porcelain 2>/dev/null | sed -n '1s/^worktree //p')  # (cd: MSYS_NO_PATHCONV keeps git from reading a POSIX -C path)
  for candidate in "$here/../scripts" "$here/../../work/dref/scripts" "${main_tree:+$(cygpath -u "$main_tree" 2>/dev/null || echo "$main_tree")/work/dref/scripts}"; do
    [ -f "$candidate/newgame_dng101b1.txt" ] && { SCRIPT=$candidate/newgame_dng101b1.txt; break; }
  done
  [ -n "$SCRIPT" ] || { echo "det_android.sh: newgame_dng101b1.txt not found (set SCRIPT)"; exit 2; }
fi
FRAMES=${FRAMES:-6000}
SDL_LIB=${SDL_LIB:-$(dirname "$exe")/_deps/sdl3-build/libSDL3.so}
case "$here" in
  */work/dref/checks) OUT=${OUT:-$here/det/det_android_$name} ;;  # next to det.sh's det/det_NAME
  *) OUT=${OUT:-build/phc/det/det_android_$name} ;;
esac
T=/data/local/tmp/dw4c
R=$T/$name
mkdir -p "$OUT"
win() { cygpath -w "$1"; }
$ADB shell "mkdir -p $T && rm -rf $R && mkdir -p '$R/card1/Card A' '$R/card1/Card B' '$R/card2/Card A' '$R/card2/Card B'" || exit 1
# The executables only when they changed (a 100 MB push per run otherwise).
for f in "$exe" "$SDL_LIB"; do
  base=$(basename "$f")
  local_sum=$(md5sum < "$f" | cut -c1-32)
  remote_sum=$($ADB shell "md5sum $T/$base 2>/dev/null" | cut -c1-32)
  [ "$local_sum" = "$remote_sum" ] || $ADB push "$(win "$f")" $T/$base > /dev/null || exit 1
done
$ADB push "$(win "$SCRIPT")" $R/input.txt > /dev/null || exit 1
$ADB shell "chmod 755 $T/$(basename "$exe")"
start=$(date +%s)
$ADB shell "cd $R && for i in 1 2; do (DW4_NO_ERROR_BOX=1 DW4_TRACE_FINGERPRINT=300 DW4_AUDIO_DUMP=$R/audio\$i.wav \
  LD_LIBRARY_PATH=$T DW4_APP_ROOT=$R $T/$(basename "$exe") --data $DATA --smoke-test $FRAMES --card-dir $R/card\$i \
  --input $R/input.txt > $R/run\$i.log 2>&1; echo exit \$? >> $R/run\$i.log) & done; wait"
echo "device runs took $(( $(date +%s) - start )) s" > "$OUT/time.txt"
for i in 1 2; do
  $ADB pull $R/run$i.log "$(win "$OUT")\\run$i.log" > /dev/null
  $ADB pull $R/audio$i.wav "$(win "$OUT")\\audio$i.wav" > /dev/null
done
[ "${KEEP:-0}" = 1 ] || $ADB shell "rm -rf $R"
for i in 1 2; do
  tr -d '\r' < "$OUT/run$i.log" > "$OUT/run$i.lf.log"
  echo "run$i $(grep -c 'fingerprint' "$OUT/run$i.lf.log") lines md5 $(grep 'fingerprint' "$OUT/run$i.lf.log" | md5sum | cut -c1-8) audio $(md5sum < "$OUT/audio$i.wav" | cut -c1-8) | $(grep -v '^exit' "$OUT/run$i.lf.log" | tail -n 1) | $(grep '^exit' "$OUT/run$i.lf.log")"
done
