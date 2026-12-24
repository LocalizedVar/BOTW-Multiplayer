# BOTW-Multiplayer

Breath of the Wild with other people: a server, and a mod that joins it and shows the other players in your world. **Everyone has their own progress**; nothing of it is shared.
It is the plain game. The randomizer is to become an addon of the server later.

**Closed source.** Nothing in here is to be passed on.

| Path | What |
|---|---|
| `shared/` | `protocol.hpp`: what client and server say to each other, both are built from it. `sha256.hpp`: the login |
| `client/` | The client for any mod. `network_switch.cpp` is the network in the game, `network_pc.cpp` the one in the tests |
| `mod/` | The mod: join screen, other players, saves of the server |
| `server/` | The server, in C++, Windows only so far. `plugin.h` is all a server addon needs, `plugins_src/Welcome` the example |
| `tests/` | The real client against the real server, in five parts at once |

## Building and testing

```powershell
py -3.12 -I build.py           # build\server (program and plugins) and build\mod\exefs
py -3.12 -I build.py dev       # build\dev\exefs, steered by a file, for tests. Never give it to anyone
py -3.12 -I tests\run.py       # must end with ALL OK
```

Needs Python 3.12 and Visual C++; the mod also devkitA64 and BOTW-ModdingSDK in the folder next to this one (or where `BOTW_MODDING_SDK` says).

## Playing

1.  Start `BOTW-Multiplayer-Server.exe`. It makes `server.cfg`, `plugins\` and, if it keeps saves, `players\` next to itself.
2.  Put `build\mod\exefs` into a folder of its own in `load\01007EF00011E000`. **Switch off any other mod with a `subsdk9`, such as the randomizer**: only one can run.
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
`server/plugin.h` explains the rest. An addon hears of players who join, leave, move, save, and of messages from mods; it can keep someone out, hide a move, turn down a save, write on
the screen and send messages to a mod. It runs inside the server: only use ones you trust.

## State (24 Dec 2026)

**Seen in Eden**, two games and the server on one PC: each sees the other stand, turn, walk, with the name above; joining with and without password; a save made in the game arriving at the
server, and being loaded from there; the player's own save unchanged; the server ending and coming back.

**Not there yet:**

-   Other players look like a Sheikah traveller, all the same, and only stand, walk or run. No gliding, climbing, swimming, fighting, horses, or what they wear.
-   Enemies, items on the ground, weather, time of day: every game has its own.

**Not tried:** two PCs, the internet, more than two games, shrines, a real Switch.

## Names of releases

`[Project]-[Project version]-[Platform]-[BOTW version]-EMU`, for the release and its zip file. The platform and what follows are left out where they don't apply.

-   `Randomizer-1.1.1-SWITCH-1.9.0-EMU`: the randomizer 1.1.1 for Breath of the Wild 1.9.0 on the Switch, run in an emulator.
-   `EMU` says it is for emulators; a version for a real console would end differently.
-   The same rule holds for BOTW-Randomizer, BOTW-ModdingSDK and BOTW-Multiplayer.
