#!/bin/bash
# End to end, nested in private X servers. Run it from the repository, inside the toolbox:
# test/nested.sh runs every scenario at once, test/nested.sh NAME only that one.
# SHOT=file.png keeps the last screenshot of a single scenario.
set -euo pipefail

if [ $# = 0 ]; then
    mkdir -p build
    blood build vamprland.main -o build/vamprland
    logs=$(mktemp -d)
    trap 'rm -rf "$logs"' EXIT
    declare -A jobs
    for name in basics scrolling fullscreen dialog firefox overview monitors; do
        "$0" "$name" >"$logs/$name" 2>&1 &
        jobs[$name]=$!
    done
    failed=
    for name in "${!jobs[@]}"; do
        wait "${jobs[$name]}" || failed="$failed $name"
        sed "s/^/$name: /" "$logs/$name"
    done
    [ -z "$failed" ] || { echo "FAIL:$failed"; exit 1; }
    echo PASS
    exit
fi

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
unset WAYLAND_DISPLAY XDG_CONFIG_HOME
mkdir -m 700 "$XDG_RUNTIME_DIR"
# Without -noreset it drops new connections whenever its last client, such as xdotool, leaves.
Xvfb -noreset -displayfd 3 -screen 0 2100x800x24 3>"$tmp/display" 2>/dev/null &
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
    local left
    left=$(find "$XDG_RUNTIME_DIR" -name 'wayland-*')
    [ -z "$left" ] || fail "left behind: $left"
    wait_for "foot to exit" no_foot
}
# A toolbox shares the host's processes, so only look for our own foot.
app_id=vamprland-test-$$
no_foot() { ! pgrep -f "^foot .*--app-id=$app_id" >/dev/null; }
shot() { magick import -window "$window" "$tmp/shot.png"; }
bar() { # Left edge and width of the focus bar in the bottom row, or nothing.
    shot
    magick "$tmp/shot.png" -gravity South -crop 0x1+0+2 +repage txt:- |
        awk -F, '/#CC1933/ { if (!n++) x = $1 } END { if (n) print x, n }'
}
bar_is() { [ "$(bar)" = "$1" ]; }
expect_bar() { wait_for "the bar at '$1' $2" bar_is "$1"; }
size() { # Rows and columns, from the shell inside the focused foot. It also proves that typing works.
    rm -f "$tmp/size"
    xdotool type --delay 20 "stty size > $tmp/size"
    xdotool key Return
    wait_for "typing in foot" test -s "$tmp/size"
    cat "$tmp/size"
}
foot="exec foot --config=/dev/null --app-id=$app_id"

# The nested window is 1024x768, so a half is 512 and two-thirds 682.
basics() {
    start "$foot"
    expect_bar "0 512" "under foot"
    local half wider before after
    half=$(size)
    xdotool key alt+r
    expect_bar "0 682" "after a resize"
    wider=$(size)
    [ "${wider#* }" -gt "${half#* }" ] || fail "foot did not grow: $half to $wider"
    echo "typing and resizing work: $half to $wider"

    # A still desktop must not redraw. 100 clock ticks are a second of CPU.
    ticks() { awk '{ print $14 + $15 }' "/proc/$vl/stat"; }
    before=$(ticks); sleep 2; after=$(ticks)
    [ $((after - before)) -le 4 ] || fail "used $((after - before)) ticks of CPU in 2 idle seconds"

    xdotool key alt+q
    wait_for "foot to close" no_foot
    expect_bar "" "with no window"
    xdotool key alt+Return
    expect_bar "0 512" "under a second foot"
    xdotool key alt+Escape
    clean_exit
    for signal in INT TERM; do
        start true
        kill -$signal "$vl"
        clean_exit
    done
    echo "closing, quitting and signals work"
}

scrolling() {
    start "$foot"
    expect_bar "0 512" "under the first window"
    local first stacked seen
    first=$(size)
    xdotool key alt+Return
    expect_bar "512 512" "under the second window"
    xdotool key alt+Return
    seen=
    for _ in 1 2 3 4 5 6; do seen="$seen [$(bar)]"; done
    sleep 0.5
    expect_bar "512 512" "after scrolling to the third window"
    echo "scrolled to the third window:$seen"
    xdotool key alt+Left alt+Left
    expect_bar "0 512" "back at the first window"
    [ "$(size)" = "$first" ] || fail "opening windows changed the first from $first to $(size)"

    xdotool key alt+comma
    sleep 0.3
    stacked=$(size)
    [ "${stacked% *}" -lt $((${first% *} * 6 / 10)) ] && [ "${stacked#* }" = "${first#* }" ] ||
        fail "stacking changed $first to $stacked"
    xdotool key alt+j alt+period
    expect_bar "512 512" "under the window that left the stack"
    [ "$(size)" = "$first" ] || fail "unstacking gave $(size), not $first"
    echo "stacking works: $first to $stacked and back"

    xdotool key alt+Down
    expect_bar "" "on an empty workspace"
    xdotool key alt+Return
    expect_bar "0 512" "on the second workspace"
    xdotool key alt+Up
    expect_bar "512 512" "back on the first workspace"
    xdotool key alt+shift+Down
    expect_bar "512 512" "after moving the column to the second workspace"
    echo "workspaces work"
    xdotool key alt+Escape
    clean_exit
}

