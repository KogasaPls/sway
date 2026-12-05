# Adaptive sync and fullscreen damage tests

## Check adaptive sync without a session

After configuring Sway, run the policy test on its own.

```sh
build-run meson test -C build adaptive-sync-policy
```

Meson builds the test with the same wlroots dependency as Sway. The test
requires linker support for section garbage collection and symbol wrapping.
It runs without a compositor session, foot, jq or wlr-randr.

The C checks exercise the real auto-policy function and command, including
fullscreen visibility, default opt-out, session lock, repaints during pending
global fullscreen changes, idle frame delivery and unaffected outputs.
A simulated output backend drives rejection in both directions, retries failed
flips and checks the output manager's published head and serial across a
successful transition. The configuration checks cover
deferred automatic changes, explicit modes, pending modesets during validation,
and policy updates for two outputs with the same make, model, and serial. Linker
section garbage collection keeps unrelated compositor code out of the test.

## Run the full suite

```sh
build-run meson compile -C build
build-run meson test -C build
```

The two shell tests each start a private pixman/headless compositor with two
outputs. `adaptive-sync` checks output manager overrides, runtime commands,
movement, reload and IPC reporting. `fullscreen-damage` counts output commits
as a neighboring window moves. Meson builds its logger against the configured
wlroots. The logger requires a shared wlroots supplied through pkg-config.

Both scripts require foot and jq. The adaptive sync script also needs wlr-randr,
and the damage script needs awk. Meson reports a missing tool or an unsupported
logger setup as skipped (status 77). `FOOT_BIN` defaults to `/usr/bin/foot`
to avoid desktop launchers in `PATH`. The scripts use sway and swaymsg from
`SWAY_BUILD_DIR`, which Meson sets to the build directory. `SWAY_BIN` overrides
the compositor executable.

Headless outputs do not support physical VRR. Driver acceptance, monitor
transitions and playback smoothness require testing on real hardware.
