#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs a command inside a private, invisible Wayland compositor and returns its exit status.
# Used to drive the real app without touching the desktop:
#
#   scripts/headless-run.sh build-app/src/app/lectern --drive tests/ui/smoke.qml --out /tmp/out
#
# The command gets a 1600x1000 screen and its own data, cache and config folders, so a run
# never reads or changes your library. Set LECTERN_HOME to a folder to keep those between runs.
# Needs sway (any wlroots compositor with a headless backend would do).
set -euo pipefail

if [[ $# -eq 0 ]]; then
    echo "usage: $0 command [arguments...]" >&2
    exit 2
fi
command -v sway >/dev/null || { echo "$0: sway is not installed" >&2; exit 2; }

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
home=${LECTERN_HOME:-$work/home}
mkdir -p "$home"/{data,cache,config}

printf '%q ' "$@" > "$work/command"
cat > "$work/run.sh" <<RUN
#!/usr/bin/env bash
export QT_QPA_PLATFORM=wayland QT_FORCE_STDERR_LOGGING=1
export XDG_DATA_HOME="$home/data" XDG_CACHE_HOME="$home/cache" XDG_CONFIG_HOME="$home/config"
unset DISPLAY
cd "$PWD"
timeout "${LECTERN_TIMEOUT:-180}" $(cat "$work/command") > "$work/log" 2>&1
echo \$? > "$work/status"
swaymsg exit >/dev/null 2>&1
RUN
chmod +x "$work/run.sh"

cat > "$work/config" <<CONFIG
output HEADLESS-1 resolution ${LECTERN_SCREEN:-1600x1000} position 0,0 scale ${LECTERN_SCALE:-1}
default_border none
default_floating_border none
focus_follows_mouse no
exec $work/run.sh
CONFIG

env -u DISPLAY -u WAYLAND_DISPLAY -u HYPRLAND_INSTANCE_SIGNATURE -u SWAYSOCK \
    WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 \
    sway -c "$work/config" > "$work/sway.log" 2>&1 || true

# Portal chatter says nothing about the app.
grep -v "qt.qpa.services: Failed to register with host portal" "$work/log" || true
if [[ ! -f "$work/status" ]]; then
    echo "$0: the compositor ended before the command did" >&2
    tail -5 "$work/sway.log" >&2
    exit 125
fi
exit "$(cat "$work/status")"
