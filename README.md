# BOTW-Multiplayer

Breath of the Wild with other people, in an emulator: a server, and a mod that joins it. Version 0.5.0.
Made for versions 1.0.0, 1.6.0, 1.8.1, 1.8.2 and 1.9.0 of the game.

-   The other players are in your world as Link, in the clothes and with the weapons they have, moving as they do, with their name and their hearts above.
-   **One world**: what someone takes, breaks or kills is gone for all, enemies nearby move for all as in the game of one of them, and what is dropped can be taken by anyone.
    Treasure chests are opened for all; whether all get what is in them is a setting.
-   **Help each other up**: who loses the last heart near a friend lies there for half a minute, and gets up again if the friend comes.
-   Enemies have more life when several players are near them.
-   **Everyone has their own progress** otherwise: quests, shrines, hearts. If the server wants it, shrines and towers found by one are on everyone's map.
-   **The same time of day, the same weather and the same blood moon** for all.
-   Players can see where the others are, be shown the way to one, and go there at once.
-   Players can hurt each other, if the server allows it. Teams are possible.
-   A console in the game (D-Pad down and A) that skips cutscenes and shows text at once.
-   Everyone plays with their own save, or the server keeps the saves, with a password for each player.
-   The server can be extended with plugins: hide and seek, a hunt for points, teams, your own rules. The [ServerSDK](ServerSDK/README.md) is in this repository.

It is the plain game: the randomizer and this can't run together.

**Closed source.** Nothing in here is to be passed on.

| Path | What |
|---|---|
| `shared/` | `protocol.hpp`: what client and server say to each other, both are built from it. `text.hpp`: small helpers for texts. `sha256.hpp`: the login. `sockets.hpp`: the network of Windows and Linux |
| `client/` | The client for any mod. `network_switch.cpp` is the network in the game, `network_pc.cpp` the one in the tests |
| `mod/` | The mod: join screen, console, other players, time, weather, blood moons and going to each other (`together`), helping up (`help`), shrines and towers (`discoveries`), what plugins show (`addons`), shared chests and world (`shared_world`, with `enemies`, `loose` for things that lie around, and `news` for what waits for the game), players against each other (`fights`), saves of the server. `item_names.inc` is made by `tools/gen_item_names.py` |
| `server/` | The server, in C++, for Windows and Linux: `together` is time, weather and rules, `party` hearts, helping up, discoveries and what plugins show. `linux/SETUP.md`: how to run it on a Linux machine |
| `ServerSDK/` | What a plugin for the server needs: `plugin.h`, three examples, a script that builds one, and how it is done |
| `tests/` | `net_test`: the real client against the real server. `mod_test`: the mod's saves, `shared_world_test`: its shared world, both with an imitated game. All at once, on GitHub too (without the mod) |
| `tools/` | What makes files of the mod from the game's own. The game's files themselves are not in here |

## Building and testing

```powershell
py -3.12 -I build.py           # build\server (program and plugins) and build\mod\exefs
py -3.12 -I build.py linux     # build\BOTW-Multiplayer-Server-linux-x86_64.tar.gz and -arm64.tar.gz
py -3.12 -I build.py sdk       # build\BOTW-Multiplayer-ServerSDK.zip, for those who write plugins
py -3.12 -I build.py dev       # build\dev\exefs, steered by a file, for tests. Never give it to anyone
py -3.12 -I tests\run.py       # must end with ALL OK
```

Needs Python 3.12 and Visual C++; `linux` needs zig instead, which uv fetches by itself; the mod also devkitA64 and BOTW-ModdingSDK in the folder next to this one (or where `BOTW_MODDING_SDK` says), at the commit `build.py` names or a later one.

## Playing

