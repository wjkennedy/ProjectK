#!/bin/sh
# Project K is the foreground session client. Do not start Xephyr here.
export PATH="$HOME/.local/bin:/opt/X11/bin:$PATH"
log="$HOME/Library/Logs/X11/ematewm.log"
mkdir -p "$HOME/Library/Logs/X11"
exec >>"$log" 2>&1
echo "$(date) XQuartz session DISPLAY=$DISPLAY"
"$HOME/.local/bin/ematewm"
status=$?
echo "$(date) Project K exited with status $status"
if [ "$status" -ne 0 ]; then
    echo "Starting recovery terminal"
    xprop -root _NET_SUPPORTING_WM_CHECK
    exec /opt/X11/bin/xterm -title 'XQuartz recovery'
fi
exit 0