fullscreen() {
    # Only the first one; Alt+Return runs the same command again.
    start "[ -e $tmp/started ] || flag=--fullscreen; touch $tmp/started; $foot \$flag"
    sleep 1
    expect_bar "" "in fullscreen that the client asked for"
    local full
    full=$(size)
    xdotool key alt+f
    expect_bar "0 512" "after fullscreen"
    xdotool key alt+Return
    expect_bar "512 512" "under a second window"
    local tiled
    tiled=$(size)
    xdotool key alt+f
    expect_bar "" "in fullscreen"
    [ "$(size)" = "$full" ] || fail "fullscreen gave $(size), not $full"
    xdotool key alt+f
    expect_bar "512 512" "where the window was"
    [ "$(size)" = "$tiled" ] || fail "leaving fullscreen gave $(size), not $tiled"
    echo "fullscreen works: $tiled to $full and back"
    xdotool key alt+Escape
    clean_exit
}

pixel() { shot; magick "$tmp/shot.png" -format "%[hex:p{$1}]" info:; }
pixel_is() { [ "$(pixel "$1")" = "$2" ]; }
dialog() {
    start "exec env GDK_BACKEND=wayland GSETTINGS_BACKEND=memory python3 test/dialog.py"
    wait_for "the dialog over the middle of its parent" pixel_is 256,380 00FF00
    pixel_is 60,700 0000FF || fail "the parent is not visible around the dialog, but $(pixel 60,700)"
    xdotool key alt+q
    wait_for "the dialog to close" pixel_is 256,380 0000FF
    expect_bar "0 512" "under the parent"
    echo "dialogs work"
    xdotool key alt+Escape
    clean_exit
}

click() { xdotool mousemove --window "$window" "$1" "$2"; sleep 0.1; xdotool click ${3:-1}; sleep 0.2; }
paste_in_foot() { # Writes the clipboard to a file by way of foot and cat.
    rm -f "$tmp/pasted"
    xdotool type --delay 20 "cat > $tmp/pasted"
    xdotool key Return ctrl+shift+v Return ctrl+d
}
pasted() { [ "$(cat "$tmp/pasted" 2>/dev/null)" = "$1" ]; }
firefox() {
    mkdir "$tmp/profile"
    cat >"$tmp/profile/user.js" <<'JS'
user_pref("browser.aboutwelcome.enabled", false);
user_pref("browser.shell.checkDefaultBrowser", false);
user_pref("datareporting.policy.dataSubmissionEnabled", false);
user_pref("termsofuse.bypassNotification", true);
JS
    echo '<body style="margin:0"><textarea style="width:100%;height:100vh;border:0;background:#0f0"></textarea>' \
        >"$tmp/page.html"
    start "[ -e $tmp/started ] || { touch $tmp/started; $foot; }
        MOZ_ENABLE_WAYLAND=1 exec firefox --no-remote --profile $tmp/profile file://$tmp/page.html"
    expect_bar "0 512" "under foot"
    xdotool key alt+Return
    expect_bar "512 512" "under Firefox"
    for _ in 1 2 3; do pixel_is 768,500 00FF00 && break; sleep 5; done
    wait_for "the page" pixel_is 768,500 00FF00

    click 768 500
    xdotool type --delay 50 fromfox
    click 768 500 3
    sleep 0.5
    shot
    cp "$tmp/shot.png" "$tmp/menu.png"
    [ "$(magick "$tmp/menu.png" -crop 200x200+790+400 +repage -format %k info:)" -gt 1 ] || fail "no context menu"
    xdotool key a
    sleep 0.3
    click 768 500 3
    sleep 0.5
    xdotool key c
    sleep 0.3
    click 200 400
    expect_bar "0 512" "under foot after a click"
    paste_in_foot
    wait_for "text from Firefox's menu in foot" pasted fromfox
    echo "menus and copying from Firefox to foot work"

    xdotool type --delay 20 "clear; echo fromfoot"
    xdotool key Return
    sleep 0.3
    xdotool mousemove --window "$window" 20 34 click --repeat 2 --delay 60 1
    sleep 0.2
    xdotool key ctrl+shift+c
    click 768 500
    expect_bar "512 512" "under Firefox after a click"
    xdotool key ctrl+a ctrl+v
    sleep 0.3
    xdotool type --delay 50 -- "-andback"
    xdotool key ctrl+a ctrl+c
    sleep 0.3
    xdotool key alt+Left
    expect_bar "0 512" "under foot"
    paste_in_foot
    wait_for "text from foot, through Firefox" pasted fromfoot-andback
    echo "copying from foot to Firefox works"
    xdotool key alt+Escape
    clean_exit
}

