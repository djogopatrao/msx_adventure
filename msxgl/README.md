# MSX Adventure em C (MSXgl)

Conversão do `adventur.asc` (msxbas2rom) para C com o [MSXgl](https://github.com/djogopatrao/MSXgl).
Usa os mesmos arquivos de dados da pasta de cima (CSV, telas, sprites e músicas).

## Compilar

    MSXGL_ROOT=/caminho/do/MSXgl ./build.sh

Precisa de Python 3 e de um checkout do MSXgl com o `network/net_party` (padrão:
`~/Documentos/MSXgl-rede`, branch `rede-party`).
Resultado:

- `dist/adventure.rom`: cartucho comum de 32 KB, MSX1 com 16 KB de RAM;
- `dist/ADVENT.COM`: programa para o MSX-DOS 2, com 16 KB livres de memória mapeada. ESC volta ao
  título e, no título, sai para o DOS. Só ele tem a partida em rede.

Os dois usam a tela 1 no MSX1 e a tela 4 no MSX2 em diante, com 8 sprites por linha em vez de 4.

No `.COM`, durante a interrupção a página 0 é o BIOS, e a página 1 poderá ser a ROM da rede. Por
isso a interrupção, o player, as músicas e as variáveis ficam acima de AA70h. O
`tools/check_map.py` confere isso no fim da compilação.

Telas, tiles, sprites e tabelas das fases vão compactados no fim do `.COM`. Antes de o jogo começar,
um carregador (`tools/attach_assets.py`) os copia para um segmento da memória mapeada, e `assets.c`
os lê pela página 1. Sobram uns 370 bytes para código abaixo de AA70h, e o arquivo está no tamanho máximo, com o
`CompileComplexity` alto do `project_config.js` (o build leva uns 40 s).

O linker inclui módulos inteiros, então `tools/trim_net.py` copia os de rede, de contas e do VDP do MSXgl para `gen/` sem as
funções que o jogo não chama; pela mesma razão, o título liga a tela 2 por conta própria.

O jogo anda a cada 3 interrupções. Quando sobra tempo, os sprites se movem também entre um passo e
outro (`ShowStep` e `Video_Flush`). Os dois programas ligam o turbo: R800 no turbo R, 5,37 MHz nos
Panasonic MSX2+, 8,06 MHz no SM-X e parentes, e `CHGCPU` nas placas que têm essa rotina. O `.COM` o desliga ao sair.

## Versão

O arquivo `VERSION` tem o número da versão: começa em 0 e sobe 1 cada vez que o jogo é testado num MSX de
verdade. Para mudar, edite o arquivo e rode `./build.sh` e `pc/build.sh`. O número aparece no menu principal do
`.COM` e no `advbots --help`.

Só entra numa sala quem tem a mesma versão do dono dela, seja um MSX ou o PC. Quem confere é o dono, em cada pedido
de entrada, também no de quem volta no meio da partida; o recusado lê OTHER GAME VERSION. O número vai no byte de
versão dos pacotes do `net_party` (2 + versão, posto por `tools/trim_net.py`). Os programas de antes de haver
versões também são recusados.

## Partida em rede (só no `.COM`)

Usa o `network/net_party` do MSXgl, que precisa de uma placa com UNAPI TCP/IP. Sem rede, a sala
criada recebe dois robôs (`bots.c`), para treinar.

- Quem cria a sala roda as regras (`world.c`). A cada passo recebe 6 bytes de cada convidado (sala,
  posição, direção, botão), se mudaram, e manda 74 bytes a cada um. Estados podem se perder; mensagens, não.
- A cor e o castelo de cada um são sorteados quando quem criou a sala começa a partida, com todos já nela. Quem cria a sala não tem cor fixa.
- Cada um começa na frente do seu castelo e entra nele sem chave; os outros precisam dela.
- O mapa é o do jogo 2 com as trocas de `g_NetMap` (`adventure.c`): dentro dos castelos branco e preto há só uma câmara
  vazia; há uma sala nova (8, a R do `docs/map.txt`) entre a frente do castelo preto e a 13; e o labirinto que ficava atrás
  do castelo preto liga a 8 à 23 (N), perto do branco. Os lados dele levam a salas diferentes conforme a altura
  (`Room_Next`), e `PatchMap` abre e fecha as passagens (`room.c`). O jogo de um jogador não muda.
- Taça no próprio castelo: 1 ponto, e ela reaparece numa sala neutra. Todas as 21 salas fora dos castelos têm a
  mesma chance; só a taça pode aparecer na R e no labirinto (c, d, e, f). O placar mostra taças (TR),
  medalhas (M), jogadores (KI) e dragões mortos (DR), que desempatam nessa ordem.
- Há quatro medalhas por partida, cada uma só para o primeiro que a conseguir: FREE RIDE, passear na barriga de um dragão levado
  pelo morcego; OUTSOURCED, o morcego levar a taça ao seu castelo; MAGNET, levar para casa a taça que puxou com o ímã, se
  ninguém mais a pegou no caminho; SLAYER, matar os três dragões.
- Só a espada na mão de alguém mata; encostar em quem a carrega, não. Os mortos renascem em 5 s no castelo, protegidos por 2 s.
- Ímã na mão puxa quem carrega algo; depois de 1 s por perto, o objeto cai. A taça solta na sala vem
  até a mão, e os outros objetos soltos acompanham quem leva o ímã.
- Encostar na taça que outro leva a derruba. Nenhum dos dois a pega antes de se afastar dela, e quem
  acabou de pegá-la tem 1 s sem que a derrubem.
- O que se carrega pesa (`WEIGHTS`, em `netgame.h`): a taça tira 20% da velocidade, a ponte 12%, a
  espada e o ímã 8%, as chaves nada.
- O que cai, menos a ponte, fica onde estava o jogador: ao lado dele poderia ser dentro de uma parede.
- Um jogador não atravessa o outro. Cada MSX barra o seu, e o dono da sala recusa o que a rede atrasar.
- Cada dragão é atraído pela sua chave: amarelo, verde e vermelho pelas chaves amarela, branca e preta.
  No chão, ele vai até ela, mesmo da sala ao lado ou para dentro de um castelo aberto, dá voltas em
  torno dela e ataca quem chegar a 56 pontos (`GUARD_RANGE`). Quem a leva na mão vira a presa. Depois
  de um minuto em volta dela, ele se cansa e a esquece por 15 s.
- A taça atrai os três dragões, vale mais do que as chaves, e dela não se cansam. Em volta do mesmo
  objeto, ficam a distâncias iguais.
- Ponte na mão de um jogador barra os outros.
- O dragão que encosta em alguém abre a boca e a fecha em 0,5 s (o vermelho, em 0,3), comendo quem ainda estiver
  nela. Dentro da boca se anda a metade da velocidade.
- Quem é comido passeia na barriga do dragão, e a tela o acompanha, até renascer. Nesse tempo o dragão não
  morde. Quem morre vê sobre o jogo a contagem para renascer, na cor do próprio jogador.
- O morcego leva também dragões, vivos ou mortos. Nas garras dele o dragão não anda, mas morde quem encostar. Com alguém na
  barriga, os dois vão juntos, e todos leem "TAKES A FREE RIDE!".
- Quando ninguém toca na taça ou no ímã por 60 s, o morcego vai direto até lá, atravessando paredes, e o leva (primeiro a taça).
  Só não entra num castelo fechado.
- O corpo de um dragão morto barra os jogadores até ele voltar. De um vivo, só a boca aberta barra; quem está
  nela pode sair para qualquer lado.
- Dragão morto volta em 40 s, onde morreu, piscando nos últimos 10. Dois ou três na mesma sala
  cercam o jogador, em círculo ou em quadrado, e atacam juntos.
- O painel e os menus usam letras de 4x7, duas por tile (`panel.c`), feitas da fonte Mini1 do MSXgl, de Guillaume "Aoineko" Blanchard, CC BY-SA.
- Os últimos 10 segundos aparecem em números grandes sobre o jogo (dois sprites, desenhados com a letra do painel).
- Os nomes no painel têm a cor do jogador ou do dragão. No MSX1 não: na tela 1, cada 8 tiles dividem uma cor.
- TAB escreve para todos (as setas continuam andando), ENTER manda. ESC e Y saem.
- Quem sai não volta à mesma partida. Quem perde a rede ou reinicia o MSX volta, com o placar.

## Jogar com o PC

Para testar com um MSX só. Compile com `./build.sh && pc/build.sh` (precisa do gcc).

    dist/advbots                    # dois robôs entram na sala que o MSX criar
    dist/advbots --host             # o PC cria a sala "PC" e joga; o MSX entra nela
    dist/advbots --host --bots 2    # o mesmo, com mais um robô
    pc/openmsx_lan.py               # o openMSX, com janela, como mais um MSX da rede

[docs/bot-ai.md](docs/bot-ai.md) (e `.pdf`) explica como os robôs decidem. Eles só sabem o que uma pessoa saberia: a própria sala, onde viram cada
objeto pela última vez e as mensagens; `tools/botdoc/build.sh` refaz as figuras e o PDF,
e `tools/botdoc/build.sh pdf`, só o PDF.

[docs/map.txt](docs/map.txt) é o mapa da partida em letras: o mundo, uma letra por sala; a distância de cada sala aos
três castelos; e cada sala, uma letra por bloco. `tools/asciimap/build.sh` o refaz e confere com o jogo.

`--level 1` a `3` muda a força dos robôs; `--help` mostra o resto. O robô é o próprio código do jogo
compilado para o PC (`pc/shim` faz as vezes do MSX): só as teclas são decididas por `pc/brain.c`, que
procura o caminho mais barato no mapa todo, longe dos dragões e da espada dos outros.

O firewall do PC costuma barrar a descoberta das salas. Há duas saídas:

- `--msx ENDEREÇO` (nos dois programas), com o endereço do MSX: não é preciso mudar o firewall
- ou liberar as portas UDP 60736 a 60751 para a rede local

O `openmsx_lan.py` usa o módulo WiFi simulado do `tools/nettest` do MSXgl. Precisa do clone do firmware
`yamanooto-rede` (`PICOVERSE`) e do BIOS `pc/ESP8266.rom` (MSX-SM/WiFi, em
github.com/ducasp/MSX-Development), que não vai para o git.
Teste: `tests/rede_pc.py --test robos|dono|versao [--machine msx1|msx2|msx2p|tr] [--as-msx]`. O `versao` precisa de robôs de
outra versão: `ADV_PC_FLAGS=-DPARTY_VERSION=99 ADV_PC_OUT=out/pc/advbots_other pc/build.sh`.

## Editor de fases

Abra `tools/editor/index.html` no navegador (não precisa de servidor). À esquerda fica o mapa: arraste as salas, dê dois
cliques num lugar vazio para criar uma, clique no `+` entre duas vizinhas para uni-las (`=` as separa) ou arraste a bolinha
de um lado até outra sala, mesmo longe. No meio fica a sala: paredes, cor, labirinto invisível, castelo e, para cada lado, a
sala a que ele leva. À direita ficam as conferências e os objetos: escolha um, clique na sala para pô-lo e mude a cor;
`New item…` desenha um item novo, que toma o lugar de um dos itens do jogo e funciona como ele.

O editor confere bloco a bloco se cada abertura encontra outra na sala vizinha; clique no aviso para ver onde está o erro.
`New from…` começa de um mapa que já existe. O que os limites do jogo fixam: a partida começa na sala 1, a taça ganha na
sala 0, são até 32 salas e quatro castelos (um por chave). A chave e a fechadura verdes só existem nas fases do editor.

    tools/editor/build_level.py fase.json   # out/levels/NOME/adventure.rom; a fase entra no lugar do jogo 1
    tests/editor.py                         # desenha uma fase, compila e joga até ganhar
    tools/editor/make_data.py               # refaz o data.js, se os mapas ou desenhos do jogo mudarem

Só no cartucho e para um jogador: o `.COM` já está no tamanho máximo. A compilação é feita numa cópia; o jogo não muda.

## Arquivos

- `adventure.c`: entrada, jogador, portas, portais e troca de fase
- `object.c`: colisão, exibição e troca de sala dos objetos; dragões, morcego e ímã
- `room.c`: desenho das salas, labirinto invisível, pontinhos e conquistas
- `video.c`, `sound.c`: VDP (telas 1 e 4) e Arkos Tracker (AKM)
- `system_msx.c`: diferenças entre cartucho e DOS, interrupção e saída
- `netgame.c`: partida em rede: jogador deste MSX, pacotes e tela; `world.c`: regras, no dono da sala
- `menu.c`, `panel.c`: menus, salas e resultado; tempo, placar, acontecimentos e conversa
- `link.h`: o que o jogo precisa da rede; `link_party.c`: pelo MSXgl; `link_stub.c`: só para testes
- `assets.c`: dados na memória mapeada
- `tools/gen_data.py`: gera `gen/` a partir dos dados originais
- `tests/compara.py`: compara com a ROM original

Os comentários "BASIC nnnn" apontam para as linhas do `adventur.asc`.

## Teste

    tests/compara.py [--seeds 0-47] [--show]
    tests/compara.py --port-machine Philips_NMS_8250                       # tela 4
    tests/compara.py --com --port-machine Philips_NMS_8250 --ext msxdos2   # .COM

Roda `../adventur.rom` e o porte no openMSX com as mesmas teclas e compara, a cada passo do jogo,
sprites, tela, cores, jogador e objetos. Precisa de uma máquina com BASIC (padrão: Gradiente
Expert). As exceções aceitas estão comentadas no próprio arquivo.

    ./build.sh stub     # .COM sem rede, para o teste seguinte
    tests/rede3.py --ext msxdos2 [--machines M,M,M] [--delay Q] [--loss P] [--only NOME] [--shots DIR]

Roda a partida em rede em três MSX emulados, faz o papel da rede (com atraso e perda, se pedidos) e
confere as regras. `--only dono` (o dono sai), `--only sorteio` (o dono no castelo preto), `--only lugares` (onde a taça nasce) e `--only treino` (robôs) rodam sozinhos. Máquinas sem memória mapeada precisam
também de `--ext ram512k`.

    tests/turbo_smx.py      # liga e desliga os 8,06 MHz do SM-X, com as portas dele imitadas

    PICOVERSE=PASTA tests/rede_unapi.py --bios ESP8266.rom [--test partida|queda|sozinho|perfil]
                                        [--machines msx1,msx2,msx2p,tr] [--net good|lan|mixed|bad]

Roda o `dist/ADVENT.COM` de verdade, com o BIOS UNAPI do SM-X e um módulo WiFi simulado pelos testes
do MSXgl (`tools/nettest`). `perfil` mostra onde o dono da sala gasta o tempo.

## Backlog

- Modo V9968, com mais sprites por linha.
- Objetos dentro de paredes. A taça e o ímã o morcego tira de lá depois de um minuto; as chaves, a espada e
  a ponte ainda podem ficar presas.
- Ponte da G para a D: posta na parte de baixo da G, passaria para a D. As saídas já se ligam nos dados (G ao sul,
  D ao norte), mas há parede dos dois lados: falta garantir a chegada na D. Encurtaria muito o caminho do castelo preto ao sul.
- Taça em lugares onde só se chega com o ímã ou a ponte, para que sejam mais usados. O morcego hoje a tira de lá depois
  de um minuto, e os robôs não sabem usar a ponte para isso.
- Ponto invisível: aparece às vezes, com aviso no painel ou um ícone. Quem o pega fica invencível por um tempo e
  mata jogadores e dragões só de passar por eles. Pode aparecer para ajudar quem está em último.
- Quatro jogadores, com um castelo novo.
- Modo de equipes, com jogadores agindo em conjunto.

## Diferenças para o original

- Velocidade constante de 3 interrupções por passo; o original atrasa quando há muito na tela.
- Afinação: o MSXgl usa o clock do MSX, e o player do msxbas2rom soa cerca de 1% mais agudo.
- O cursor não some por um passo ao entrar nos labirintos, o labirinto invisível não deixa
  sobras quando o jogador é carregado, e o último pontinho é apagado.
- O portal escondido, vindo do jogo 3, não sorteia mais os objetos da tela inicial (a taça podia
  cair no castelo e vencer na hora).
- O título diz "Powered by MSXgl"; a arte original em `title/` não muda.
- Um sprite na linha 208 não esconde mais as camadas seguintes.
- Pegar o morcego de mãos vazias não grava mais fora dos vetores (linha 2190, `OM<>1`).
