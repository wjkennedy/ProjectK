#!/bin/sh
set -eu
cd "$(dirname "$0")"
export PATH="$PATH:/opt/X11/bin"
make all
if [ "${1:-}" != "--reference" ] && [ ! -x "${K_GREENBOX_HOST:-$HOME/.local/share/project-k/greenbox/bin/greenbox-host}" ]; then
    upstream=${K_NEWTON_RE:-$(cd ../.. && pwd)/newton-re-reference}
    if [ ! -d "$upstream/src" ]; then
        echo "GreenBox needs a newton-re checkout. Set K_NEWTON_RE to its path." >&2
        exit 1
    fi
    sh ./build-greenbox.sh "$upstream"
fi
dir=$(mktemp -d)
if [ "${1:-}" != "--reference" ]; then
    ./k-cards --create "$dir/demo.ata" 8 1 >/dev/null
    ./greenbox --prepare-ata "$dir/demo.ata" "$dir/demo.pccard" >/dev/null
    export K_GREENBOX_STORE="$dir/demo.store"
fi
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
    for client in ${cards:-} ${files:-}; do
        kill "$client" 2>/dev/null || :
        wait "$client" 2>/dev/null || :
    done
    if [ -n "${wm:-}" ]; then kill "$wm" 2>/dev/null || :; wait "$wm" 2>/dev/null || :; fi
    kill "$server" 2>/dev/null || :
    wait "$server" 2>/dev/null || :
    if [ -n "${K_GREENBOX_STORE:-}" ] && [ "$K_GREENBOX_STORE" = "$dir/demo.store" ]; then
        ./greenbox --stop >/dev/null 2>&1 || :
    fi
    rm -rf "$dir"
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
if [ "${1:-}" != "--reference" ]; then
    ./k-cards "$dir/demo.ata" &
    cards=$!
    ./k-files "$dir" &
    files=$!
    ./greenbox --card "$dir/demo.pccard" calculator &
fi
wait "$wm"
