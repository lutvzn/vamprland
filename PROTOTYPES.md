# Results on hardware and in virtual machines

Measured in December 2026 with wlroots 0.20.2. [PLAN.md](PLAN.md) has the questions these answer. Unless
it says otherwise, a section is about step 1.5.

| Question | Decision | Still open |
|---|---|---|
| Previews | Live, scaled copies of every surface | Nothing; the pauses with busy windows are gone since step 4 |
| Controllers | Take over only when asked to (`gamepad` in the configuration) | Steam Input, real controllers, real games |
| Standalone session | Works in a virtual machine and on an Intel + NVIDIA laptop | External monitors |

## Previews

Alt+O shows them. Each surface of a window, subsurfaces included, gets a second scene buffer that
shares the client's buffer and is scaled by the GPU. Both edges of each copy are rounded, so
neighbours touch.

- **Alignment:** no gaps or offsets seen between the title bar and contents of `foot`, or in Firefox.
- **Updates:** a video in Firefox keeps playing in its preview.

Frame times, on a headless 2560×1440 output at 120 Hz (8.33 ms a frame) for 3 seconds each. One
window is Firefox playing a 60 fps video, one is a terminal printing 20 times a second. "Busy" means
that the other 18 terminals print 10 times a second.

| GPU | Windows | Overview | Time between frames, median / 99% | GPU time, median / 99% |
|---|---|---|---|---|
| Intel | 2 | closed | 8.4 / 10.0 ms | 1.0 / 2.5 ms |
| Intel | 2 | open | 8.5 / 10.5 ms | 1.8 / 3.3 ms |
| Intel | 20, 18 idle | closed | 8.4 / 8.8 ms | 0.9 / 1.4 ms |
| Intel | 20, 18 idle | open | 8.6 / 10.5 ms | 0.9 / 2.0 ms |
| Intel | 20, 18 busy | closed | 8.5 / 10.4 ms | 1.0 / 2.8 ms |
| Intel | 20, 18 busy | open | 8.6 / **42 ms** | 0.7 / 9.2 ms |
| NVIDIA | 2 | closed | 8.8 / 19.5 ms | not available |
| NVIDIA | 2 | open | 8.3 / 20.4 ms | not available |
| NVIDIA | 20, 18 idle | closed | 8.8 / 12.3 ms | not available |
| NVIDIA | 20, 18 idle | open | 8.4 / 20.4 ms | not available |
| NVIDIA | 20, 18 busy | closed | 8.8 / 17.6 ms | not available |
| NVIDIA | 20, 18 busy | open | 8.3 / **85 ms** | not available |

The compositor's own work per frame stayed under 3 ms, so the pauses with busy windows come from
elsewhere: all the uploads of new window contents came at once.

Since step 4, only the selected window draws with every frame. The others get a turn ten times a second,
at most two per frame. With 19 terminals, 18 of them printing 10 times a second and one 60 times, for 4
seconds each:

| GPU | Overview | Time between frames, median / 99% / longest |
|---|---|---|
| Intel | closed | 8.4 / 14.6 / 18.2 ms |
| Intel | open, all updates at once | 8.4 / 44.4 / 49.3 ms |
| Intel | open, in turns | 8.6 / 14.5 / 18.2 ms |
| NVIDIA | closed | 8.5 / 18.6 / 22.7 ms |
| NVIDIA | open, all updates at once | 8.4 / 59.0 / 105.3 ms |
| NVIDIA | open, in turns | 9.3 / 19.2 / 21.3 ms |

A headless output has no real vertical sync, so measure again on a display.

## Controllers

`gamepad = "guide"` opens the overview with Guide, and `"select+start"` with that chord. While
the overview is open, its controller is taken over with `EVIOCGRAB`. That starts and ends only while
nothing is held, so a game sees every release that belongs to a press it saw.

Tested in a virtual machine with virtual controllers, and a script that reads them as a game would:

| Check | Result |
|---|---|
| Navigation while the overview is open | Does not reach an evdev reader |
| Buttons and sticks held on the way in or out | None get stuck |
| Two controllers | The one that opened the overview owns it; the other still reaches its game |
| Unplugging the owner in the middle of a press | The next controller to navigate takes over |
| A second device with the ID of Steam's virtual controller | Guide acts once |
| Switching to another virtual terminal | The controller is released there, and taken over again on return |
| A reader of `/dev/hidraw*` | **Still sees everything** |

The last row is why this is opt-in: `EVIOCGRAB` does not cover hidraw. Affected setups are programs
that read controllers through it, which SDL and Steam do for some models, such as PlayStation ones.
There, navigating the overview also acts in the game.

Not tested: Steam Input on or off (only the device ID was imitated), a real game, a real controller.
Keep takeover opt-in until they are.

## Standalone session

In a virtual machine with one virtual display, on DRM, libinput and logind: the display and keyboard
work, Ctrl+Alt+F2 and back keeps the windows and input, and Alt+Escape exits with status 0.

Nested testing had hidden one bug: switching to another virtual terminal removes every output, and
losing the last output used to end the session. Windows now wait for an output to return.

### Intel + NVIDIA laptop

