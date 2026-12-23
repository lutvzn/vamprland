#!/bin/bash
# Step 0 end to end, nested in a private X server: type in foot, resize it, watch the bar move, close, quit.
# Run it from the repository, inside the toolbox. SHOT=file.png keeps the last screenshot.
set -euo pipefail
mkdir -p build
blood build vamprland.main -o build/vamprland

tmp=$(mktemp -d)
xvfb= vl= window=
cleanup() {
    status=$?
    [ -z "$vl" ] || kill -9 "$vl" 2>/dev/null || true
    [ -z "$xvfb" ] || kill "$xvfb" 2>/dev/null || true
    [ "$status" = 0 ] || cat "$tmp/log" >&2 || true
    [ -z "${SHOT:-}" ] || cp "$tmp/shot.png" "$SHOT" || true
    rm -rf "$tmp"
}
trap cleanup EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }
wait_for() { # DESCRIPTION COMMAND...
    local what=$1; shift
    for _ in $(seq 100); do "$@" && return; sleep 0.1; done
    fail "timed out: $what"
}

export HOME=$tmp SHELL=/bin/sh XDG_RUNTIME_DIR=$tmp/run WLR_BACKENDS=x11 WLR_RENDERER=pixman
export LC_ALL=C.UTF-8
unset WAYLAND_DISPLAY
mkdir -m 700 "$XDG_RUNTIME_DIR"
Xvfb -displayfd 3 -screen 0 1280x800x24 3>"$tmp/display" 2>/dev/null &
xvfb=$!
wait_for "Xvfb" test -s "$tmp/display"
DISPLAY=:$(cat "$tmp/display")
export DISPLAY

# Its window has no name or class, so take the only visible one besides the root.
find_window() { window=$(xdotool search --onlyvisible '' 2>/dev/null | sed -n 2p); [ -n "$window" ]; }
start() {
    build/vamprland "$@" 2>"$tmp/log" &
    vl=$!
    wait_for "the nested window" find_window
    xdotool windowfocus --sync "$window"
}
stopped() { ! kill -0 "$vl" 2>/dev/null; }
# Blood exits with 101 on a trap, and a wlroots assertion is a signal.
clean_exit() {
    wait_for "exit" stopped
    local status=0
    wait "$vl" || status=$?
    vl=
    [ "$status" = 0 ] || fail "exit status $status"
    [ -z "$(ls -A "$XDG_RUNTIME_DIR")" ] || fail "left behind: $(ls -A "$XDG_RUNTIME_DIR")"
    wait_for "foot to exit" no_foot
}
# A toolbox shares the host's processes, so only look for our own foot.
app_id=vamprland-test-$$
no_foot() { ! pgrep -f "^foot .*--app-id=$app_id" >/dev/null; }
bar() { # Width of the bar, from a screenshot of the bottom row of the nested window.
    magick import -window "$window" "$tmp/shot.png"
    magick "$tmp/shot.png" -gravity South -crop 0x1+0+2 +repage txt:- | grep -c '#CC1933' || true
}
bar_is() { [ "$(bar)" = "$1" ]; }
typed() { xdotool type --delay 20 "$1"; xdotool key Return; }
columns() { # Asks the shell inside foot for its size, which also proves that typing works.
    rm -f "$tmp/size"
    typed "stty size > $tmp/size"
    wait_for "typing in foot" test -s "$tmp/size"
    cut -d' ' -f2 "$tmp/size"
}

start "exec foot --config=/dev/null --app-id=$app_id"
eval "$(xdotool getwindowgeometry --shell "$window")"
wait_for "the bar at half of $WIDTH" bar_is $((WIDTH / 2))
half=$(columns)
echo "typing works, foot has $half columns"

xdotool key alt+r
seen=
for _ in 1 2 3 4 5 6 7 8; do seen="$seen $(bar)"; done
wait_for "the bar at two-thirds" bar_is $((WIDTH * 2 / 3))
wider=$(columns)
[ "$wider" -gt "$half" ] || fail "foot did not grow: $half to $wider columns"
echo "resizing works, foot has $wider columns; bar on the way to $((WIDTH * 2 / 3)):$seen"

# A still desktop must not redraw. 100 clock ticks are a second of CPU.
ticks() { awk '{ print $14 + $15 }' "/proc/$vl/stat"; }
before=$(ticks); sleep 2; after=$(ticks)
[ $((after - before)) -le 4 ] || fail "used $((after - before)) ticks of CPU in 2 idle seconds"

xdotool key alt+q
wait_for "foot to close" no_foot
wait_for "the bar to disappear" bar_is 0
echo "closing works"

xdotool key alt+Return
wait_for "a second foot" bar_is $((WIDTH * 2 / 3))
xdotool key alt+Escape
clean_exit
echo "quitting with a client open works"

for signal in INT TERM; do
    start true
    kill -$signal "$vl"
    clean_exit
done
echo "SIGINT and SIGTERM work"
echo PASS
