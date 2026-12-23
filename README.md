# VampireLand

A scrolling Wayland compositor written in Blood. [PLAN.md](PLAN.md) has the design and roadmap.
It runs nested in another compositor, or from a text console as its own session. Windows sit in columns on an
endless strip, which scrolls to the focused one. Columns can stack windows, and workspaces appear as
you need them.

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
| Alt+F | Fullscreen |
| Alt+O | Overview of the open windows; press again or click a window to leave |
| Alt+Escape | Quit |
| Ctrl+Alt+F1–F12 | Switch virtual terminal, when not nested |

The keyboard layout comes from `XKB_DEFAULT_LAYOUT`. Click a window to focus it.

Controllers are ignored unless `VAMPRLAND_GAMEPAD` is `guide` or `select+start`, the buttons that open
the overview. [PROTOTYPES.md](PROTOTYPES.md) says which games that can disturb.

After changing a type in `core/` or `input/` that C sees, update the header:

```sh
blood run vamprland.core.abi.main > build/abi.h && mv build/abi.h shim/abi.h
```

Blood refuses sanitizer flags in a manifest. To check the C code with them, set `BLOOD_CC` to a
script that runs `clang -fsanitize=address,undefined "$@"`.

## License

[GPL-3.0-only](LICENSE)
