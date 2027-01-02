#!/bin/sh
set -eu
cd "$(dirname "$0")"
make all
mkdir -p "$HOME/.local/bin"
if [ -e "$HOME/.xinitrc" ] && ! cmp -s xquartz.xinitrc "$HOME/.xinitrc"; then
    backup=$(mktemp "$HOME/.xinitrc.before-ematewm.XXXXXX")
    cp -p "$HOME/.xinitrc" "$backup"
    echo "Previous session saved to $backup"
fi
for app in k-assist-manager k-packages k-cards k-card-install k-background k-terminal k-notes k-files k-clock greenbox ematewm; do
    install -m 755 "$app" "$HOME/.local/bin/$app.new"
    mv "$HOME/.local/bin/$app.new" "$HOME/.local/bin/$app"
done
mkdir -p "$HOME/.local/share/ematewm"
install -m 644 third_party/libvterm/LICENSE "$HOME/.local/share/ematewm/libvterm-LICENSE"
install -m 755 xquartz.xinitrc "$HOME/.xinitrc.k-new"
mv "$HOME/.xinitrc.k-new" "$HOME/.xinitrc"
