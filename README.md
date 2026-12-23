# VampireLand

A scrolling Wayland compositor written in Blood. [PLAN.md](PLAN.md) has the design and roadmap.
It runs nested in another compositor, or from a text console as its own session. Windows sit in columns on an
endless strip, which scrolls to the focused one. Columns can stack windows, and workspaces appear as
you need them. Every monitor has its own workspaces and scale.

## Develop

Everything runs in a toolbox with Blood 0.0.19 and wlroots 0.20:

```sh
podman build -t vamprland-dev .
toolbox create -i localhost/vamprland-dev vamprland
toolbox enter vamprland
```

In it, from this folder:

```sh
blood pkg fetch                                  # once
mkdir -p build
blood build vamprland.main -o build/vamprland
./run.sh                                         # or ./run.sh COMMAND, instead of foot
blood check && blood test                        # needs no display
test/nested.sh                                   # end to end, in private X servers
```

| Keys | Action |
|---|---|
| Alt+Return | Open another `foot` |
| Alt+Q | Close the focused window |
| Alt+Left/Right | Focus the column on the left or right |
| Alt+Shift+Left/Right | Move the column |
| Alt+R | Next width: one-third, one-half, two-thirds, full |
| Alt+Comma | Add the next window from the right to this stack |
| Alt+Period | Take the focused window out of its stack |
| Alt+K/J | Focus the window above or below in the stack |
| Alt+Up/Down | Switch workspace |
| Alt+Shift+Up/Down | Move the column to another workspace |
| Alt+Ctrl+Left/Right | Focus the monitor on the left or right |
| Alt+Ctrl+Shift+Left/Right | Move the column to that monitor |
| Alt+F | Fullscreen |
| Alt+O | Overview, see below |
| Alt+L | Lock the screen |
| Alt+Escape | Quit, which also logs out |
| Ctrl+Alt+F1–F12 | Switch virtual terminal, when not nested |

The keyboard layout comes from `XKB_DEFAULT_LAYOUT`. Click a window to focus it.

## Overview

Alt+O shows live previews of the windows, with the workspaces above and below, and a dash with pinned and
running apps. Type to search for an app, and press Enter to start it. The last button of the dash shows all
apps. Arrow keys select, Enter opens, and Escape goes back one step. Everything also works with clicks, and
the wheel changes workspace.

Drag a window to move it to another place or workspace, and drag the handle on its right edge to change its
width.

| Touch | Action |
|---|---|
| Tap the round button, or swipe up with 4 fingers | Open the overview; 4 fingers down close it |
| Swipe sideways with 3 fingers | Change column |
| Swipe up or down with 3 fingers | Change workspace |
| In the overview: tap | Open a window or app |
| Hold a window, then drag | Move it |
| Throw a window up | Close it |
| Tap the search field | Show or hide the on-screen keyboard |

The swipes also work on a touchpad.

| Controller, if turned on | Action |
|---|---|
| Guide, or Select+Start | Open or close the overview; the rest only works there |
| D-pad or left stick, A | Select, open |
| B | Back; hold it to close the window |
| LB/RB, LT/RT | Change column, change workspace |
| X with the D-pad | Move the column |
| Y | Change the width |
| Right stick, A | Point and click, such as on the on-screen keyboard |

The on-screen keyboard is a separate program, such as [wvkbd](https://github.com/jjsullivan5196/wvkbd). It
appears when you tap a text field, or with the action `keyboard`. Only the program that vamprland itself
starts may type into other apps.

Panels, wallpapers and launchers that use wlr-layer-shell work, such as Waybar and fuzzel.

## Log in to it

This adds vamprland to login screens that look in `/usr/local/share/wayland-sessions`:

```sh
sudo session/install.sh
```

It copies `build/vamprland`, so run it again after a build. Output goes to the journal:
`journalctl --user -t vamprland`, or without `--user`.

Alt+L locks the screen with [swaylock](https://github.com/swaywm/swaylock), which has to be installed. If the
lock screen crashes, the session stays locked and a new one starts. To lock when idle and before sleep, add
this to `startup` below:

```
swayidle -w timeout 300 'swaylock -f' before-sleep 'swaylock -f'
```

## X11 apps and sharing the screen

X11 apps run through [xwayland-satellite](https://github.com/Supreeeme/xwayland-satellite) if it is installed.
It starts with the first X11 app.

Sharing the screen from a browser or a video call needs PipeWire, `xdg-desktop-portal`,
`xdg-desktop-portal-wlr` and `xdg-desktop-portal-gtk`, and a session that was started from the login screen.
Install `slurp` too: it asks which monitor to share, and without a program like that the portal shares one
without asking. Only whole monitors can be shared, not single windows.

Any program outside a sandbox can record the screen, as in other compositors of this kind. Flatpak apps have
to go through the portal.

## Configure

vamprland reads `~/.config/vamprland/config.toml` when it starts. Everything in it is optional. A mistake
is reported on the terminal and only costs the setting that it is in.

```toml
terminal = "foot"       # what startup and Alt+Return run
animation-ms = 250      # 0 turns animations off
startup = ["waybar"]    # commands to run at the start, instead of the terminal
lock = "swaylock"
x11 = "xwayland-satellite"    # "" for no X11 apps
keyboard = "wvkbd-mobintl"   # starts the on-screen keyboard; "" for none
overview-button = "right"    # or "left" or "none"; only shows with a touchscreen
pinned = ["firefox"]    # always in the dash: names of .desktop files without the ending
gamepad = "guide"       # or "select+start": opens the overview; without it controllers are ignored

# Monitors go from left to right in this order, and others to the right of them.
[[output]]
name = "eDP-1"
scale = 1.25            # 1 unless set

[[output]]
name = "HDMI-A-1"

# Changes to the shortcuts above.
[keys]
"Super+T" = "terminal"
"Alt+Return" = "none"   # leaves the key to apps
```

[PROTOTYPES.md](PROTOTYPES.md) says which games `gamepad` can disturb. The names of monitors are in the
log. Keys use their [XKB names](https://xkbcommon.org/doc/current/xkbcommon-keysyms_8h.html) without
`XKB_KEY_`, after any of `Shift`, `Ctrl`, `Alt` and `Super`. The actions are:

`terminal`, `lock`, `close-window`, `quit`, `focus-left`, `focus-right`, `focus-up`, `focus-down`, `move-left`,
`move-right`, `stack-in`, `stack-out`, `cycle-width`, `fullscreen`, `overview`, `open-selection`,
`nav-left`, `nav-right`, `nav-up`, `nav-down`, `back`, `keyboard`, `workspace-up`, `workspace-down`, `move-to-workspace-up`, `move-to-workspace-down`,
`focus-monitor-left`, `focus-monitor-right`, `move-to-monitor-left`, `move-to-monitor-right`, and
`create-output`, which adds a monitor when nested, for testing.

After changing a type in `core/` or `input/` that C sees, update the header:

```sh
blood run vamprland.core.abi.main > build/abi.h && mv build/abi.h shim/abi.h
```

Blood refuses sanitizer flags in a manifest. To check the C code with them, set `BLOOD_CC` to a
script that runs `clang -fsanitize=address,undefined "$@"`.

## License

[GPL-3.0-only](LICENSE)
