#!/bin/bash
# REAPER from the command line, macOS and Windows (Git Bash). usage:
#   run.sh create "VST3:Name" settings.txt project.rpp    new project with the plug-in, the test signal and settings
#   run.sh resave old.rpp new.rpp                         open, save as a new file
#   run.sh render project.rpp                             offline render to out/<project>.wav next to the project
#   run.sh show project.rpp shot.png                      open the plug-in window, take a picture of the screen
# (no sound card is needed: the settings choose no device)
# REAPER = path of the program, CFG = folder for its settings, WAV = test signal; INI = more lines for the settings, e.g. the folder to look for plug-ins in
here=$(cd "$(dirname "$0")" && pwd); case "$(uname)" in MINGW*|MSYS*) win=1; here=$(cygpath -m "$here");; esac
abs() { local d; d=$(cd "$(dirname "$1")" && pwd); [ -n "$win" ] && d=$(cygpath -m "$d"); echo "$d/$(basename "$1")"; }
shot() { if [ -n "$win" ]; then powershell -NoProfile -ExecutionPolicy Bypass -File "$here/screen.ps1" -Out "$1"; else screencapture -x "$1"; fi; }
mkdir -p "$CFG"; CFG=$(abs "$CFG/reaper.ini"); LIMIT=${LIMIT:-100}
[ -f "$CFG" ] || printf '[REAPER]\nverchk=0\nloadlastproj=0\nautosaveint=0\ncoreaudiobs=512\ncoreaudiobsuse=1\ncoreaudioindevnew=<none>\ncoreaudiooutdevnew=<none>\n%s[audioconfig]\nmode=4\ndummy_blocksize=512\ndummy_srate=48000\n' "${INI:+$INI$'\n'}" > "$CFG"
wait_for() {   # waits for the process $1 at most LIMIT seconds; closes it when the file $2 appears
  local n=0; while kill -0 "$1" 2>/dev/null; do sleep 1; if [ -n "$2" ] && [ -e "$2" ]; then kill -9 "$1"; rm -f "$2"; return 0; fi; n=$((n+1)); if [ $n -ge "$LIMIT" ]; then echo "REAPER did not finish in $LIMIT s"; mkdir -p shots; shot "shots/timeout-$(date +%s).png"; kill -9 "$1"; return 1; fi; done; }
mode=$1; export DAW_MODE=$mode
case $mode in
  create) export DAW_FX=$2 DAW_SET=$(abs "$3") DAW_OUT=$(abs "$4") DAW_WAV=$(abs "$WAV"); export DAW_LOG=${DAW_OUT%.rpp}.txt
    "$REAPER" -cfgfile "$CFG" -newinst -nosplash -new "$here/check.lua" & wait_for $! "$DAW_LOG.done" || exit 1 ;;
  resave) export DAW_OUT=$(abs "$3"); export DAW_LOG=${DAW_OUT%.rpp}.txt
    "$REAPER" -cfgfile "$CFG" -newinst -nosplash "$(abs "$2")" "$here/check.lua" & wait_for $! "$DAW_LOG.done" || exit 1 ;;
  render) p=$(abs "$2"); o=$(dirname "$p")/out/$(basename "${p%.rpp}").wav; rm -f "$o"
    "$REAPER" -cfgfile "$CFG" -newinst -nosplash -renderproject "$p" & wait_for $! || exit 1
    [ -s "$o" ] || { echo "no render $o"; exit 1; }; echo "rendered $o"; exit 0 ;;
  show) p=$(abs "$2"); mkdir -p "$(dirname "$3")"; s=$(abs "$3"); export DAW_LOG=${s%.png}.txt; rm -f "$DAW_LOG"
    "$REAPER" -cfgfile "$CFG" -newinst -nosplash "$p" "$here/check.lua" & pid=$!
    for _ in $(seq 60); do grep -q shown "$DAW_LOG" 2>/dev/null && break; sleep 1; done; sleep 4; shot "$s"; kill -9 $pid; grep -q shown "$DAW_LOG"; exit $? ;;
esac
cat "$DAW_LOG" | head -3
grep -q '^FAIL' "$DAW_LOG" && exit 1; [ -s "$DAW_OUT" ]
