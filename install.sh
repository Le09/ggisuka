#!/bin/sh
# Isuka controls mod -- Linux / Steam Deck installer.
#   ./install.sh               install into the Steam copy of Guilty Gear Isuka
#   ./install.sh --uninstall   remove it
#   ./install.sh /path/to/GUILTY\ GEAR\ ISUKA   use that folder
set -eu

here=$(cd "$(dirname "$0")" && pwd)
uninstall=0
game=""
for arg in "$@"; do
    case "$arg" in
        --uninstall) uninstall=1 ;;
        -h|--help) sed -n '2,5p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) game=$arg ;;
    esac
done

find_game() {
    for steam in "$HOME/.local/share/Steam" "$HOME/.steam/steam" \
                 "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam"; do
        vdf="$steam/steamapps/libraryfolders.vdf"
        libs="$steam"
        [ -f "$vdf" ] && libs="$libs
$(sed -n 's/^[[:space:]]*"path"[[:space:]]*"\(.*\)"/\1/p' "$vdf")"
        printf '%s\n' "$libs" | while IFS= read -r lib; do
            dir="$lib/steamapps/common/GUILTY GEAR ISUKA"
            if [ -f "$dir/ggdx.exe" ]; then
                printf '%s\n' "$dir"
                return 0
            fi
        done
    done | head -n 1
}

[ -n "$game" ] || game=$(find_game)
if [ -z "$game" ] || [ ! -f "$game/ggdx.exe" ]; then
    echo "Couldn't find Guilty Gear Isuka (ggdx.exe)."
    echo "In Steam: right-click the game > Manage > Browse local files, then run:"
    echo "  ./install.sh \"/path/to/GUILTY GEAR ISUKA\""
    exit 1
fi
echo "Game folder: $game"

if [ "$uninstall" = 1 ]; then
    rm -f "$game/dinput8.dll" "$game/isuka_mapper.exe"
    echo "Removed. Also clear the game's Launch Options in Steam."
    echo "(isuka_mod.ini and isuka_mod.log are kept; delete them if you like.)"
    exit 0
fi

cp "$here/dinput8.dll" "$here/isuka_mapper.exe" "$game/"
[ -f "$game/isuka_mod.ini" ] || cp "$here/isuka_mod.ini.example" "$game/isuka_mod.ini"
echo "Installed."
echo
echo "Last step, in Steam: right-click Guilty Gear Isuka > Properties > General >"
echo "Launch Options, and paste:"
echo
echo '    WINEDLLOVERRIDES="dinput8=n,b" %command%'
echo
echo "Then start the game and press F10 to set up your buttons."
