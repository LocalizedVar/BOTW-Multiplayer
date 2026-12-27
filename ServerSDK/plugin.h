#pragma once
/* The ServerSDK of BOTW-Multiplayer. A server plugin is a DLL in the folder "plugins", on Linux a .so. This file is all it needs.
 *
 *   plugins/Welcome.dll           the plugin (Linux: Welcome.so)
 *   plugins/Welcome/config.cfg    its own settings, made by itself: see `setting`
 *
 * It exports one function:
 *
 *   MP_PLUGIN int MpPluginLoad(const MpServer* server, MpPlugin* plugin)
 *   {
 *       plugin->name = "Welcome"; plugin->version = "1.0"; plugin->joined = OnJoined;
 *       return 1;                 // 0: something is wrong, don't use me
 *   }
 *
 * Everything runs on the server's one thread, one call after the other: be quick, and don't call `server` from a thread of your own.
 * If `server->api` is lower than MP_PLUGIN_API, the server is older than this file: don't set what it doesn't know.
 * A player is a number, never used again after they have left. In `players`, `say` and so on 0 is everyone, where it says so.
 * Plain C on purpose, so that a plugin may be made with any compiler or language. Texts are UTF-8 and valid until the call returns.
 */
#include <stdint.h>

#define MP_PLUGIN_API 4                                     /* 2: `opened`. 3 and 4: what is marked with "since 3" and "since 4" */
#define MP_MOST_TEAMS 8
#ifdef _WIN32
#define MP_PLUGIN_VISIBLE __declspec(dllexport)
#else
#define MP_PLUGIN_VISIBLE __attribute__((visibility("default")))
#endif
#ifdef __cplusplus
#define MP_PLUGIN extern "C" MP_PLUGIN_VISIBLE
#else
#define MP_PLUGIN MP_PLUGIN_VISIBLE
#endif

typedef struct MpPlace { char map[32]; float x, y, z, turn; uint8_t motion; } MpPlace;

enum {                                                      /* for set_weather; anything else: what the game wants */
    MP_NATURAL_WEATHER = -1, MP_CLEAR, MP_CLOUDY, MP_RAIN, MP_HEAVY_RAIN, MP_SNOW, MP_HEAVY_SNOW, MP_THUNDER, MP_THUNDER_AND_RAIN, MP_RAIN_IN_THE_SUN
};

