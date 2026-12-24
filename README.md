# BOTW-Multiplayer

The MultiplayerSDK (a client for mods of Breath of the Wild) and the server it talks to. Neither knows anything about the randomizer.

**Closed source.** Nothing in here is to be passed on.

| Path | What |
|---|---|
| `shared/protocol.hpp` | What the two say to each other. Both are built from it |
| `client/` | The client. `network_switch.cpp` is the network in the game, `network_pc.cpp` the one in the tests |
| `server/` | The server, in C++. Windows only so far; only `server.cpp` calls the system |
| `examples/hello` | A mod that connects and stays connected, and changes nothing in the game |
| `tests/` | The real client against the real server, and nonsense against the server |

## Building and testing

```powershell
py -3.12 -I build.py           # build\server\BOTW-Multiplayer-Server.exe and build\hello\exefs
py -3.12 -I tests\run.py       # must end with ALL OK
```

Needs Python 3.12 and Visual C++; the mod also devkitA64 and BOTW-ModdingSDK in the folder next to this one (or where `BOTW_MODDING_SDK` says).

## Trying it

1.  Start the server. It listens on 127.0.0.1, port 26190: only this PC can connect. `--listen 0.0.0.0` lets others in, `--port` changes the port.
2.  Put `build\hello\exefs` into a folder of its own in `load\01007EF00011E000`, **without another mod that has a `subsdk9`**, such as the randomizer.
3.  Start the game. `sd:/BOTW Multiplayer/connect.txt` holds server, port and player name; it is made at the first start. Eden's log has the lines with `[Multiplayer]`.

## Facts

-   The game never uses the network itself. `nn::nifm` and `nn::socket` of its SDK work once they are set up, and its permissions already allow it.
-   The client runs on a thread of its own, so waiting never holds up the game. It must not call the game: the game's thread asks the client.
-   Over TCP. Numbers are little-endian on every machine, so a Wii U could join.
-   Seen in Eden on 24 Dec 2026, client and server on one PC: joining, answers in 0 to 11 ms at 30 frames a second, the server ending and coming back.
-   **Not tried:** two PCs, two games at once, the internet, a real Switch.
-   **Before it goes on the internet:** there is no password and no encryption yet.

## Next

Rooms, a list of sent items that the server keeps, and a number in the save up to which a player has them.

## Names of releases

`[Project]-[Project version]-[Platform]-[BOTW version]-EMU`, for the release and its zip file. The platform and what follows are left out where they don't apply.

-   `Randomizer-1.1.1-SWITCH-1.9.0-EMU`: the randomizer 1.1.1 for Breath of the Wild 1.9.0 on the Switch, run in an emulator.
-   `EMU` says it is for emulators; a version for a real console would end differently.
-   The same rule holds for BOTW-Randomizer, BOTW-ModdingSDK and BOTW-Multiplayer.
