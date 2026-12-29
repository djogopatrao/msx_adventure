#!/usr/bin/env bash
# Compila os robos (dist/advbots) com o proprio codigo do jogo. Precisa do gcc e do ../build.sh antes.
set -euo pipefail
cd "$(dirname "$0")/.."
MSXGL_ROOT=${MSXGL_ROOT:-$HOME/Documentos/MSXgl-rede}
SRC="$MSXGL_ROOT/engine/src"
[[ -f gen/layouts.c ]] || { echo "Rode o build.sh do jogo antes." >&2; exit 2; }
mkdir -p out/pc dist
OUT=${ADV_PC_OUT:-dist/advbots}
O=(-std=gnu17 -O2 -g -funsigned-char -Wall -Wno-pointer-sign -Wno-unknown-pragmas -Wno-unused-function -Wno-comment -Wno-unused-value -Wno-incompatible-pointer-types
   -DNET_USE_PICO=0 -DNET_USE_UNAPI=1 -DNET_USE_PORT=1 -DNETPARTY_PLAYERS=3 -DNETPARTY_ROOMS=6 -DNETPARTY_STATE_SIZE=96
   -DNETPARTY_QUEUE=8 -iquote pc/shim -iquote . -iquote "$SRC")
gcc "${O[@]}" -DADV_DOS=0 -c gen/data.c -o out/pc/data.o
gcc "${O[@]}" -DADV_DOS=1 -DADV_PC=1 -Dmain=Msx_Main -c adventure.c -o out/pc/adventure.o
gcc "${O[@]}" ${ADV_PC_FLAGS:-} -DADV_DOS=1 -DADV_PC=1 object.c room.c world.c netgame.c link_party.c bots.c \
    "$SRC/network/net.c" gen/net_party_pc.c gen/layouts.c pc/main.c pc/brain.c pc/net_pc.c \
    out/pc/adventure.o out/pc/data.o -o "$OUT"
echo "$OUT pronto"
