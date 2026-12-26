#!/bin/sh
# Run as the session client of an unmanaged X server.
set -eu
cd "$(dirname "$0")"
export PATH="$PATH:/opt/X11/bin"
make all
exec ./ematewm "$@"
