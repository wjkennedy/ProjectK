#!/bin/sh
set -eu
cd "$(dirname "$0")"
export PATH="$PATH:/opt/X11/bin"
make all
upstream=${K_NEWTON_RE:-$(cd ../.. && pwd)/newton-re-reference}
if [ "${1:-}" != "--reference" ] && [ ! -x "${K_GREENBOX_HOST:-$HOME/.local/share/project-k/greenbox/bin/greenbox-host}" ]; then
    if [ ! -d "$upstream/src" ]; then
        echo "GreenBox needs a newton-re checkout. Set K_NEWTON_RE to its path." >&2
        exit 1
    fi
    sh ./build-greenbox.sh "$upstream"
fi
dir=$(mktemp -d)
if [ "${1:-}" != "--reference" ]; then
    ./k-cards --create "$dir/demo.ata" 8 1 >/dev/null
    demo_card=${K_DEMO_CARD:-$HOME/Code/Newton/GamesCard.pccard}
    if [ -f "$demo_card" ]; then
        cp "$demo_card" "$dir/demo.pccard"
    else
        python3 "$upstream/tools/cards/linearcard.py" make "$dir/demo.pccard" --size 2 \
            --name 'Project K Demo' --cis '01 03 52 06 ff 1e 06 02 11 01 01 03 01 18 02 89 a2 ff' >/dev/null
        host=${K_GREENBOX_HOST:-$HOME/.local/share/project-k/greenbox/bin/greenbox-host}
        objects=${K_NEWTON_OBJECTS:-$HOME/.local/share/project-k/greenbox/romsrc-objects.bin}
        "$host" --objects "$objects" --store "$dir/prepare.store" --headless 20 \
            --serial-port none --card "$dir/demo.pccard" \
            --script "$upstream/src/host/demo/card-einstein.ns" >"$dir/card-prepare.log" 2>&1
        grep -q 'card-einstein: done' "$dir/card-prepare.log" || {
            cat "$dir/card-prepare.log" >&2
            echo 'Could not format the demo flash card.' >&2
            exit 1
        }
    fi
    export K_GREENBOX_STORE="$dir/demo.store"
    export K_GREENBOX_CARD="$dir/demo.pccard"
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
    for client in ${packages:-} ${cards:-} ${files:-}; do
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
    if ! ./greenbox --debug --card "$dir/demo.pccard" calculator >"$dir/greenbox-start.log" 2>&1 ||
       ! ./greenbox --stores >"$dir/stores.log" 2>&1 ||
       ! ./greenbox --list --card-store >"$dir/card-packages.log" 2>&1; then
        cat "$dir/greenbox-start.log" "$dir/stores.log" "$dir/card-packages.log" 2>/dev/null >&2 || :
        echo 'Demo GreenBox card did not mount.' >&2
        exit 1
    fi
    fixture="$upstream/fixtures/packages/apps/RPNcalc/rpncalc.pkg"
    if [ -f "$fixture" ]; then
        ./greenbox --install "$fixture"
    fi
    if [ -s "$dir/card-packages.log" ]; then
        ./k-packages --card-store &
    else
        ./k-packages &
    fi
    packages=$!
    echo "GreenBox mounted stores:"
    cat "$dir/stores.log"
    echo "Card packages: $(wc -l < "$dir/card-packages.log" | tr -d ' ')"
fi
wait "$wm"