1.  Start `BOTW-Multiplayer-Server.exe`. It makes `server.cfg`, `plugins\` and, if it keeps saves, `players\` next to itself, `chests.txt` once a chest is opened, and `found.txt` once a shrine or tower is found.
2.  Put `build\mod\exefs` into a folder of its own in `load\01007EF00011E000`. **Switch off any other mod with a `subsdk9`, such as the randomizer**: only one can run.
    A mod and a server of different versions may not fit together; the join screen says so then. 0.5.0 can't join 0.4.0, or the other way round, nor can 0.5.0-beta.2 join 0.5.0-beta.1.
3.  Start the game. Before the title a screen asks for address, port and name. "Play alone" is the game as ever.

`sd:/BOTW Multiplayer/connect.txt` keeps what was typed there. `join=always` joins without asking. `password=` is used if a player writes it there; the mod never does.
Spaces before and after a value don't count, so a password that begins or ends with one has to be typed in the game.

**The console**: hold D-Pad down and press A. It has *Skip cutscenes* (Off, On, All: also the three the game never lets one skip), *Instant text* and *Text goes on by itself*, which stops
where there is something to choose. All are off at first, are only for this player, and are kept in `settings.txt` next to `connect.txt`. It also shows what the server allows, and who is here, how far away and in which direction.

R goes to the list of players: X shows the way to one, with a mark in the picture and the distance above, until it is pressed again; A takes Link there. That works within the same place:
from outside to a shrine, or the other way round, one has to walk in or out. Not to somebody who is in the air. **Somebody who climbs is taken for standing**: whoever goes there falls.

## server.cfg

| Setting | Usual value | |
|---|---|---|
| `Name` | My BOTW server | |
| `Address` | 127.0.0.1 | Only this PC. `0.0.0.0` lets everyone in who can reach it |
| `Port` | 26190 | TCP |
| `MaxPlayers` | 16 | Up to 64. Each player sees the 16 nearest others |
| `AllowClientSaves` | true | See below |
| `SharedProgression` | false | What the others get from a chest someone opens. See below |
| `SharedWorld` | true | Items, enemies and things that break are the same for all. See below |
| `TougherEnemies` | 50 | With `SharedWorld`: by how many percent each further player near an enemy adds to its life, up to 200. 0: as in the game |
| `PvP` | true | Players can hurt each other |
| `FriendlyFire` | false | With `PvP`: players of the same team can hurt each other, too. Teams are made by plugins |
| `PvPSlowTime` | false | With `PvP`: whether there is flurry rush, and slow time for the bow in the air, while another player is within 60 m |
| `NameTags` | true | The names above the players' heads |
| `FindPlayers` | true | The console shows where the others are, however far away |
| `WarpToPlayers` | true | With `FindPlayers`: players can go to each other at once |
| `SharedTime` | true | The same time of day for all. See below |
| `SharedWeather` | true | The same weather for all who are in one part of the world. See below |
| `SharedBloodMoon` | true | With `SharedTime`: a blood moon for one is one for all. See below |
| `HelpUp` | true | Friends can help each other up. See below |
| `SharedDiscoveries` | false | Shrines and towers one player finds are there for all. See below |

A server that was there before gets the new settings added to its file with these values.

**Chests**: whoever opens one opens it for everyone, those who join later included.

-   `SharedProgression = false`: only the one who opened it gets what is in it. For all others it is open and empty.
-   `SharedProgression = true`: everyone gets it, with a line on the screen. Who has no room for it finds the chest closed until they do.
-   Never shared: small keys of shrines, everyone needs their own. Without `SharedProgression` neither are the maracas (a quest) and the Thunder Helm (`Obj_Armor_115_Head`).
-   **With `AllowClientSaves = true` this goes into the players' own saves.** A chest someone else has emptied stays empty there, also when they play alone later.
-   The server keeps them in `chests.txt`: chest, what was in it, who opened it. Delete the file (while the server is off) to begin anew; delete a line for one chest.
-   Others see it when the opener closes the box that tells what was in it. An opened chest is gone when one comes back to that place: the game does that by itself.
-   Two at the same chest: the server says who was first. The other finds it empty. One whose content isn't shared stays closed and full for the other.

**`SharedWorld`**:

-   Weapons and items that lie in the world, pots, crates, barrels and ore: once someone has taken or broken one, it is gone for all, also where they haven't been yet.
-   Enemies: one of the players nearby has them in their game, the others see them there: place, animation, hearts. Who hits one has it from then on. A dead one is dead for all, and leaves
    its things once, for all.
-   What a player drops from the inventory, puts down or throws can be taken by anyone, a weapon with the hits it has left. It lies there for 20 minutes, and at most 300 things lie around on the whole server: whoever drops very much pushes out their own first.
-   The server forgets what is gone at a blood moon (`SharedBloodMoon`), after 168 minutes, and when it ends. **What is gone is also gone in the save of everyone who was there**, until their own blood moon.
-   Taluses and Moldugas: everyone sees their own move, but their life is the same for all, and so is their end.
-   With `TougherEnemies` an enemy has half as much life again (50 percent) for each further player within 100 m. It goes up and down with them until somebody hits it; from
    then on it only goes down. Weapons and armour are as ever. **The life bar stays full until only the usual life is left**, and goes down from there.
-   Not shared: the bosses of the story, enemies that appear at random at night, animals except insects.
-   Two who take the same thing within the time of their connection may both get it. With chests that is rare: the mod asks the server first, but opens the chest
    all the same if there is no answer within 1.5 seconds, or no connection. Better twice than never.

**`HelpUp`**: who loses the last heart while a friend is within 80 m doesn't die, but crouches there with "You are down", for up to 30 seconds. A friend who stands next to them (2.5 m) for 3 seconds
helps them up, with three hearts. The others get a line that says where to go, and a red mark. Nothing more can kill who is down, and they can't do anything but give up: hold B.
If no friend is left near who still stands, it is over after 3 seconds. Friends are all players, or with teams those of one's own. It doesn't work after a blow by another player. A fairy or Mipha's Grace comes first, as ever.

**`SharedDiscoveries`**: a shrine that one player comes to is marked on everyone's map, and a tower that one activates uncovers its region for all, also for who joins later (`found.txt`; delete it, while
the server is off, to begin anew). It is told once, and **goes into everyone's own save.** The mark of a shrine only shows where it is: to go there at once, one has to have been there. It begins
with the first tower of the story, which everyone does alone. What a player had found before they joined isn't told to the others:
only what is found while playing on the server counts.

**`PvP`**: a third of the weapon's power, less a third of the armour's, a quarter heart at least; a shield held towards the attacker stops it. Swords, spears and arrows count, bombs and runes don't.

**`SharedTime`**: the server's clock runs as fast as the game's, and begins at 8:00 when the server starts. Every player's clock follows it. Whoever waits at a fire or sleeps in a bed does it
for all: the others get a line on the screen, and their night passes as if they had waited, too. During talks and cutscenes a clock stays as the game wants it, and at the
beginning of a new game, on the Great Plateau, the game itself doesn't let it get later than 11:00. **The time is saved with everyone's own save.**

**`SharedBloodMoon`**: as soon as there will be a blood moon in one player's game, all have one at the next midnight, and what was gone for all is back. Then none for three days of the game. Without it each
game has its own. Who is still on the Great Plateau at the beginning of the story gets none, as in the game.

**`SharedWeather`**: the game rolls dice for each of its 20 climates. The player who came into one first decides for all others there; when they leave it,
it is whoever of the others joined the server first. Who is in another climate has other weather.

**`AllowClientSaves = true`**: everyone uses the saves of their own game, whatever is in them. The server keeps nothing, and there are no passwords.

**`AllowClientSaves = false`**: the server keeps the saves. At the first time a player chooses a password; from then on the name is theirs. The game gets all its save files from the
server and sends back what it writes. The player's own saves are neither read nor written.

-   They are in `players\<name>+\`: `account.txt` and `save\`. To let someone choose a new password, delete their `account.txt`; the save stays.
-   While playing, the files are in `sd:/BOTW Multiplayer/session/`. If the server is away, saves are sent when it is back. The mod tries to
    get in again for as long as that can help, also when the server is full by then; if it gives up, it says that nothing is saved any more. **If the game is closed before that, the
    server doesn't have them**; that session's folder is left alone until the next but one.
-   The password itself never crosses the network, and what the server has on its disk isn't enough to log in. **But nothing is encrypted**: whoever can listen on the way can try out
    passwords against a login they have heard, and whoever has heard a player's first login and a later one can log in as them. Over the internet use a VPN (WireGuard, Tailscale), and
    in any case a password that is used nowhere else.
-   Five wrong passwords from one address: it has to wait a minute.
-   The server keeps up to 32 MB for each player, about three times what the game has room for.
-   If a save can't be read, because a file is open elsewhere or damaged, the player isn't let in and the server says so. Else they would begin with nothing, and write over what there is.

The server doesn't check for cheating. A plugin can: see `moved`, `saving` and `kick`.

## Plugins of the server

A DLL (on Linux a `.so`) in `plugins\`. Its settings are in `plugins\<its name>\config.cfg`, apart from the server's and from other plugins'; missing ones are added there with their usual
value. It runs inside the server: only use ones you trust. How to write one, and what it can do, is in [`ServerSDK`](ServerSDK/README.md); `HideAndSeek` and `Hunt` there are whole games.

## State (27 Dec 2026)

**New in 0.5.0, seen in Eden**: two games, 1.9.0 with 1.6.0 and 1.8.2 with 1.0.0, and a third player who is only a program. A script played both. Only 1.9.0 with 1.6.0 where it says so.

-   Hearts next to names. One helped up by the other, in both directions and all four versions; given up with B; the time over; both down at once; a deadly blow by a player (1.9.0 with 1.6.0).
-   Marks of shrines, regions of towers and their messages; one's own told to the others.
-   A blood moon that spread to the other game: the red night, the scene at midnight; and a dead enemy that was back in both games and could be killed again (1.9.0 with 1.6.0).
-   Enemies with more life: a Talus with 600 instead of 300 for three players, the same life in both after a blow (1.9.0 with 1.6.0).
-   Items from a plugin and a countdown in all four, `Hunt` with its board in 1.9.0 with 1.6.0.

**Seen in Eden**, two games and the server on one PC:

-   Each sees the other as Link with the same clothes, weapon, shield and bow, with the name above: standing, running, crouching, opening a chest, sword, bow, shield. A change of clothes
    arrives, too. After loading a save the other is there again. Up to eight Links side by side in one game, in different clothes (a test without the network).
-   A chest opened by one opens in front of the other, with its content or without it, also for who joins later or loads an older save.
-   Joining with and without password; a save made in the game arriving at the server and being loaded from there; the server ending and coming back (0.1.0, not looked at again since).
-   A new game, begun by both at once, through the opening until Link can walk.
-   0.3.0: an axe, a spear, pots, a barrel and crates taken or broken by one and gone for the other; Bokoblins at the same place with the same animation in both games, passing from one player
    to the other, dead for both; a weapon and an ore dropped by one and taken by the other; two opening one chest in the same moment, twice.
-   0.3.0: blows and arrows of one player hurting the other, a raised shield, no slow time in the air near the other; the console, a talk in Kakariko with instant text, both scenes of a
    shrine's lift skipped; both in the same shrine.

**Seen in Eden, played by a script** (27 Dec 2026): one game, and a second player who is only a program.

-   In 1.0.0, 1.6.0, 1.8.2 and 1.9.0: joining, the other in view, a sword taken from the ground, a blow with it, the sword thrown and shared, the connection cut and back again,
    an enemy hit and led by the other, a barrel and an enemy removed by the other, a blow received. 1.8.1 is built the same as 1.8.2, but wasn't tried.
-   New in 0.4.0, in the same four versions: names in the colour of a team and hidden ones, rain for all and back to the game's own weather, the server's time, a night that passes because the
    other waited, the list of players, the way to one 420 m away, and going there.
-   Only in 1.9.0: coming back to a server that has become full meanwhile, with a save made while the connection was cut; it arrived as soon as there was room again.
-   Only in 1.9.0: an apple taken while the connection was cut, told to the server afterwards; a server that keeps the saves: loading from there, saving, saving while the
    connection was cut, and the player's own save files unchanged.
-   Version 1.0.0 sometimes stops while starting in Eden, also without a mod. Start it again.

**How it works**: a player sends their pose, 405 bytes, about 15 times a second, so there is no list of animations that could miss one. That makes about 7 KB a second from each player to
each other one within 250 m in the same place; the server leaves it out for the others.

**Not there yet:**

-   What isn't clothes or one of the three weapons: paraglider, horses, runes, arrows, torches and branches held as weapons, things carried. A gliding player hangs from nothing.
-   The face doesn't move with the player's. Others can't be touched, and enemies only see the player in whose game they are.
-   Animals (but insects), the bosses of the story, and enemies that appear at random: every game has its own.
-   Bombs and runes don't hurt other players.
-   Who drops something and then loads an older save has it again, and the others can still take the first.
-   The opening scene of a new game can't be skipped: the game doesn't treat it as one that can.

**Not tried:** a time of day after 11:00 (the save of the test is at the beginning of the game, which holds it back), Link himself waiting at a fire or sleeping while others are there (only the other way round), going to someone in a shrine or a Divine Beast, `HideAndSeek` and `Hunt` with people, two PCs, the internet, more than two games, flurry rush against `PvPSlowTime`, a Molduga, being down while climbing, swimming or on a horse, a fairy while a friend is near, Master Mode, other enemies than Bokoblins and one Talus, a server with `SharedWorld` or `PvP` off in the game (only in the tests), climbing, swimming and gliding, all sets of armour, a real Switch.

## Names of releases

`[Project]-[Project version]-[Platform]-[BOTW version]-EMU`, for the release and its zip file. The platform and what follows are left out where they don't apply.

-   `Randomizer-1.1.1-SWITCH-1.9.0-EMU`: the randomizer 1.1.1 for Breath of the Wild 1.9.0 on the Switch, run in an emulator.
-   `EMU` says it is for emulators; a version for a real console would end differently.
-   The same rule holds for BOTW-Randomizer, BOTW-ModdingSDK and BOTW-Multiplayer.
