#pragma once
/* A server plugin: a DLL in the folder "plugins", on Linux a .so. This file is all it needs.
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
 * Plain C on purpose, so that a plugin may be made with any compiler or language. Texts are UTF-8 and valid until the call returns.
 */
#include <stdint.h>

#define MP_PLUGIN_API 2                                     /* 2: `opened` */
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

typedef struct MpServer {                                   /* what a plugin can do; `self` is the first field of MpPlugin */
    uint32_t api;                                           /* MP_PLUGIN_API of the server. New functions only come at the end */
    void (*log)(void* self, const char* line);
    /* from its config.cfg; a missing one is added there with its usual value */
    const char* (*setting)(void* self, const char* key, const char* usual);
    const char* (*folder)(void* self);                      /* its own folder, for files of its own */
    int (*players)(uint32_t* numbers, int most);            /* who is there; returns how many */
    const char* (*player_name)(uint32_t player);            /* null if there is none */
    int (*player_place)(uint32_t player, MpPlace* out);     /* 0: not in the world yet */
    void (*say)(uint32_t player, const char* text);         /* on the player's screen; 0: everyone's */
    void (*kick)(uint32_t player, const char* why);
    /* to a mod on the player's side; 0: everyone. At most 16000 bytes */
    void (*send)(uint32_t player, const char* channel, const void* data, uint32_t size);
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
    int (*moved)(uint32_t player, const MpPlace* place);    /* 0: others don't get to see it */
    void (*message)(uint32_t player, const char* channel, const void* data, uint32_t size);
    /* a save file, only without AllowClientSaves. 0: don't keep any of this save; the player is told */
    int (*saving)(uint32_t player, const char* file, const void* data, uint32_t size);
    /* since 2. A chest nobody had opened before. 0: it isn't opened for the others */
    int (*opened)(uint32_t player, const char* chest, const char* item);
} MpPlugin;

typedef int (*MpPluginLoadFunction)(const MpServer* server, MpPlugin* plugin);
