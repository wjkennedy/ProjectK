#!/bin/sh
# Test both an unmanaged X root and Xephyr inside a private host display.
set -eu
cd "$(dirname "$0")"
export PATH="$PATH:/opt/X11/bin"
. ./display.sh
dir=$(mktemp -d)
export HOME="$dir"
Xvfb ":$number" -displayfd 3 -screen 0 1440x900x24 -nolisten tcp -noreset 3>"$dir/host" &
server=$!
stop_session() {
    if [ -n "${pid:-}" ]; then
        kill "$pid" 2>/dev/null || :
        wait "$pid" 2>/dev/null || :
        pid=
    fi
}
cleanup() {
    stop_session
    kill "$server" 2>/dev/null || :
    wait "$server" 2>/dev/null || :
    for path in "$dir/host" "$dir/log"; do
        if [ -f "$path" ]; then unlink "$path"; fi
    done
    rmdir "$dir"
}
trap cleanup EXIT
trap 'exit 1' INT TERM HUP
wait_for() {
    i=0
    until "$@"; do
        i=$((i+1))
        if [ "$i" -ge 100 ]; then echo "Timed out on $*" >&2; exit 1; fi
        sleep .05
    done
}
wait_for grep -Eq '^[0-9]+$' "$dir/host"
export DISPLAY=":$number"
host=$DISPLAY
area() {
    xprop -root _NET_WORKAREA | grep -q "= 0, 76, $1, $2," &&
        xwininfo -name 'Project K Dock' 2>/dev/null | grep -q "geometry ${1}x54+0+22"
}
./session.sh &
pid=$!
wait_for area 1440 824
stop_session
echo "Direct X11 root ownership passed"
nested() {
    : > "$dir/log"
    DISPLAY="$host" ./demo.sh "$@" > "$dir/log" &
    pid=$!
    wait_for grep -q 'running on' "$dir/log"
    DISPLAY=$(awk '/running on/{print $NF}' "$dir/log")
    test -n "$DISPLAY" && test "$DISPLAY" != "$host" || exit 1
}
nested
wait_for area 1440 824
stop_session
echo "Full-display Xephyr geometry passed"
nested --windowed
wait_for area 1024 692
xclock -geometry 190x190+810+515 2>"$dir/log" &
clock=$!
position() {
    xwininfo -name xclock 2>/dev/null | grep -Eq "Absolute upper-left X: +$1$"
}
wait_for position 810
xrandr -s 800x600
wait_for area 800 524
wait_for position 606
kill "$clock"
wait "$clock" 2>/dev/null || :
echo "Live desktop resize and window containment passed"
