# Adaptive sync opt-in checks

Configure and build sway first, then run from the source checkout:

```sh
build-run meson compile -C build
build-run tests/adaptive-sync.sh
```

Requires a C compiler and linker with section garbage collection, pkg-config,
wlroots development headers, wlr-randr, foot, and jq. When the compiler,
pkg-config, wlr-randr, foot, or jq is missing, the script prints
`SKIP: missing tool: NAME` and exits with status 77. It reads the wlroots
pkg-config module from the build configuration and exits with status 77 when the
build does not take wlroots from pkg-config. It runs the swaymsg of the build
directory. `SWAY_BUILD_DIR`, `SWAY_BIN`, `FOOT_BIN`, and `CC` can override the
configured build, compositor, terminal, and compiler executable. `FOOT_BIN`
defaults to `/usr/bin/foot`, because the first `foot` in `PATH` can be a
desktop-session launcher that cannot start in the test's private runtime directory.

The C checks exercise the real auto-policy function and command, including
fullscreen visibility, default opt-out, session lock, global fullscreen, idle
frame delivery and unaffected outputs. A simulated output backend drives rejection
in both directions, retries failed flips, and checks the output manager's published
head and serial across a successful transition. The configuration checks cover
deferred automatic changes, explicit modes, pending modesets during validation,
and policy updates for two outputs with the same make, model, and serial. Linker
section garbage collection keeps unrelated compositor code out of the test.

The IPC checks start a private pixman/headless compositor with two outputs.
They cover output manager validation and application over monitor identifier rules,
runtime changes, parent containers, movement, reload, and IPC permission reporting.
The test compositor and its clients use a private Wayland socket.

Headless outputs do not support physical VRR. These tests establish policy and
command behavior, not driver acceptance, monitor transitions, or hitch-free
playback on real hardware.

## Meson

`build-run meson test -C build` runs `adaptive-sync.sh` and `fullscreen-damage.sh`
against the sway and swaymsg of that build directory, and reports a script that
exits with status 77 as skipped. `FOOT_BIN` and `CC` in the environment of
`meson test` reach the scripts.
