#!/bin/sh
# soak.sh PLUGIN HOURS LOGDIR [FORMAT]: the long run as its own background process, kept awake with caffeinate.
# If the run ends early (crash, kill, power loss) it is started again from the beginning; every attempt is logged.
PLUG="$1"; HOURS="$2"; DIR="$3"; FMT="${4:-vst3}"
BIN="${PLUGSTRESS:-$(cd "$(dirname "$0")/../.." && pwd)/build/tools/plugstress/plugstress_artefacts/Release/plugstress}"
mkdir -p "$DIR"
n=0
while :; do
    n=$((n + 1))
    echo "$(date '+%Y-%m-%d %H:%M:%S') attempt $n start" >> "$DIR/attempts.log"
    caffeinate -dims nice -n 15 "$BIN" --plugin "$PLUG" --format "$FMT" --hours "$HOURS" --log "$DIR/soak_$n.tsv" soak > "$DIR/soak_$n.out" 2>&1
    rc=$?
    echo "$(date '+%Y-%m-%d %H:%M:%S') attempt $n exit $rc" >> "$DIR/attempts.log"
    # a finished run (passed or failed checks) has its end mark; only a run that was cut off starts again
    grep -q "^# soak end" "$DIR/soak_$n.tsv" 2>/dev/null && exit $rc
done
