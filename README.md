# BOTW-Multiplayer

Breath of the Wild 1.9.0 with other people, in an emulator: a server, and a mod that joins it. Version 0.2.0.

-   The other players are in your world as Link, in the clothes and with the weapons they have, moving as they do, with their name above.
-   **Everyone has their own progress.** Only treasure chests are opened for all; whether all get what is in them is a setting.
-   Everyone plays with their own save, or the server keeps the saves, with a password for each player.
-   The server can be extended with addons.

It is the plain game. The randomizer is to become an addon of the server later.

**Closed source.** Nothing in here is to be passed on.

| Path | What |
|---|---|
| `shared/` | `protocol.hpp`: what client and server say to each other, both are built from it. `sha256.hpp`: the login |
| `client/` | The client for any mod. `network_switch.cpp` is the network in the game, `network_pc.cpp` the one in the tests |
| `mod/` | The mod: join screen, other players, shared chests, saves of the server. `item_names.inc` is made by `tools/gen_item_names.py` |
| `server/` | The server, in C++, Windows only so far. `plugin.h` is all a server addon needs, `plugins_src/Welcome` the example |
| `tests/` | The real client against the real server, in seven parts at once |
| `tools/` | What makes files of the mod from the game's own. The game's files themselves are not in here |

## Building and testing

```powershell
py -3.12 -I build.py           # build\server (program and plugins) and build\mod\exefs
py -3.12 -I build.py dev       # build\dev\exefs, steered by a file, for tests. Never give it to anyone
py -3.12 -I tests\run.py       # must end with ALL OK
```

Needs Python 3.12 and Visual C++; the mod also devkitA64 and BOTW-ModdingSDK in the folder next to this one (or where `BOTW_MODDING_SDK` says).

## Playing

1.  Start `BOTW-Multiplayer-Server.exe`. It makes `server.cfg`, `plugins\` and, if it keeps saves, `players\` next to itself, and `chests.txt` once a chest is opened.
2.  Put `build\mod\exefs` into a folder of its own in `load\01007EF00011E000`. **Switch off any other mod with a `subsdk9`, such as the randomizer**: only one can run.
    A mod and a server of different versions may not fit together; the join screen says so then. 0.1.0 can't join 0.2.0.
3.  Start the game. Before the title a screen asks for address, port and name. "Play alone" is the game as ever.

`sd:/BOTW Multiplayer/connect.txt` keeps what was typed there. `join=always` joins without asking. `password=` is used if a player writes it there; the mod never does.

## server.cfg

| Setting | Usual value | |
|---|---|---|
| `Name` | My BOTW server | |
| `Address` | 127.0.0.1 | Only this PC. `0.0.0.0` lets everyone in who can reach it |
| `Port` | 26190 | TCP |
| `MaxPlayers` | 16 | Up to 64 |
| `AllowClientSaves` | true | See below |
| `SharedProgression` | false | What the others get from a chest someone opens. See below |

**Chests**: whoever opens one opens it for everyone, those who join later included.

-   `SharedProgression = false`: only the one who opened it gets what is in it. For all others it is open and empty.
-   `SharedProgression = true`: everyone gets it, with a line on the screen. Who has no room for it finds the chest closed until they do.
-   Never shared: small keys of shrines, everyone needs their own. Without `SharedProgression` neither are the maracas (a quest) and the Thunder Helm (`Obj_Armor_115_Head`).
-   **With `AllowClientSaves = true` this goes into the players' own saves.** A chest someone else has emptied stays empty there, also when they play alone later.
-   The server keeps them in `chests.txt`: chest, what was in it, who opened it. Delete the file (while the server is off) to begin anew; delete a line for one chest.
-   Others see it when the opener closes the box that tells what was in it. An opened chest is gone when one comes back to that place: the game does that by itself.

**`AllowClientSaves = true`**: everyone uses the saves of their own game, whatever is in them. The server keeps nothing, and there are no passwords.

**`AllowClientSaves = false`**: the server keeps the saves. At the first time a player chooses a password; from then on the name is theirs. The game gets all its save files from the
server and sends back what it writes. The player's own saves are neither read nor written.

-   They are in `players\<name>+\`: `account.txt` and `save\`. To let someone choose a new password, delete their `account.txt`; the save stays.
-   While playing, the files are in `sd:/BOTW Multiplayer/session/`. If the server is away, saves are sent when it is back. **If the game is closed before that, the server doesn't have
    them**; that session's folder is left alone until the next but one.
-   The password never crosses the network, and the server only has a salted value that can't be used to log in. All else is sent as it is, without encryption.
-   Five wrong passwords from one address: it has to wait a minute.

The server doesn't check for cheating. An addon can: see `moved`, `saving` and `kick`.

## Addons of the server

A DLL in `plugins\`. Its settings are in `plugins\<its name>\config.cfg`, apart from the server's and from other addons'; missing ones are added there with their usual value.
`server/plugin.h` explains the rest. An addon hears of players who join, leave, move, save, open a chest, and of messages from mods; it can keep someone out, hide a move,
keep a chest from being shared, turn down a save, write on the screen and send messages to a mod. It runs inside the server: only use ones you trust.

## State (24 Dec 2026)

**Seen in Eden**, two games and the server on one PC:

-   Each sees the other as Link with the same clothes, weapon, shield and bow, with the name above: standing, running, crouching, opening a chest, sword, bow, shield. A change of clothes
    arrives, too. After loading a save the other is there again. Up to eight Links side by side in one game, in different clothes (a test without the network).
-   A chest opened by one opens in front of the other, with its content or without it, also for who joins later or loads an older save.
-   Joining with and without password; a save made in the game arriving at the server and being loaded from there; the server ending and coming back (0.1.0, not looked at again since).
-   A new game, begun by both at once, through the opening until Link can walk.

**How it works**: a player sends their pose, 405 bytes, about 15 times a second, so there is no list of animations that could miss one. That makes about 7 KB a second from each player to
each other one within 250 m in the same place; the server leaves it out for the others.

**Not there yet:**

-   What isn't clothes or one of the three weapons: paraglider, horses, runes, arrows, torches and branches held as weapons, things carried. A gliding player hangs from nothing.
-   The face doesn't move with the player's. Others can't be touched or hit, and enemies don't see them.
-   Enemies, items on the ground, weather, time of day: every game has its own.

**Not tried:** two PCs, the internet, more than two games, shrines, climbing, swimming and gliding, all sets of armour, a real Switch.

## Names of releases

`[Project]-[Project version]-[Platform]-[BOTW version]-EMU`, for the release and its zip file. The platform and what follows are left out where they don't apply.

-   `Randomizer-1.1.1-SWITCH-1.9.0-EMU`: the randomizer 1.1.1 for Breath of the Wild 1.9.0 on the Switch, run in an emulator.
-   `EMU` says it is for emulators; a version for a real console would end differently.
-   The same rule holds for BOTW-Randomizer, BOTW-ModdingSDK and BOTW-Multiplayer.
