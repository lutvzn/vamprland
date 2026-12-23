# VampireLand (`vamprland`) plan

A scrolling Wayland compositor written in [Blood](https://github.com/anomalyco/blood), usable with
keyboard, mouse, touch and gamepad. It behaves like niri and has a GNOME-like overview with a dash
and app search.

Status: steps 0 to 7 are done, and step 8 is measured but still needs its workday. [PROTOTYPES.md](PROTOTYPES.md) has what was measured;
Steam Input, real controllers and external monitors were skipped and are still untested. See
[README.md](README.md) to build, run and test it.

## Decisions

- **Scrolling layout.** Windows sit in columns on an endless horizontal strip.
- **Blood, pinned to v0.0.19.** It is pre-alpha with no backward compatibility before 1.0, so we
  upgrade on purpose.
- **wlroots 0.20 for now**, through a thin C layer. If it becomes a blocker, we replace the part
  that blocks us.
- **No niri code**, including translated code. We copy only its behaviour.
- **The compositor draws the overview itself.** Blood's `ui` package has no layer-shell or touch
  code on Linux.

## Scrolling behaviour

- A column can stack several windows.
- Opening a window never resizes the other columns. The view scrolls to the focused one.
- Workspaces stack vertically, appear as needed, and are separate per monitor.
- Dialogs float above the strip and follow their parent window.

Proposed defaults to test in steps 2–3:

- Open a new column to the right of the focused one. Start at half the usable monitor width;
  cycle through one-third, one-half, two-thirds and full width. Split stacked windows equally
  where client size constraints allow.
- Scroll just enough to reveal the focused column. If focus changes mid-animation, continue
  from the current position toward the new target.
- When the focused window closes, prefer another window in its stack, then the column to the
  right, then the left. An empty workspace has no focused window.
- Fullscreen temporarily covers its monitor. Restore the strip and scroll position on exit.
  Windows that open meanwhile go behind it without taking focus, except for its own dialogs.
  Moving focus or rearranging columns ends fullscreen; switching workspaces does not.
- A dialog takes the focus from its parent until it closes. If the parent closes first, the dialog
  becomes a column. Clicking the parent focuses it.
- On monitor removal, move its workspaces intact to a remaining monitor. If none remain,
  retain them until an output returns. When a monitor returns to its connector, so do its workspaces.
  Either way the focused window keeps the focus.
- Each monitor shows its own region of the scene, so a column that has scrolled off one monitor does
  not appear on the next. Windows open on the monitor that has the focus.

## Architecture

| Part | Language | Job |
|---|---|---|
| `core/` | Blood | Columns, workspaces, focus, scrolling, animations; testable without a display |
| `config/` | Blood | Reads `config.toml` |
| `input/` | Blood | Turns keys, gestures and gamepad buttons into one shared `Action` list |
| `shell/` | Blood | Overview, dash, search, app list |
| `shim/` | C | wlroots, Wayland protocol lifecycles, GPU buffers, frame scheduling and presentation, text drawing (Pango/Cairo), gamepad reading (evdev) |

Blood owns the outer loop. C dispatches Wayland events, flushes clients and wakes for frame
deadlines. Blood processes ordered batches of events, computes layout and animation positions
from timestamps, then returns batches of commands. Keep blocking work such as app discovery
off this path.

### Blood/C boundary

- Use [Blood's C ABI support](https://github.com/anomalyco/blood/blob/v0.0.19/docs/guide/ffi.md)
  for shared records. Keep wlroots types, pointers and resource lifetimes inside C.
- Give windows and outputs monotonically increasing IDs. Ignore commands for destroyed objects;
  a delayed command must never affect a replacement window.
- Copy callback data into the event queue before the callback returns. Dispatch copies the queue
  into a buffer that Blood owns, so no C pointer reaches Blood. C consumes or copies command data
  before returning to Blood.
- The event, command and binding types are defined in Blood. `shim/abi.h` is generated from them,
  and a test checks that it is current.
- C matches key presses against bindings that Blood supplies, and reports the `Action`. Other keys
  go straight to the client, in order with modifiers.

Config uses Blood's `toml` package and app search uses its `fuzzy` package.

## Controls

Proposed defaults are rebindable. Gamepad actions other than opening the overview apply only
while it is open.

| Action | Keyboard | Touchpad | Touchscreen | Gamepad |
|---|---|---|---|---|
| Overview | Tap Super | 4-finger swipe up | Tap overview button or 4-finger swipe up | Guide |
| Change column | Super+Left/Right | 3-finger swipe sideways | 3-finger swipe sideways | LB/RB |
| Change workspace | Super+Up/Down | 3-finger swipe up/down | 3-finger swipe up/down | LT/RT |
| Move column | Super+Shift+Left/Right | Drag card in overview | Long-press and drag in overview | Hold X + D-pad |
| Change monitor | Super+Ctrl+Left/Right | Click | Tap | |
| Move column to monitor | Super+Ctrl+Shift+Left/Right | | | |
| Move column to workspace | Super+Shift+Up/Down | Drag card in overview | Drag card in overview | |
| Focus within stack | Super+K/J | Click | Tap | |
| Add to stack, take out | Super+Comma/Period | | | |
| Fullscreen | Super+F | | | |
| Column width | Super+R | Drag edge | Drag edge | Y |
| Open selection | Enter | Click | Tap | A |
| Close window | Super+Q | Click close button | Swipe card up in overview | Hold B |

Touchpads use pointer motion and libinput gestures. Touchscreens track individual contacts.
Keep ordinary touches with the app; if a reserved gesture takes over, cancel the app's touch
sequence. Provide a visible, configurable overview button for one-finger access.

Games can read controllers directly. Listening through evdev alone cannot guarantee exclusive
input. Make Guide rebindable from the first prototype and support an alternative chord for Steam.
The controller that opens the overview owns navigation until it exits or disconnects. If another
device opens it, the first controller to navigate takes ownership. Clear held input on disconnect.
Only enable takeover by default where step 1.5 demonstrates reliable isolation.

## Overview

- **Top:** search bar. Typing filters apps immediately.
- **Middle:** live window previews, with workspaces above and below.
- **Bottom:** dash with pinned and running apps, plus an app grid button.
- Every item works with D-pad focus and has a touch-sized target.

## Roadmap

Develop in a toolbox on the image-based host. Run nested inside niri by default, then test the
real session separately. Keep niri as the daily session until step 8 passes.

| Step | What we build | Done when |
|---|---|---|
| 0. Proof (done) | Pinned Blood, C shim, nested compositor | Type in `foot`, resize it from Blood, animate a rectangle, close the client and shut down cleanly |
| 1. Basics (done) | `xdg-shell`, popups, keyboard, mouse, clipboard, first headless tests | Switch focus between `foot` and Firefox, use menus and copy text both ways |
| 1.5. Prototypes (done, except as noted above) | Previews, controller capture, real hardware | Record the results and choose supported approaches using the checks below |
| 2. Scrolling (done) | Columns, stacks, workspaces, focus, dialogs, fullscreen | Opening a window preserves other column widths; focus stays visible and layout tests pass |
| 3. Outputs (done) | Multiple monitors, scaling, animations, TOML configuration | Hotplug a mixed-scale monitor mid-animation without losing windows or focus; rebind a shortcut |
| 4. Overview (done) | Previews, dash, search, app grid, basic layer-shell | Find, launch, switch and close apps; display a test layer-shell surface |
| 5. Input (done) | Touchpad and touchscreen gestures, gamepad navigation, on-screen keyboard | Complete the overview actions with touch alone and separately with a controller; check input returns to apps |
| 6. Session (done) | Panels, secure locking, login session | Log in, reserve panel space, pass the lock checks below and log out cleanly |
| 7. Compatibility (done) | X11 apps and screen sharing | Run an X11 app, copy between it and a Wayland app, start and stop a portal-based screen share |
| 8. Daily use | Performance, stability, hardware testing | Meet the agreed performance targets and complete a normal workday including suspend/resume without a compositor crash |

If step 0 fails, revisit the Blood/C integration before building more. A compositor crash can
close every connected app. Test with disposable clients until the session is reliable.

### Step 1.5: decisions before building the shell

- **Previews:** [wlroots scene scaling](https://wlroots.pages.freedesktop.org/wlroots/wlr/types/wlr_scene.h.html)
  operates on buffers. Scale a terminal and a Firefox window with subsurfaces together, play
  video, and toggle between full size and previews. Check alignment, updates and frame times. Prefer live
  previews, then cached snapshots for inactive windows, then static thumbnails if needed.
- **Gamepads:** Test with Steam Input on and off, a game reading the controller directly, two
  controllers, held buttons across entry and exit, and unplugging during navigation. Check for
  duplicate Guide actions, input reaching the game and stuck buttons. If isolation fails, keep
  takeover opt-in and document the affected setups.
- **Hardware:** Start a standalone session on the Intel + NVIDIA machine. Verify display and
  input, switch away to another virtual terminal and back, then exit cleanly. Record which GPU
  drives each output and any issues hidden by nested testing.

### Protocol dependencies

- **Step 3:** Support `wp_viewporter` and `wp_fractional_scale_v1` for mixed-scale outputs.
- **Steps 4–5:** [wvkbd](https://github.com/jjsullivan5196/wvkbd) needs layer-shell and
  `virtual-keyboard-v1`. Restrict keyboard injection to trusted clients. Test typing into the
  compositor's search field and into an app. For automatic display in apps, connect
  `text-input-v3` to `input-method-v2`; keep a manual toggle. Verify controller-only search
  separately: if the keyboard lacks D-pad navigation, test using the stick as a pointer.
- **Step 6:** Use [ext-session-lock-v1](https://wayland.app/protocols/ext-session-lock-v1).
  Block normal client input and hide desktop content on every output before confirming lock.
  Kill the locker, attach a monitor and suspend/resume while locked. The desktop must stay
  hidden and locked throughout. Verify a trusted locker can recover the session.
- **Step 7:** [xwayland-satellite](https://github.com/Supreeeme/xwayland-satellite#wayland-protocols)
  requires `xdg-shell` and `wp_viewporter`. We own the X11 socket, set `DISPLAY`, and start it for the first X11 client.
  Test relative pointer and pointer constraints in a game. For sharing, choose a capture
  protocol supported by the desktop portal backend and verify the PipeWire stream.

## Testing and performance

From step 1, run `blood test` without a display and use C address and undefined-behaviour
sanitizers where supported. Exercise repeated client creation, destruction and stale commands.
As features land, generate random sequences of opens, closes, moves, resizes and monitor changes.
Check that every tiled window belongs to exactly one column, focus refers to a live window or
none, dimensions stay valid, and monitor removal preserves all windows.

Provisional targets for step 8, measured on real hardware:

- Measure scrolling and overview transitions with 20 windows. Aim for frame times within
  16.67 ms at 60 Hz and 8.33 ms at 120 Hz on supported displays. Animation duration should
  stay consistent across refresh rates.
- A static desktop should stop redrawing. Track damaged regions, cache text and skip off-screen
  content unless a visible preview needs it.
- Repeat open/close and overview cycles during a long session. Check for sustained growth in
  memory and GPU resource use after warm-up.

## Left out for now

General floating windows, blur, rounded corners, plugins, a settings app and a custom on-screen
keyboard.
