#!/bin/sh
set -eu
cd "$(dirname "$0")"
export PATH="$PATH:/opt/X11/bin"
make all
dir=$(mktemp -d)
. ./display.sh
start_server() {
    exec Xephyr ":$number" -displayfd 3 "$@" -title 'Project K' -nolisten tcp -noreset 3>"$dir/display"
}
case "${1:-}" in
    --reference) start_server -screen 480x320 & ;;
    --windowed) shift; start_server -resizeable -screen 1024x768 & ;;
    *) start_server -fullscreen & ;;
esac
server=$!
cleanup() {
    if [ -n "${wm:-}" ]; then kill "$wm" 2>/dev/null || :; wait "$wm" 2>/dev/null || :; fi
    kill "$server" 2>/dev/null || :
    wait "$server" 2>/dev/null || :
    rm -f "$dir/display"
    rmdir "$dir"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
while ! grep -Eq '^[0-9]+$' "$dir/display"; do
    kill -0 "$server" 2>/dev/null || exit 1
    sleep .1
done
export DISPLAY=":$(cat "$dir/display")"
echo "Alt+Shift+Q exits this nested desktop."
echo "Project K running on $DISPLAY"
./ematewm --nested "$@" &
wm=$!
wait "$wm"
