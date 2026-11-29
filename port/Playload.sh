#!/bin/bash
# Playload (Spiele als URL) – Starter im PortMaster-Stil fuer dArkOS/ArkOS (RGB30).
# Zeigt ein Menue aller Spiele in /roms/ports/playload/games (.js oder .txt mit Link).
# Select+Start: zurueck zum Menue bzw. beenden.

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}
if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi
source "$controlfolder/control.txt"
get_controls

GAMEDIR="/$directory/ports/playload"
cd "$GAMEDIR" || exit 1
chmod +x ./playload
export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
# PortMasters Mapping ordnet die Tasten schon nach Beschriftung zu (A = Ⓐ, B = Ⓑ).
# Bei vertauschten Tasten: export PLAYLOAD_SWAP_AB=1

./playload --fullscreen --games "$GAMEDIR/games" > "$GAMEDIR/log.txt" 2>&1

pm_finish
