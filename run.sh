#!/bin/sh
# Opens vamprland: in a window on a desktop, as its own session from a text console.
# Usage: run.sh [COMMAND], where COMMAND is the app to open instead of foot.
cd "$(dirname "$(readlink -f "$0")")" || exit
[ -x build/vamprland ] || { echo "Build it first, see README.md" >&2; exit 1; }
[ -z "${WAYLAND_DISPLAY:-}${DISPLAY:-}" ] || exec build/vamprland "$@"
case $(tty) in
/dev/tty[0-9]*) ;;
*)  # kmscon keeps the screen to itself, and its logins have no seat to get it from.
    echo "This is not a plain text console, so vamprland cannot use the screen from here." >&2
    echo "Run: sudo systemctl start getty@tty4    then press Ctrl+Alt+F4 and log in there." >&2
    exit 1 ;;
esac
echo "Log: $PWD/build/session.log"
# If the machine hangs, the log should already be on the disk.
(for _ in $(seq 60); do sleep 1; sync build/session.log; done) &
exec build/vamprland "$@" 2>build/session.log
