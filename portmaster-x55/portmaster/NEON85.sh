#!/bin/bash
# PortMaster launcher script for NEON85 — X55 Desk Clock (Powkiddy X55 / ROCKNIX)
# Hoàn toàn khép kín trong thư mục ports/neon85/, không lưu cấu hình hay cache ra hệ thống.

ORIG_XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$ORIG_XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$ORIG_XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi

source "$controlfolder/control.txt"
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"

get_controls

GAMEDIR="/$directory/ports/neon85"
CONFDIR="$GAMEDIR/conf"
mkdir -p "$CONFDIR" "$CONFDIR/cache/mesa" "$CONFDIR/xdg_config" "$CONFDIR/xdg_data" "$CONFDIR/xdg_state"

cd "$GAMEDIR" || exit 1

# Ép toàn bộ HOME, XDG và cache shader GPU (Mesa/Panfrost) nằm gọn trong thư mục cài đặt app
export HOME="$CONFDIR"
export XDG_CONFIG_HOME="$CONFDIR/xdg_config"
export XDG_DATA_HOME="$CONFDIR/xdg_data"
export XDG_STATE_HOME="$CONFDIR/xdg_state"
export XDG_CACHE_HOME="$CONFDIR/cache"
export MESA_SHADER_CACHE_DIR="$CONFDIR/cache/mesa"
export MESA_GLSL_CACHE_DIR="$CONFDIR/cache/mesa"

export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
export SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-wayland}
export LD_LIBRARY_PATH="$GAMEDIR/libs:$LD_LIBRARY_PATH"

$ESUDO chmod 755 "$GAMEDIR/neon85"

./neon85 > "$GAMEDIR/log.txt" 2>&1

unset LD_LIBRARY_PATH
printf "\033c" > /dev/tty0 2>/dev/null || true
