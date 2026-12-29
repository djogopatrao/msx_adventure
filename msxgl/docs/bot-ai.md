# How the MSX Adventure bots think

The PC bots (`advbots`) join a network match like any other player. A bot does only what a person can do: it presses the arrow keys. The normal game code then moves its player, so walls, item weight and speed apply to it exactly as they do to you.

What makes it a good player is one idea, repeated several times a second: **work out how much it costs to reach every place on the map, then go to the most useful one.**

![The cycle of a bot](img/loop.png)

All the maps in this document were drawn from the output of the real bot code (`pc/brain.c`), run on the real game rooms.

## 1. Flooding the map

The bot starts from its own position and spreads outwards like water, one 4-pixel step at a time, in eight directions. For each position it reaches, it writes down the lowest cost of getting there. This method is known as Dijkstra's algorithm.

![Situation, flood and route](img/flood.png)

The flood doesn't stop at the edge of the screen. It goes through exits and open castle gates and covers all the rooms, so a single flood answers every question at once: how far is the trophy, the sword, my castle, each rival? In our tests a full decision took 4 to 8 ms on a PC.

This is a real route from the yellow castle to a trophy six rooms away:

![A route through seven rooms](img/journey.png)

The bot moves by the same rules as the game. It knows that another player blocks the way, that a bridge held by a rival can't be crossed, and that a dead dragon or an open mouth is solid.

## 2. Danger makes steps expensive

A step normally costs 2 points. Near something dangerous it costs much more, so the bot prefers a longer but safer route. Nothing is forbidden: if the only way is past a dragon, the bot takes it.

![Danger maps](img/danger.png)

| Danger | Reach | Extra cost at the centre | When it counts |
|---|---|---|---|
| Live dragon | 72 pixels | about 80 points per step | without the sword |
| Live dragon | 24 pixels | about 16 points per step | with the sword |
| Rival's sword | 64 pixels | about 120 points per step | always |
| Rival's magnet | 72 pixels | about 80 points per step | while carrying something |

The whole room with a dragon or a rival's sword also costs a little extra. Dead dragons, and dragons with someone in their belly, aren't counted as dangerous. While carrying something, the bot also avoids brushing against other loose items and the bat, because that can cost it what it holds.

In the same situation as above, a level 2 bot doesn't cross the room at all. It leaves on the left, comes back lower down, passes along the bottom edge, leaves on the right and returns beside the trophy: 70 steps instead of 29, but far from the dragon.

![The detour of a level 2 bot](img/detour.png)

## 3. Choosing a goal

With all the costs known, the bot asks these questions in order and stops at the first yes:

![The order of decisions](img/decision.png)

To avoid changing its mind all the time, it treats the goal it already has as one third cheaper.

### Who gets there first?

Bots of levels 2 and 3 also flood the map from each rival's position. That tells them who would win a race to the trophy. Below, the route to the trophy crosses eight rooms, at a cost of 481. With nobody else around, the bot walks past the sword and goes for it:

![Alone, it goes for the trophy](img/race_alone.png)

Now a rival (white) stands next to the trophy, at a cost of only 26. The race is lost, so the same bot picks up the sword instead, to take the trophy from whoever gets it:

![With a rival close to the trophy, it gets the sword](img/race_rival.png)

### When a rival has the trophy

- **With the sword**, it chases the carrier. If it can reach the carrier's castle gate first, it waits there instead.
- **With the magnet**, it gets close enough to pull the trophy away.
- **Empty-handed**, it goes for whichever is most convenient: the sword, the magnet, or the trophy itself, since touching a carried trophy makes it fall.

In this ambush the bot needs 154 points to reach the white castle's gate, and the carrier needs 366 to get home:

![The ambush at the gate](img/ambush.png)

Two more routes, around a dead dragon and towards a trophy in a rival's hands:

![Going around a body, and stealing the trophy](img/body_steal.png)

## 4. The three levels

| | Level 1 | Level 2 | Level 3 |
|---|---|---|---|
| Rethinks at least every | 24 steps (1.2 s) | 10 steps (0.5 s) | 4 steps (0.2 s) |
| Short random pauses | often | sometimes | never |
| Avoids danger | no | yes | yes |
| Uses the sword on purpose | no | yes | yes |
| Predicts rivals | no | yes | yes |
| When a rival has the trophy | wanders | hunts them | hunts them |

Times are for a 60 Hz match. Level 3 isn't smarter than level 2: it just reacts faster and never hesitates.

If a bot doesn't move for about ten steps, it walks in a random direction for a moment and then thinks again. This frees it from tight spots.

## 5. Limits

- **They see everything.** A bot uses the whole game state that every player's machine receives, so it knows where things are even in rooms it has never visited. A person only sees one screen.
- **They don't predict movement.** Dragons and rivals are treated as standing still until the next decision.
- **They don't use keys as dragon traps**, and they don't use the bridge.
- **They don't cooperate**, not even two bots on the same PC.

These are the natural next steps for smarter bots.

## Where it is in the code

| Part | Function in `pc/brain.c` |
|---|---|
| Movement rules | `Step` |
| Danger map | `FindDangers` |
| Flood | `Flood` |
| What can be reached | `Check` |
| Choice of goal | `Decide`, `Chase` |
| Levels, pauses, key presses | `Brain_Keys` |

The practice bots inside the MSX program (`bots.c`), used when there is no network, are much simpler: they walk to the centre of the room, pick a random exit, and ignore walls.