overview() {
    start "$foot -o colors-dark.background=0000ff"
    expect_bar "0 512" "under the first window"
    xdotool key alt+Return
    expect_bar "512 512" "under the second window"
    sleep 0.5
    pixel_is 10,700 0000FF || fail "the window is $(pixel 10,700)"
    xdotool key alt+o
    # Two windows of 512x760 become two of about 362x537 at 75 and 587, above the middle row.
    wait_for "previews instead of windows" pixel_is 10,700 000000
    wait_for "the first preview" pixel_is 256,600 0000FF
    pixel_is 768,600 0000FF || fail "no second preview, but $(pixel 768,600)"
    # The preview has to stay live, and keys must not reach the window.
    xdotool type "x"
    click 256 400
    expect_bar "0 512" "under the window that was clicked"
    [ -n "$(size)" ]
    echo "previews work"
    xdotool key alt+Escape
    clean_exit
}

foots() { pgrep -fc "^foot .*--app-id=$app_id"; }
foots_are() { [ "$(foots)" = "$1" ]; }
monitors() {
    mkdir -p "$tmp/.config/vamprland"
    cat >"$tmp/.config/vamprland/config.toml" <<'TOML'
colour = "red"
[[output]]
name = "X11-1"
[[output]]
name = "X11-2"
scale = 1.5
[keys]
"Alt+T" = "terminal"
"Alt+Return" = "none"
"Alt+N" = "create-output"
TOML
    # wlroots only listens for this message if the X server already knows its name.
    python3 test/close.py
    start "$foot"
    grep -q '"colour" is not a setting' "$tmp/log" || fail "no complaint about a wrong setting"
    expect_bar "0 512" "under the first window"
    local one=$window two full scaled
    full=$(size)
    xdotool key alt+Return
    sleep 0.5
    foots_are 1 || fail "the old shortcut still opens a terminal"
    xdotool key alt+t
    expect_bar "512 512" "under the second window"
    xdotool key alt+t
    wait_for "a third foot" foots_are 3
    sleep 0.5
    echo "shortcuts can be changed"

    # Plug it in while the strip scrolls back to the first window.
    xdotool key alt+Left alt+Left alt+n
    second_window() { two=$(xdotool search --onlyvisible '' 2>/dev/null | grep -vx "$one" | sed -n 2p); [ -n "$two" ]; }
    wait_for "the second monitor" second_window
    xdotool windowmove "$two" 1040 0
    expect_bar "0 512" "still under the first window"
    [ "$(size)" = "$full" ] || fail "the first window is $(size), not $full"
    window=$two
    [ -z "$(bar)" ] || fail "a bar on the monitor without focus"
    [ "$(pixel 500,300)" = 000000 ] || fail "the strip of the first monitor shows on the second"

    # A half of 683 logical pixels is 341, or 512 real ones.
    xdotool key alt+ctrl+shift+Right
    wait_for "the bar on the second monitor" bar_starts_at_0
    sleep 0.5
    scaled=$(size)
    [ "${scaled#* }" -lt $((${full#* } * 3 / 4)) ] || fail "scaling gave $scaled instead of $full"
    # Click a window on the other monitor, and the empty part of this one.
    xdotool mousemove --window "$one" 700 400 click 1
    window=$one
    expect_bar "512 512" "under the window that was clicked"
    xdotool mousemove --window "$two" 900 400 click 1
    window=$two
    wait_for "the bar on the clicked monitor" bar_starts_at_0

    # Unplug it while a window slides on it.
    xdotool key alt+t
    wait_for "a fourth foot" foots_are 4
    sleep 0.5
    xdotool key alt+shift+Left
    python3 test/close.py "$two"
    window=$one
    expect_bar "0 512" "under the window that moved over"
    foots_are 4 || fail "unplugging closed a window"
    [ "$(size)" = "$full" ] || fail "after unplugging the window is $(size), not $full"
    xdotool key alt+Up
    wait_for "the first monitor's own windows" bar_is "512 512"
    echo "monitors come and go: $full, scaled $scaled"
    xdotool key alt+Escape
    clean_exit
}
bar_starts_at_0() { local b; b=$(bar); [ "${b% *}" = 0 ] && [ "${b#* }" -ge 510 ] && [ "${b#* }" -le 513 ]; }

"$1"
