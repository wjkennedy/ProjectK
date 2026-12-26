#!/bin/sh
set -eu
cd "$(dirname "$0")"
PATH="$PATH:/opt/X11/bin"
dir=$(mktemp -d)
. ./display.sh
Xvfb ":$number" -displayfd 3 -screen 0 480x320x24 -nolisten tcp -noreset 3>"$dir/display" &
server=$!
cleanup() {
    kill "$server" 2>/dev/null || :
    wait "$server" || :
    unlink "$dir/display"
    if [ -e "$dir/.ematewmrc" ]; then unlink "$dir/.ematewmrc"; fi
    rmdir "$dir"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
i=0
while ! grep -Eq '^[0-9]+$' "$dir/display"; do
    kill -0 "$server"
    i=$((i+1))
    if [ "$i" -gt 100 ]; then echo "Xvfb timed out" >&2; exit 1; fi
    sleep 0.05
done
DISPLAY=":$(cat "$dir/display")" ./test "$@"
HOME="$dir" DISPLAY=":$(cat "$dir/display")" ./desktop_test
