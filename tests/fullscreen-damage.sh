#!/usr/bin/env bash
# Run with build-run. SWAY_BUILD_DIR and SWAY_BIN choose a different build or compositor.
# Disjoint headless outputs isolate transaction damage from fractional edge damage.
set -euo pipefail
tests=$(cd "$(dirname "$0")" && pwd)
build=${SWAY_BUILD_DIR:-$tests/../build}
sway_bin=${SWAY_BIN:-"$build/sway/sway"}
swaymsg_bin=$build/swaymsg/swaymsg
foot_bin=${FOOT_BIN:-/usr/bin/foot}
# Exit status 77 reports a skipped test to meson test.
for tool in "${CC:-cc}" pkg-config jq awk "$foot_bin"; do
	if ! command -v "$tool" > /dev/null; then
		printf 'SKIP: missing tool: %s\n' "$tool"
		exit 77
	fi
done
# LD_PRELOAD can replace wlr_output_commit_state only in a shared wlroots.
wlroots=$(jq -r '.[] | select(.type == "pkgconfig" and (.name | test("^wlroots-[0-9.]+$"))) | .name' \
	"$build/meson-info/intro-dependencies.json")
if [[ -z $wlroots ]]; then
	printf 'SKIP: the build in %s does not take wlroots from pkg-config\n' "$build"
	exit 77
fi
runtime=$(mktemp -d)
host=
clients=()
cleanup() {
	for pid in "${clients[@]}"; do kill "$pid" 2>/dev/null || true; done
	if [[ -n $host ]]; then kill "$host" 2>/dev/null || true; wait "$host" 2>/dev/null || true; fi
	for pid in "${clients[@]}"; do wait "$pid" 2>/dev/null || true; done
	rm -rf "$runtime"
}
trap cleanup EXIT
read -ra flags <<< "$(pkg-config --cflags --libs "$wlroots" pixman-1)"
"${CC:-cc}" -shared -fPIC "$tests/fullscreen-damage.c" -o "$runtime/log.so" "${flags[@]}" -ldl
export XDG_RUNTIME_DIR=$runtime HOME=$runtime WAYLAND_DISPLAY=wayland-1
unset SWAYSOCK WAYLAND_SOCKET DISPLAY DBUS_SESSION_BUS_ADDRESS XDG_CONFIG_HOME
cat > "$runtime/config" <<'CONF'
xwayland disable
output HEADLESS-1 mode 960x540 pos 0 0 scale 1.5
output HEADLESS-2 mode 640x360 pos 680 0 scale 1
default_border none
default_floating_border none
workspace 1 output HEADLESS-1
workspace 2 output HEADLESS-2
CONF
WLR_RENDERER=pixman WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=2 \
	WLR_LIBINPUT_NO_DEVICES=1 LD_PRELOAD="$runtime/log.so" \
	"$sway_bin" -c "$runtime/config" >>"$runtime/log" 2>&1 &
host=$!
export SWAYSOCK="$runtime/sway-ipc.$(id -u).$host.sock"
for ((i=0; i<100; i++)); do [[ -S $SWAYSOCK ]] && break; kill -0 "$host"; sleep .05; done
cmd() { "$swaymsg_bin" -q "$1"; }
open_window() {
	local app=$1
	shift
	"$foot_bin" --app-id="$app" -o cursor.blink=no "$@" 2>"$runtime/$app.log" &
	clients+=("$!")
	for ((i=0; i<100; i++)); do
		if "$swaymsg_bin" -r -t get_tree | jq -e --arg app "$app" \
				'any(..|objects; .app_id == $app)' >/dev/null; then
			return
		fi
		sleep .05
	done
	return 1
}
expect_quiet() {
	local mode=$1 expected_neighbor=$2
	sleep .3
	# A hidden subtree would also be quiet. First make the fullscreen
	# client draw and require a commit on the output displaying it.
	local start
	start=$(wc -l <"$runtime/log")
	printf '%s\n' "$mode" >&"$content"
	for ((i=0; i<60; i++)); do
		awk -v start="$start" 'NR>start && /committed damage HEADLESS-1$/ {seen=1}
			END {exit !seen}' "$runtime/log" && break
		sleep .05
	done
	if ((i == 60)); then
		echo "FAIL: $mode fullscreen content did not repaint" >&2
		exit 1
	fi
	sleep .3
	start=$(wc -l <"$runtime/log")
	for ((i=0; i<8; i++)); do
		cmd "[app_id=neighbor] move position $((50 + i%2*20)) 40"
		sleep .1
	done
	awk -v start="$start" -v mode="$mode" -v expected="$expected_neighbor" '
		NR>start && /committed damage HEADLESS-1$/ {target++}
		NR>start && /committed damage HEADLESS-2$/ {neighbor++}
		END {
			printf "%s: %d fullscreen, %d neighbor commits\n",mode,target,neighbor
			exit !(target==0 && neighbor==expected)
		}' "$runtime/log"
}
cmd 'workspace 1'
mkfifo "$runtime/content"
exec {content}<>"$runtime/content"
open_window target cat "$runtime/content"
cmd '[app_id=target] fullscreen enable'
cmd 'workspace 2'
open_window neighbor sleep 120
cmd '[app_id=neighbor] floating enable, resize set 200 100, move position 70 40'
expect_quiet tiled 8
cmd '[app_id=target] fullscreen disable, floating enable, fullscreen enable'
expect_quiet floating 8
cmd '[app_id=target] fullscreen disable, floating disable, fullscreen enable global'
expect_quiet global 0

# The fullscreen view may be nested in a floating split.
cmd '[app_id=target] fullscreen disable, focus, splith'
open_window sibling sleep 120
cmd '[app_id=target] focus; focus parent; floating enable'
"$swaymsg_bin" -rt get_tree | jq -e 'any(..|objects; .type=="floating_con" and
	([..|objects|.app_id? // empty] | sort) == ["sibling","target"])' >/dev/null
cmd '[app_id=target] fullscreen enable'
expect_quiet floating-split-child 8
cmd '[app_id=target] fullscreen disable, layout tabbed; [app_id=sibling] focus'
cmd '[app_id=target] fullscreen enable'
expect_quiet tabbed-child 8
cmd '[app_id=target] fullscreen disable, layout splith, fullscreen enable global'
expect_quiet global-floating-split-child 0

# A hidden scratchpad group can be fullscreen without owning a workspace.
cmd '[app_id=target] fullscreen disable, focus; focus parent; mark hidden-group; move scratchpad'
cmd '[con_mark=hidden-group] fullscreen enable global'
expect_quiet global-scratchpad-group 0
cmd '[con_mark=hidden-group] fullscreen disable'
