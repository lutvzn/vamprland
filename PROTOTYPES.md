# Step 1.5 results

Measured in December 2026 with wlroots 0.20.2. [PLAN.md](PLAN.md) has the questions these answer.

| Question | Decision | Still open |
|---|---|---|
| Previews | Live, scaled copies of every surface | Slow with many busy windows; fix in step 4 |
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
elsewhere. The likely cause, not confirmed: the copy holds on to a client's shared-memory buffer, so
wlroots uploads the whole window on every update instead of the changed part. Step 4 should limit how
often previews that are not selected update, or use snapshots for them. A headless output has no real
vertical sync, so measure again on a display.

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
