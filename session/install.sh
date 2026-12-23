#!/bin/sh
# Adds vamprland to the login screen, from build/vamprland. Run it as root; DESTDIR and PREFIX work as usual.
set -eu
cd "$(dirname "$0")/.."
prefix=${DESTDIR-}${PREFIX-/usr/local}
install -Dm755 build/vamprland "$prefix/bin/vamprland"
install -Dm755 session/vamprland-session "$prefix/bin/vamprland-session"
install -Dm644 session/vamprland.desktop "$prefix/share/wayland-sessions/vamprland.desktop"
install -Dm644 session/vamprland-session.target "${DESTDIR-}/etc/systemd/user/vamprland-session.target"
install -Dm644 session/vamprland-portals.conf "${DESTDIR-}/etc/xdg/xdg-desktop-portal/vamprland-portals.conf"
