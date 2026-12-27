# ServerSDK

What it takes to write a plugin for the BOTW-Multiplayer server: a game of hide and seek, teams, a race, your own rules.
Players need nothing but the usual mod.

| File | What |
|---|---|
| `plugin.h` | All a plugin needs. Everything is explained there. Plain C, so any language that can make a DLL will do |
| `examples/Welcome.cpp` | The smallest one: greets who comes. It comes with the server |
| `examples/HideAndSeek.cpp` | A whole game: teams, hidden names, nobody can be looked up, a hit finds, a countdown |
| `examples/Hunt.cpp` | Another one: points for enemies, a board with who has how many, a prize |
| `build.py` | Makes a plugin of a source file, with Visual C++ on Windows or the system's compiler on Linux |

```powershell
py -3.12 -I build.py examples\HideAndSeek.cpp     # HideAndSeek.dll in the folder you are in; on Linux HideAndSeek.so
```

Put the file into `plugins` next to the server and start the server again. A plugin's settings are in `plugins/<its name>/config.cfg`.

## What a plugin can do

-   **Hear of** players who join, leave, move, open a chest, save, wait at a fire, go to another player, hit another player, kill an enemy, lose their last heart. Most of it can be turned down.
-   **Names and places**: hide a player's name (`show_name`), or where they are (`let_find`), from everyone or from one player.
    To make a player invisible for all, return 0 in `moved`: they are gone for the others until it returns 1 again.
-   **Teams** (`set_team`): the names get the team's colour, and players of a team can't hurt each other unless `FriendlyFire` is on.
-   **Take a player somewhere** (`warp`), on the map they are on.
-   **Time and weather** for all (`set_hour`, `set_weather`).
-   **A board and a countdown** on the screen (`board`, `countdown`), and **items** (`give`): all that lies in the game's chests.
-   **Hearts** of each player (`health`), and a blood moon tonight (`blood_moon`).
-   **Change rules while playing** (`set_rule`), such as PvP only during a round.
-   Write on the screen (`say`), keep someone out, and talk to a mod of your own on the player's side (`send`, `message`).

## Good to know

-   It runs inside the server, on the server's one thread: a plugin that crashes takes the server with it, and one that waits keeps everyone waiting. Use `tick` for what takes time.
-   A plugin made for an older ServerSDK goes on working. One that needs something new says so: `if (server->api < 4) return 0;`
-   What a player sends is not to be trusted: a changed mod can say anything. Check it where it matters, for example in `moved`.
