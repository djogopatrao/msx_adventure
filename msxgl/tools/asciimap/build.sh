#!/usr/bin/env bash
# Refaz o docs/map.txt a partir dos dados do jogo. Precisa do ../../build.sh antes, do gcc e do NumPy.
set -euo pipefail
cd "$(dirname "$0")/../.."
SRC="${MSXGL_ROOT:-$HOME/Documentos/MSXgl-rede}/engine/src"
[[ -f gen/layouts.c ]] || { echo "Rode o build.sh do jogo antes." >&2; exit 2; }
D=out/asciimap
mkdir -p $D
O=(-std=gnu17 -O2 -funsigned-char -w -Wno-pointer-sign -Wno-incompatible-pointer-types
   -DNET_USE_PICO=0 -DNET_USE_UNAPI=1 -DNET_USE_PORT=1 -DNETPARTY_PLAYERS=3 -DNETPARTY_ROOMS=6 -DNETPARTY_STATE_SIZE=96
   -DNETPARTY_QUEUE=8 -DADV_PC=1 -iquote pc/shim -iquote . -iquote pc -iquote "$SRC")
gcc "${O[@]}" -DADV_DOS=0 -c gen/data.c -o $D/data.o
gcc "${O[@]}" -DADV_DOS=1 -Dmain=Msx_Main -c adventure.c -o $D/adventure.o
gcc "${O[@]}" -DADV_DOS=1 -Dmain=Bots_Main -c pc/main.c -o $D/main.o
gcc "${O[@]}" -DADV_DOS=1 object.c room.c world.c netgame.c link_party.c bots.c "$SRC/network/net.c" "$SRC/network/net_party.c" \
    gen/layouts.c tools/asciimap/map.c pc/net_pc.c $D/main.o $D/adventure.o $D/data.o -o $D/map
(cd $D && ./map > map.txt)
python3 tools/asciimap/map.py
