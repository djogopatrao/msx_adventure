#!/usr/bin/env bash
# Gera os dados e compila o cartucho (dist/adventure.rom, 32 KB) e o programa para o
# MSX-DOS 2 (dist/ADVENT.COM). "build.sh stub" gera o .COM sem rede, para os testes das regras.
# MSXGL_ROOT aponta para o checkout do MSXgl (https://github.com/djogopatrao/MSXgl).
set -euo pipefail
cd "$(dirname "$0")"
# Precisa do network/net_party, que por enquanto esta no branch rede-party.
MSXGL_ROOT=${MSXGL_ROOT:-$HOME/Documentos/MSXgl-rede}
if [[ ! -f "$MSXGL_ROOT/engine/src/network/net_party.c" ]]; then
    echo "MSXgl com network/net_party nao encontrado em $MSXGL_ROOT; defina MSXGL_ROOT." >&2
    exit 2
fi
NODE="$MSXGL_ROOT/tools/build/Node/node"
[[ -x "$NODE" ]] || NODE="$(command -v node)"

# Copia do Pletter: no checkout ele pode estar sem permissao de execucao
mkdir -p out/dos dist
install -m 755 "$MSXGL_ROOT/tools/compress/Pletter/pletter" out/pletter
python3 tools/gen_data.py out/pletter gen "$MSXGL_ROOT"
python3 tools/trim_net.py "$MSXGL_ROOT" gen


com() { # pasta em out/, arquivo final
    rm -f "out/$1/adventure.com"
    "$NODE" "$MSXGL_ROOT/engine/script/js/build.js" projname=adventure target=DOS2
    [[ -f "out/$1/adventure.com" ]] || { echo "O build nao gerou o .COM." >&2; exit 1; }
    python3 tools/check_map.py "$1"
    python3 tools/attach_assets.py "out/$1/adventure.com" "out/$1/adventure.map" gen/assets.bin "$2" "$MSXGL_ROOT/tools/sdcc/bin"
}

if [[ "${1:-}" == stub ]]; then     # para o tests/rede3.py; precisa do build normal antes
    mkdir -p out/stub
    ADV_LINK=stub com stub out/stub/ADVENT.COM
    exit
fi

rm -f out/adventure.rom
"$NODE" "$MSXGL_ROOT/engine/script/js/build.js" projname=adventure target=ROM_32K
[[ -f out/adventure.rom ]] || { echo "O build nao gerou a ROM." >&2; exit 1; }
if [[ "${1:-}" == rom ]]; then      # so o cartucho, para as fases do editor (tools/editor)
    python3 tools/check_map.py rom
    cp out/adventure.rom dist/adventure.rom
    exit
fi
com dos dist/ADVENT.COM
cp out/adventure.rom dist/adventure.rom
