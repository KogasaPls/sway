#!/usr/bin/env bash
# Run with build-run: compiles the real policy and drives an isolated headless sway.
set -euo pipefail
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
build=${SWAY_BUILD_DIR:-$repo/build}
sway_bin=${SWAY_BIN:-$build/sway/sway}
swaymsg_bin=$build/swaymsg/swaymsg
foot_bin=${FOOT_BIN:-/usr/bin/foot}
# Exit status 77 reports a skipped test to meson test.
for tool in "${CC:-cc}" pkg-config jq wlr-randr "$foot_bin"; do
	if ! command -v "$tool" > /dev/null; then
		printf 'SKIP: missing tool: %s\n' "$tool"
		exit 77
	fi
done
wlroots=$(jq -r '.[] | select(.type == "pkgconfig" and (.name | test("^wlroots-[0-9.]+$"))) | .name' \
	"$build/meson-info/intro-dependencies.json")
if [[ -z $wlroots ]]; then
	printf 'SKIP: the build in %s does not take wlroots from pkg-config\n' "$build"
	exit 77
fi
work=$(mktemp -d)
sway_pid=
clients=()
cleanup() {
	local pid
	for pid in "${clients[@]}"; do kill "$pid" 2>/dev/null || true; done
	if [[ -n $sway_pid ]]; then kill "$sway_pid" 2>/dev/null || true; fi
	for pid in "${clients[@]}"; do wait "$pid" 2>/dev/null || true; done
	if [[ -n $sway_pid ]]; then wait "$sway_pid" 2>/dev/null || true; fi
	rm -rf "$work"
}
trap cleanup EXIT

# Section GC isolates the actual policy function without mocking its logic or
# linking the compositor's main loop. Headers come from the configured build.
read -ra cflags <<< "$(pkg-config --cflags "$wlroots" pangocairo json-c libinput libdrm)"
read -ra ldflags <<< "$(pkg-config --libs "$wlroots" wayland-server libdrm)"
"${CC:-cc}" -std=c11 -D_POSIX_C_SOURCE=200809L -DWLR_USE_UNSTABLE \
	-ffunction-sections -fdata-sections -I"$repo/include" \
	-I"$build/include" -I"$build/protocols" "${cflags[@]}" \
	"$repo/tests/adaptive-sync-policy.c" "$repo/tests/adaptive-sync-config.c" \
	"$repo/sway/tree/output.c" "$repo/sway/tree/view.c" \
	"$repo/sway/commands/allow_adaptive_sync.c" "$repo/sway/commands.c" \
	"$repo/common/stringop.c" "$repo/common/log.c" "$repo/common/list.c" "$repo/common/util.c" \
	"${ldflags[@]}" -lm -Wl,--gc-sections -Wl,--wrap=apply_output_configs -o "$work/policy"
"$work/policy"

export XDG_RUNTIME_DIR=$work HOME=$work
unset SWAYSOCK WAYLAND_DISPLAY WAYLAND_SOCKET DISPLAY DBUS_SESSION_BUS_ADDRESS XDG_CONFIG_HOME
cat > "$work/config" <<'CONF'
xwayland disable
font monospace 10
focus_follows_mouse no
output * adaptive_sync auto
for_window [app_id="^vrr-rule$"] allow_adaptive_sync yes
CONF
WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=2 \
	WLR_LIBINPUT_NO_DEVICES=1 "$sway_bin" -c "$work/config" > "$work/sway.log" 2>&1 &
sway_pid=$!
sock=$work/sway-ipc.$(id -u).$sway_pid.sock
for ((i=0; i<100; i++)); do
	[[ -S $sock ]] && break
	sleep 0.05