typedef struct MpServer {                                   /* what a plugin can do; `self` is the first field of MpPlugin */
    uint32_t api;                                           /* MP_PLUGIN_API of the server. New functions only come at the end */
    void (*log)(void* self, const char* line);
    /* from its config.cfg; a missing one is added there with its usual value */
    const char* (*setting)(void* self, const char* key, const char* usual);
    const char* (*folder)(void* self);                      /* its own folder, for files of its own */
    int (*players)(uint32_t* numbers, int most);            /* who is there; returns how many */
    const char* (*player_name)(uint32_t player);            /* null if there is none */
    int (*player_place)(uint32_t player, MpPlace* out);     /* 0: not in the world yet */
    /* on the player's screen; 0: everyone's. Here and in `kick` at most 255 bytes, the rest is cut off */
    void (*say)(uint32_t player, const char* text);
    void (*kick)(uint32_t player, const char* why);         /* they can come back, unless `joining` says no */
    /* to a mod on the player's side; 0: everyone. At most 16000 bytes */
    void (*send)(uint32_t player, const char* channel, const void* data, uint32_t size);

    /* All of the following since 3. First: what one player gets to know of another. In both numbers 0 is everyone who is here now;
     * whoever joins later sees everything, and is seen, until it is said again: do that in `joined`. */
    void (*show_name)(uint32_t of, uint32_t to, int shown); /* above their head. Without effect while the rule NameTags is off */
    /* where they are, when they aren't near. 0 also means that nobody can go to them. Without effect while the rule FindPlayers is off */
    void (*let_find)(uint32_t of, uint32_t to, int may);
    /* takes them there. Only on the map they are on: `map` may stay empty. 0: they aren't in the world yet, are on another map, or no place
     * has such numbers. 1 doesn't mean that it worked: it doesn't in a cutscene, for example. See `player_place` a few seconds later */
    int (*warp)(uint32_t player, const MpPlace* to);
    /* 1 to MP_MOST_TEAMS, each has its colour; 0: none. Players of one team can't hurt each other, unless the rule FriendlyFire is on */
    void (*set_team)(uint32_t player, int team);
    int (*team)(uint32_t player);
    float (*hour)(void);                                    /* 13.5 is half past one. An hour takes a minute */
    /* passed: 1 = as if everyone had waited until then, so that a day ends at midnight; 0 = only the clock. To stop it, set it again and again.
     * The players only hear of it while the rule SharedTime is on */
    void (*set_hour)(float hour, int passed);
    /* for everyone, everywhere; see above. Without effect while the rule SharedWeather is off */
    void (*set_weather)(int weather);
    /* "PvP", "PvPSlowTime", "FriendlyFire", "NameTags", "FindPlayers", "WarpToPlayers", "SharedTime", "SharedWeather", "HelpUp", "SharedBloodMoon",
     * "SharedDiscoveries": as in server.cfg, until the server ends. 0: there is no such one, or it can't change while playing */
    int (*set_rule)(const char* name, int on);

    /* All of the following since 4. In the first three 0 is everyone who is here now: tell who comes later in `joined`. */
    /* A board at the right of the screen, until the next one. `lines`: up to 10, with \n between them; what comes after a \t in a line stands at its
     * right end, such as "Zelda\t12". Letters as in English. Both "": no board */
    void (*board)(uint32_t player, const char* title, const char* lines);
    /* a short text with a clock that goes down to 0:00. A new one takes its place; 0 seconds: none */
    void (*countdown)(uint32_t player, const char* text, int seconds);
    /* an item for the player's bag, by its name in the game, such as "PutRupee_Gold" or "Weapon_Sword_001". They get it when their game can, one after
     * the other, and are told if there is no room. At most 32 wait for a player, more are lost, and so are all
     * when they end the game. 0: nobody is there, or it is nothing that lies in a chest of the game: other things could harm a save */
    int (*give)(uint32_t player, const char* item);
    /* quarters of a heart. `most`: how many they can have, `down`: 1 = they need help, see HelpUp in server.cfg; both may be null. -1: not known yet */
    int (*health)(uint32_t player, int* most, int* down);
    int (*blood_moon)(void);                                /* one for all at the next midnight. 0: SharedTime or SharedBloodMoon is off,
                                                             * or nobody is there */
} MpServer;

typedef struct MpPlugin {                                   /* what a plugin wants to hear; leave the rest 0 */
    void* self;                                             /* set by the server: keep it for the calls above */
    const char* name;
    const char* version;
    void (*unload)(void);
    void (*tick)(uint32_t milliseconds);                    /* about 20 times a second */
    int (*joining)(const char* player, const char* address, char* why, int size);          /* 0: don't let them in, `why` is what they are told */
    void (*joined)(uint32_t player);
    void (*left)(uint32_t player);
    int (*moved)(uint32_t player, const MpPlace* place);    /* 0: the others don't see the player any more, until it is 1 again */
    void (*message)(uint32_t player, const char* channel, const void* data, uint32_t size);
    /* a save file, only without AllowClientSaves. 0: don't keep any of this save; the player is told */
    int (*saving)(uint32_t player, const char* file, const void* data, uint32_t size);
    /* since 2. A chest nobody had opened before. 0: it isn't opened for the others */
    int (*opened)(uint32_t player, const char* chest, const char* item);
    /* since 3. They have waited until this hour, at a fire or in bed. 0: the time stays as it was, for them too */
    int (*waiting)(uint32_t player, float hour);
    /* since 3. They want to go to this other player, and could. 0: they don't */
    int (*warping)(uint32_t player, uint32_t to);
    /* since 3. A blow or an arrow has reached another player, never one of the same team without FriendlyFire. 0: it does nothing. Only with PvP */
    int (*hurting)(uint32_t player, uint32_t whom, uint32_t quarter_hearts);
    /* since 4. An enemy of the map has died in this player's game, such as "Enemy_Bokoblin_Junior". That is mostly, not always, who has killed it.
     * Only with SharedWorld, and not for the bosses of the story */
    void (*killed)(uint32_t player, const char* enemy);
    /* since 4. The last heart is gone. `by`: another player, or 0. Not while a friend can still help them up */
    void (*beaten)(uint32_t player, uint32_t by);
} MpPlugin;

typedef int (*MpPluginLoadFunction)(const MpServer* server, MpPlugin* plugin);