Run on 23 December 2026 from a plain text console, with no external monitor connected. The session
started, opened several terminals, and gave up the screen when switching to another virtual terminal.

| GPU | Role | Outputs |
|---|---|---|
| Intel (i915) | Renders everything | eDP-1, the laptop screen, at 1920×1080 and 165 Hz; HDMI-A-1, DP-1 and DP-2, all unused |
| NVIDIA (nvidia-drm) | Opened as a second GPU | HDMI-A-2, unused |

Told to stop while in the background, it closed its windows, removed its socket and did not crash.

In a second run, returning from the other terminal brought the windows and input back, and
Alt+Escape quit.

Not tested: a monitor on each GPU. Step 3 added multiple monitors, but was only tested nested.

Nested testing and the virtual machine had both hidden that the console matters. kmscon, which some
systems run instead of a plain console, draws to the screen itself, and its logins run on a pseudo-terminal instead of the console.
`run.sh` detects that and says how to get a plain console. It saves the log to `build/session.log`.

## Input (step 5)

Tested in a virtual machine with a virtual touchscreen, touchpad and Xbox controller, with and without
sanitizers. Each did everything alone: open the overview, start an app from the grid, search with an on-screen
keyboard, switch, move and close windows, and leave. Afterwards the app got touches and the game got buttons
again.

- A third finger cancels the touch that an app already saw.
- The controller types with the right stick as a pointer, as on-screen keyboards rarely support a D-pad.
- The on-screen keyboard was a stand-in with the same protocols. **wvkbd itself is untested**, as Fedora does
  not package it.
- X and Y are those of an Xbox controller. Others may report them the other way round.
- Real touchscreens, touchpads and controllers are untested.

## Locking and logging in (step 6)

Tested in a virtual machine with swaylock, a session under systemd, and sanitizers:

| Check | Result |
|---|---|
| Keys, shortcuts, touches, swipes and a controller while locked | Nothing reaches apps or the desktop |
| Kill the locker | Black, then a new locker after a second; the desktop never shows |
| Another program tries to take over at that moment | Refused; only a locker that vamprland started can |
| Attach a monitor while locked (nested) | The locker covers it; the desktop never shows |
| Suspend and resume every device while locked | The locker comes back and unlocks |
| Wrong and right password | Stays locked, unlocks |
| Log in with a panel and an app, log out | Services start and stop, and no process is left |

After a full sleep, the virtual graphics card lost its contents and stayed black, with errors from its driver.
So **real suspend on the laptop is untested**, as are login screens and Waybar.

## X11 apps, games and screen sharing (step 7)

| Check | Result |
|---|---|
| Copy between an X11 and a Wayland app (nested) | Works in both directions |
| Kill the X11 server (nested) | The next X11 app starts a new one |
| Raw mouse movement, SDL on Wayland and on X11 (virtual machine) | 3000 of 3000 pixels arrive, far past the edge |
| Keep the pointer in a window, change the focus, let go | It stays, and is free again |
| Share the screen through the portal | The stream follows the screen, shows the lock screen when locked, stops and starts again |
| A client inside a security context, as Flatpak uses | Cannot see the capture, panel or lock protocols |

xwayland-satellite cannot use a connection that we hand it in `WAYLAND_SOCKET`: Xwayland inherits the variable
and connects to us instead.

**Sharing often stalls in the virtual machine**: in about 4 of 5 attempts, the GStreamer test client gets one
frame and then the portal runs out of buffers. Sway 1.12 does the same there, so it is not specific to
vamprland, but the cause is unknown. Sharing from a real browser is untested, and so is a real game.

## Performance (step 8)

20 terminals, 19 of them printing 10 times a second and one 60 times, on a headless 1920x1080 output at
120 Hz. CPU time per frame, from the frame event to the end of the commit, with the median / 99% / longest:

| | Intel | NVIDIA |
|---|---|---|
| Windows updating | 0.4 / 0.8 / 1.0 ms | 0.6 / 1.8 / 5.7 ms |
| Scrolling through all of them | 1.8 / 2.8 / 5.0 ms | 2.3 / 7.4 / 11.5 ms |
| Opening and closing the overview | 0.7 / 5.5 / 12.3 ms | 0.7 / 6.6 / 18.5 ms |
| Overview open | 0.8 / 1.2 / 4.5 ms | 0.7 / 2.1 / 5.7 ms |

On Intel, which drives the laptop's own screen, the GPU needs at most 6.8 ms. One frame of about 1,850 missed
8.33 ms: the first time that the overview opened. On NVIDIA a few frames did, and up to 5 in a run missed
16.67 ms, mostly while taking in new content from the terminals. Its GPU times could not be read.

Opening the overview used to cost 9 to 12 ms every time, and 30 ms the first time. It listed all desktop entries,
loaded the font, and had the scene work out what is visible after each of a hundred changes.

- **Idle**: 20 still windows cause no frames and no CPU use in 5 seconds.
- **Growth**: 160 overview changes and 160 windows opened and closed leave memory, GPU memory (Intel) and open
  files where they were.

Still to do: the same on a real display, and **a normal workday with suspend and resume**.
