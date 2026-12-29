#!/usr/bin/env bash
# Refaz as figuras do docs/bot-ai.md com o codigo atual dos robos, e o PDF. "build.sh pdf": so o PDF.
# Precisa do ../../build.sh antes, do gcc, do Python com Pillow e NumPy, e do Chromium.
set -euo pipefail
cd "$(dirname "$0")/../.."
if [[ "${1:-}" != pdf ]]; then
    SRC="${MSXGL_ROOT:-$HOME/Documentos/MSXgl-rede}/engine/src"
    [[ -f gen/layouts.c ]] || { echo "Rode o build.sh do jogo antes." >&2; exit 2; }
    D=out/botdoc
    mkdir -p $D docs/img
    O=(-std=gnu17 -O2 -funsigned-char -w -Wno-pointer-sign -Wno-incompatible-pointer-types
       -DNET_USE_PICO=0 -DNET_USE_UNAPI=1 -DNET_USE_PORT=1 -DNETPARTY_PLAYERS=3 -DNETPARTY_ROOMS=6 -DNETPARTY_STATE_SIZE=96
       -DNETPARTY_QUEUE=8 -DADV_PC=1 -iquote pc/shim -iquote . -iquote pc -iquote "$SRC")
    gcc "${O[@]}" -DADV_DOS=0 -c gen/data.c -o $D/data.o
    gcc "${O[@]}" -DADV_DOS=1 -Dmain=Msx_Main -c adventure.c -o $D/adventure.o
    gcc "${O[@]}" -DADV_DOS=1 -Dmain=Bots_Main -c pc/main.c -o $D/main.o
    gcc "${O[@]}" -DADV_DOS=1 object.c room.c world.c netgame.c link_party.c bots.c "$SRC/network/net.c" "$SRC/network/net_party.c" \
        gen/layouts.c tools/botdoc/lab.c pc/net_pc.c $D/main.o $D/adventure.o $D/data.o -o $D/lab
    bash tools/botdoc/scenarios.sh
    python3 tools/botdoc/maps.py
    python3 tools/botdoc/diagrams.py
fi
python3 tools/botdoc/pdf.py
echo "docs/bot-ai.pdf pronto"
