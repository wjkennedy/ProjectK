#!/bin/sh
# Restore the previous startup script. The competing job is opt-in only.
set -eu
backup="$HOME/.xinitrc.before-ematewm.IXN91K"
test -f "$backup"
cmp -s "$HOME/.xinitrc" "$(dirname "$0")/xquartz.xinitrc" || { echo "Startup file has changed. Restore manually from $backup" >&2; exit 1; }
if pgrep -x ematewm >/dev/null; then echo "Quit XQuartz first" >&2; exit 1; fi
cp -p "$backup" "$HOME/.xinitrc"
if [ "${1:-}" = --include-conflicting-job ]; then
    launchctl submit -l local.workspace.quartzwm -o "$HOME/Code/WoRKSPACE/build-macos/quartz.log" -e "$HOME/Code/WoRKSPACE/build-macos/quartz.err" -- /usr/bin/env DISPLAY=:4 /opt/X11/bin/quartz-wm
fi