done
if [[ ! -S $sock ]]; then cat "$work/sway.log"; exit 1; fi
for path in "$work"/wayland-*; do
	if [[ -S $path ]]; then export WAYLAND_DISPLAY=${path##*/}; break; fi
done
: "${WAYLAND_DISPLAY:?headless Wayland socket missing}"
ipc() { "$swaymsg_bin" -s "$sock" -r "$@"; }
command_ok() { ipc "$@" | jq -e 'length > 0 and all(.[]; .success)' > /dev/null; }
output_scale_is() {
	ipc -t get_outputs | jq -e --argjson scale "$1" \
		'any(.[]; .name == "HEADLESS-1" and .scale == $scale)' > /dev/null
}
view_is() {
	ipc -t get_tree | jq -e --arg app "$1" \
		"[.. | objects | select(.app_id? == \$app)] | length == 1 and (.[0] | $2)" > /dev/null
}
expect_view() {
	if ! view_is "$1" "$2"; then
		printf 'FAIL: %s\n' "$3" >&2
		exit 1
	fi
	printf 'PASS: %s\n' "$3"
}
expect_fullscreen_on() {
	ipc -t get_tree | jq -e --arg output "$1" '
		any(.nodes[]; .name == $output and
			any(.. | objects; .app_id == "vrr-rule" and .fullscreen_mode == 1
				and .allow_adaptive_sync == true))' > /dev/null
	printf 'PASS: opted-in view is fullscreen on %s\n' "$1"
}
new_window() {
	"$foot_bin" --app-id="$1" --title="$1" -e sleep 3600 > "$work/$1.log" 2>&1 &
	clients+=("$!")
	for ((i=0; i<100; i++)); do
		if view_is "$1" 'true'; then return; fi
		sleep 0.05
	done
	cat "$work/$1.log" >&2
	exit 1
}
rejected() {
	local result
	result=$(ipc "$1") || true
	if ! jq -e 'length > 0 and all(.[]; .success == false)' <<< "$result" > /dev/null; then
		printf 'FAIL: command should be rejected: %s\n' "$1" >&2
		exit 1
	fi
}

# A named manager head overrides even a rule keyed by make/model/serial.
identifier=$(ipc -t get_outputs | jq -r '.[] | select(.name == "HEADLESS-1") |
	[.make, .model, .serial] | map(. // "Unknown") | join(" ")')
command_ok "output \"$identifier\" scale 1"
wlr-randr --dryrun --output HEADLESS-1 --scale 2
output_scale_is 1
wlr-randr --output HEADLESS-1 --scale 2
output_scale_is 2
command_ok 'output HEADLESS-1 scale 1'
printf 'PASS: manager validation preserves the identifier rule and apply overrides it immediately\n'

command_ok 'focus output HEADLESS-1'
new_window vrr-plain
expect_view vrr-plain '.allow_adaptive_sync == false' 'new windows default to opting out'
command_ok '[app_id="^vrr-plain$"] fullscreen enable'
expect_view vrr-plain '.fullscreen_mode == 1 and .allow_adaptive_sync == false' \
	'fullscreen does not opt in'
command_ok '[app_id="^vrr-plain$"] allow_adaptive_sync yes'
expect_view vrr-plain '.allow_adaptive_sync == true' 'runtime opt-in on a fullscreen window'
for cmd in 'allow_adaptive_sync' 'allow_adaptive_sync invalid' 'allow_adaptive_sync yes extra'; do
	rejected "[app_id=\"^vrr-plain$\"] $cmd"
	expect_view vrr-plain '.allow_adaptive_sync == true' 'invalid input preserves the opt-in'
done
command_ok '[app_id="^vrr-plain$"] allow_adaptive_sync toggle'
expect_view vrr-plain '.allow_adaptive_sync == false' 'toggle revokes opt-in'
command_ok '[app_id="^vrr-plain$"] allow_adaptive_sync toggle'
expect_view vrr-plain '.allow_adaptive_sync == true' 'toggle restores opt-in'
command_ok '[app_id="^vrr-plain$"] allow_adaptive_sync no'
expect_view vrr-plain '.allow_adaptive_sync == false' 'explicit runtime opt-out'
command_ok '[app_id="^vrr-plain$"] fullscreen disable'
new_window vrr-rule
expect_view vrr-rule '.allow_adaptive_sync == true' 'for_window opts matching windows in'
expect_view vrr-plain '.allow_adaptive_sync == false' 'nonmatching windows stay opted out'
command_ok '[app_id="^vrr-rule$"] fullscreen enable'
expect_fullscreen_on HEADLESS-1
command_ok '[app_id="^vrr-rule$"] move to output HEADLESS-2'
expect_fullscreen_on HEADLESS-2
command_ok '[app_id="^vrr-rule$"] fullscreen disable'
command_ok '[app_id="^vrr-plain$"] focus; focus parent'
rejected 'allow_adaptive_sync yes'
expect_view vrr-plain '.allow_adaptive_sync == false' 'a parent cannot opt in its children'
echo 'for_window [app_id="^vrr-reload$"] allow_adaptive_sync yes' >> "$work/config"
command_ok 'reload'
for ((i=0; i<100; i++)); do
	ipc -t get_config | jq -e '.config | contains("vrr-reload")' >/dev/null && break
	sleep .05
done
expect_view vrr-rule '.allow_adaptive_sync == true' 'reload preserves the existing opt-in'
new_window vrr-reload
expect_view vrr-reload '.allow_adaptive_sync == true' 'reloaded rule opts in a new view'
new_window vrr-new
expect_view vrr-new '.allow_adaptive_sync == false' 'later windows remain opted out'
kill -0 "$sway_pid"
printf 'PASS: isolated compositor survived all opt-in commands\n'
