#!/bin/bash
# Starts Ultimate Trial. Saves and settings are in ~/.local/share/UTRecompiled
cd "$(dirname "$(readlink -f "$0")")"
config="${UT_CONFIG_DIR:-$HOME/.local/share/UTRecompiled}"
mkdir -p "$config"
unset LD_LIBRARY_PATH # use the system's libraries, not the ones Steam brings
# Steam can't see Wayland windows, so on a desktop it would give controllers their desktop layout (mouse and keys) during
# the game. This tells it to use the game's until the game closes, and Steam's own (769) while its overlay is open, which
# Steam's log says.
# Not for the overlay with mouse and keys, which Steam uses if no controller was on at the start: it only closes with the
# Steam button in the game's layout.
layout() { env -u LD_PRELOAD timeout 15 steam -ifrunning "steam://forceinputappid/$1" > /dev/null 2>&1; }
if [ "${SteamAppId:-0}" != 0 ] && [ -n "$WAYLAND_DISPLAY" ] && [ "$XDG_CURRENT_DESKTOP" != gamescope ] && command -v steam > /dev/null; then
    # 0 is Steam's own choice again, but only from the next time another window is used, so the layout from before comes first
    before=$(grep -ao "to window type: .*AppID [0-9]*" "$HOME/.local/share/Steam/logs/controller_ui.txt" 2> /dev/null | tail -n 1)
    before=${before##* }
    trap 'layout "${before:-413080}"; layout 0' EXIT
    trap 'kill "$game" 2> /dev/null; wait; exit' TERM INT HUP
    ./UTRecompiled > "$config/log.txt" 2>&1 &
    game=$!
    {
        layout "$SteamAppId"
        tail -n 0 -F --pid="$game" "$HOME/.local/share/Steam/logs/webhelper.txt" 2> /dev/null | while read -r line; do
            case $line in
                *gamepadoverlay_uid*"'SP Overlay': WasHidden 0"*) layout 769 ;;
                *gamepadoverlay_uid*"'SP Overlay': WasHidden 1"*) layout "$SteamAppId" ;;
            esac
        done
    } &
    wait "$game"
    wait # for the last change, before the layout is put back
    exit
fi
exec ./UTRecompiled > "$config/log.txt" 2>&1
