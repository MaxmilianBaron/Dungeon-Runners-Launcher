#!/bin/bash
set -eu
export DISPLAY=:7 WINEPREFIX=/root/.wine
export WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d;d3d9=b;d3dx9_31,d3dx9_40=n,b"
if [ "${DR_WORLD3D_RENDERER:-0}" = "1" ] && [ -f /runtime/world3d/device.bin ]; then
    export WINEDLLOVERRIDES="${WINEDLLOVERRIDES/d3d9=b/d3d9=n,b}"
fi
export WINEDEBUG=-all,err+all
export WINELOADER=/usr/local/bin/aardvark-wine WINESERVER=/usr/local/bin/aardvark-wineserver
trap '/usr/local/bin/aardvark-wineserver -k >/dev/null 2>&1 || true; /usr/local/bin/aardvark-wineserver -w >/dev/null 2>&1 || true' EXIT
cd /root/game
/usr/local/bin/aardvark-wine /runtime/scripts/AardvarkInput.exe
