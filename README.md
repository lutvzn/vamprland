# VampireLand

A scrolling Wayland compositor written in Blood. [PLAN.md](PLAN.md) has the design and roadmap.
Step 0 works: it runs nested, starts `foot`, resizes it and animates a bar under it.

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
build/vamprland                                  # or build/vamprland COMMAND, instead of foot
blood check && blood test                        # needs no display
test/nested.sh                                   # end to end, in a private X server
```

| Keys | Action |
|---|---|
| Alt+Return | Start another `foot` |
| Alt+R | Next width: one-third, one-half, two-thirds, full |
| Alt+Q | Close the focused window |
| Alt+Escape | Quit |

The keyboard layout comes from `XKB_DEFAULT_LAYOUT`. There is no pointer input until step 1.

After changing a type in `core/` or `input/` that C sees, update the header:

```sh
blood run vamprland.core.abi.main > build/abi.h && mv build/abi.h shim/abi.h
```

Blood refuses sanitizer flags in a manifest. To check the C code with them, set `BLOOD_CC` to a
script that runs `clang -fsanitize=address,undefined "$@"`.

## License

[GPL-3.0-only](LICENSE)
