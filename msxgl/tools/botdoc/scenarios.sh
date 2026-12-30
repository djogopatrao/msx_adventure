#!/usr/bin/env bash
# "obj": onde o robo viu o objeto pela ultima vez, se nao esta na sala dele.
# As situacoes desenhadas no docs/bot-ai.md, para o lab.c: obj id sala x y, player lugar sala x y objeto
cd "$(dirname "$0")/../../out/botdoc"
clear='obj 0 31 20 20
obj 1 31 30 20
obj 2 31 40 20
obj 3 31 50 20
obj 4 31 60 20
obj 5 31 70 20
obj 6 31 80 60
obj 7 31 20 80
obj 8 31 40 80
obj 9 31 60 80
obj 10 31 90 80
view 0 0
view 1 0
view 2 0
gone 1
gone 2
level 2'
{
echo world
# A inundacao: labirinto
echo "$clear"; echo "player 0 18 112 96 -1"; echo "obj 5 18 8 144"; echo "decide flood"
echo "$clear"; echo "player 0 26 80 40 -1"; echo "obj 5 26 80 100"; echo "decide rival"
# B perigo
for l in 1 2; do echo "$clear"; echo "level $l"; echo "player 0 2 20 92 -1"; echo "obj 5 2 136 88"; echo "obj 7 2 76 72"; echo "decide dragon$l"; done
echo "$clear"; echo "obj 3 2 28 92"; echo "player 0 2 20 92 3"; echo "obj 5 2 136 88"; echo "obj 7 2 76 72"; echo "decide armed"
# D corpo e boca
echo "$clear"; echo "view 0 3"; echo "player 0 2 20 92 -1"; echo "obj 5 2 136 88"; echo "obj 7 2 76 72"; echo "decide dead"
# C volta ao mundo
echo "$clear"; echo "player 0 1 76 164 -1"; echo "obj 5 12 76 60"; echo "decide world"
echo "$clear"; echo "player 0 1 76 164 -1"; echo "obj 5 19 76 100"; echo "decide world2"
echo "$clear"; echo "player 0 1 76 164 -1"; echo "obj 5 24 76 100"; echo "decide world3"
# E corrida
for r in 0 1; do echo "$clear"; echo "player 0 3 8 32 -1"; echo "obj 5 26 80 100"; echo "obj 3 2 80 92"; [ $r = 1 ] && echo "player 1 3 152 100 -1"; echo "decide race$r"; done
# F emboscada
echo "$clear"; echo "obj 5 24 84 92"; echo "player 1 24 76 92 5"; echo "obj 3 23 88 92"; echo "player 0 23 80 92 3"; echo "decide gate"
echo "$clear"; echo "obj 5 2 84 92"; echo "player 1 2 76 92 5"; echo "obj 4 2 20 40"; echo "player 0 2 20 140 -1"; echo "decide chase"
} | ./lab 2>/dev/null | grep -v "^room\|^obj"
