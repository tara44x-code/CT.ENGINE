#!/usr/bin/env bash
# CT.ENGINE on Linux (Steam Proton, Steam Deck, Lutris, Heroic, plain Wine).
#
# Games and trainers on Linux are Windows programs running in a Wine "prefix". CT.ENGINE must run in the
# SAME prefix as the game, or it cannot see the game nor press the trainer's keys. This script does that.
#
#   ./ct-engine.sh 1234560                 Steam game by its App ID (Proton prefix of that game)
#   ./ct-engine.sh --prefix ~/Games/foo    any Wine prefix (Lutris, Heroic, Bottles, plain Wine)
#   ./ct-engine.sh --list                  Steam games that have a Proton prefix, with their App IDs
#
# CT.ENGINE.exe is looked for next to this script, then in the current folder; or give it with --exe PATH.
# Start the game first, then this script (or the other way round: CT.ENGINE can start the game itself).
set -u

die() { echo "ct-engine: $*" >&2; exit 1; }

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
exe=""
prefix=""
appid=""
list=0
while [ $# -gt 0 ]; do
    case "$1" in
        --exe) exe="${2:-}"; shift 2 ;;
        --prefix) prefix="${2:-}"; shift 2 ;;
        --list) list=1; shift ;;
        -h|--help) sed -n '2,13p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        [0-9]*) appid="$1"; shift ;;
        *) die "unknown argument: $1 (see --help)" ;;
    esac
done

# Steam library folders (normal install, Flatpak, Steam Deck), each holding steamapps/
steam_roots() {
    local r
    for r in "$HOME/.steam/steam" "$HOME/.local/share/Steam" "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam"; do
        [ -d "$r/steamapps" ] && echo "$r"
    done
}
steam_libraries() {
    local r vdf
    steam_roots | while IFS= read -r r; do
        echo "$r"
        vdf="$r/steamapps/libraryfolders.vdf"
        [ -f "$vdf" ] && grep -o '"path"[[:space:]]*"[^"]*"' "$vdf" | sed 's/.*"path"[[:space:]]*"\([^"]*\)"/\1/'
    done | awk '!seen[$0]++'
}

libs=()
while IFS= read -r l; do [ -n "$l" ] && libs+=("$l"); done < <(steam_libraries)  # paths may hold spaces

if [ "$list" = 1 ]; then
    found=0
    for lib in "${libs[@]}"; do
        for pfx in "$lib"/steamapps/compatdata/*/pfx; do
            [ -d "$pfx" ] || continue
            id="$(basename "$(dirname "$pfx")")"
            name="$(grep -h '"name"' "$lib/steamapps/appmanifest_$id.acf" 2>/dev/null | head -1 | sed 's/.*"name"[[:space:]]*"\([^"]*\)".*/\1/')"
            printf '%-10s %s\n' "$id" "${name:-?}"
            found=1
        done
    done
    [ "$found" = 1 ] || echo "no Proton prefixes found"
    exit 0
fi

if [ -z "$exe" ]; then
    for c in "$here/CT.ENGINE.exe" "$PWD/CT.ENGINE.exe"; do [ -f "$c" ] && exe="$c" && break; done
fi
[ -n "$exe" ] && [ -f "$exe" ] || die "CT.ENGINE.exe not found: put it next to this script or use --exe PATH"
exe="$(cd "$(dirname "$exe")" && pwd)/$(basename "$exe")"

if [ -n "$appid" ]; then
    # Steam: the game's own Proton prefix, run with Proton itself (same Wine, same wineserver as the game)
    if command -v protontricks-launch >/dev/null 2>&1; then
        echo "ct-engine: starting in the Proton prefix of $appid (protontricks-launch)"
        exec protontricks-launch --appid "$appid" "$exe"
    fi
    compat=""
    for lib in "${libs[@]}"; do
        [ -d "$lib/steamapps/compatdata/$appid/pfx" ] && compat="$lib/steamapps/compatdata/$appid" && break
    done
    [ -n "$compat" ] || die "no Proton prefix for App ID $appid (start the game once; --list shows the IDs)"
    # the Proton this game used is written in the prefix's config_info (first line = version, then paths)
    proton=""
    if [ -f "$compat/config_info" ]; then
        dir="$(sed -n '2,$p' "$compat/config_info" | grep -m1 '/files/' | sed 's#/files/.*##')"
        [ -n "$dir" ] && [ -x "$dir/proton" ] && proton="$dir/proton"
    fi
    if [ -z "$proton" ]; then
        for lib in "${libs[@]}"; do
            for p in "$lib"/steamapps/common/Proton*/proton; do [ -x "$p" ] && proton="$p"; done
        done
    fi
    [ -n "$proton" ] || die "Proton not found (install protontricks, or use --prefix with plain Wine)"
    root="$(steam_roots | head -n1)"
    echo "ct-engine: starting in $compat with $proton"
    export STEAM_COMPAT_DATA_PATH="$compat"
    export STEAM_COMPAT_CLIENT_INSTALL_PATH="${root:-$HOME/.steam/steam}"
    exec "$proton" run "$exe"
fi

if [ -n "$prefix" ]; then
    [ -d "$prefix" ] || die "prefix not found: $prefix"
    command -v "${WINE:-wine}" >/dev/null 2>&1 || die "wine not found (Lutris/Heroic: use the same Wine as the game, e.g. WINE=/path/to/wine)"
    echo "ct-engine: starting in $prefix"
    export WINEPREFIX="$prefix"
    exec "${WINE:-wine}" "$exe"
fi

die "give a Steam App ID or --prefix PATH (see --help)"
