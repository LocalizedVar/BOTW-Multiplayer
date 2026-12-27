#pragma once
// Stays connected to a server. Run() belongs on a thread of its own. It returns after Stop(), and when it has given up: State::Refused.
// Before the player has been in, any refusal but a wrong password is one: they are at the join screen and can change something. Once they have been in,
// nobody asks them any more, so it goes on as long as trying again may help, with the password that has worked.
//
// If the server can't be reached or goes away, it tries again after 1, 2, 4, 8 and then every 15 seconds.
#include <atomic>
#include "network.hpp"
#include "waiting.hpp"
#include "../shared/protocol.hpp"
#include "../shared/sha256.hpp"

namespace mp {

// NeedsPassword: Known() says whether the player has one here; go on with GivePassword().
enum class State : uint32_t { Offline, Connecting, NeedsPassword, Online, Refused };

inline constexpr unsigned kMostOthers = 63;

struct Other {
    uint32_t number;
    char player[kMaxName + 1];
    bool placed, dressed;                                  // whether `place` and `look` are known
    Place place;
    uint32_t news;                                         // counts the places received
    uint8_t pose[kMaxPose];                                // came with the place
    uint16_t poseSize;                                     // 0: none, they are far away
    Look look;
    uint8_t tag, team;                                     // see enum Tag: what we may know of them
    uint16_t life, most;                                   // quarters of a heart; most 0: not known
    bool down;                                             // see Kind::Down
};

// The game's side of saves the server keeps. All of it is called on the client's thread.
class SaveStore {
public:
    virtual void Clear() = 0;                              // forget everything: the server's files follow
    virtual bool Put(const char* file, size_t at, const uint8_t* data, size_t size, size_t whole) = 0;
    virtual void Ready() = 0;                              // all are there; the game may read them
    // What the game has written since. True starts a round: then Next() until it returns false, Get() for the content.
    virtual bool Changed() = 0;
    virtual bool Next(char (&file)[64], size_t& size) = 0;
    virtual size_t Get(size_t at, uint8_t* to, size_t most) = 0;
    virtual void Done(bool kept) = 0;                      // of the round. False: they have to be sent again
protected:
    ~SaveStore() = default;
};

// What others do to the world. All of it is called on the client's thread. The names are checked, but not whether such a thing is here.
class WorldEvents {
public:
    // See enum Rule. First of all after each time it has joined: what lies around is told anew, all of it. sameWorld: with the numbers it had before.
    virtual void Rules(uint16_t rules, bool sameWorld) = 0;
    virtual void Tougher(uint16_t percent) = 0;            // right after that: see Kind::Rules
    virtual void Claimed(const char* chest, bool ours) = 0;
    virtual void Gone(const char* thing, uint32_t who) = 0;
    virtual void Mobs(uint32_t whose, const Mob* mobs, unsigned count) = 0;
    virtual void Hit(uint32_t who, uint32_t mob, uint16_t lost) = 0;
    virtual void Struck(uint32_t who, uint16_t quarters, bool down) = 0;
    virtual void Dropped(uint32_t number, uint32_t who, uint32_t theirs, const Thing& thing) = 0;     // also our own
    virtual void Taken(uint32_t number, uint32_t who) = 0; // also by us
    virtual void RulesNow(uint16_t rules) = 0;              // they have changed while playing
    virtual void Time(float hour, bool passed) = 0;        // see Kind::Time, Kind::Weather and Kind::Warp
    virtual void Weather(uint8_t climate, uint8_t weather) = 0;
    virtual void Moon(bool tonight) = 0;                   // see Kind::Moon
    virtual void Warp(const Place& to) = 0;
    virtual void HelpedUp(uint32_t who) = 0;               // see Kind::Down
    virtual void Board(const char* title, const BoardLine* lines, unsigned count) = 0;           // see Kind::Board
    virtual void Countdown(const char* text, uint16_t seconds) = 0;
    virtual void Give(const char* item) = 0;
    virtual void Found(uint8_t what, const char* who) = 0; // see Kind::Found. May come again
protected:
    ~WorldEvents() = default;
};

// For a few lines at a time. Whoever waits really has to sleep: the game's thread goes before ours, so with Sleep(0) ours would never get to give the
// lock back.
class Lock {
public:
    explicit Lock(std::atomic_flag& f) : m_F(f) { while (m_F.test_and_set(std::memory_order_acquire)) network::Sleep(1); }
    ~Lock() { m_F.clear(std::memory_order_release); }
    Lock(const Lock&) = delete;
private:
    std::atomic_flag& m_F;
};

class Client {
public:
    struct Setup {
        char address[64] = "127.0.0.1";
        uint16_t port = kDefaultPort;
        char project[32] = "";                             // which mod, with its version
        char player[kMaxName + 1] = "Link";
        SaveStore* saves = nullptr;                        // null: servers that keep the saves can't be joined
        void (*say)(const char* line) = nullptr;           // for a log. This and the next three are called on the client's thread
        void (*show)(const char* text) = nullptr;          // for the player
        void (*addon)(const char* channel, const uint8_t* data, size_t size) = nullptr;
        void (*opened)(const char* chest, const char* item, const char* who) = nullptr;     // by another player; see Kind::Opened. May come again
        WorldEvents* world = nullptr;
        unsigned pingMs = 5000, silenceMs = 15000;         // no word from the server for that long: gone
        unsigned firstRetryMs = 1000, lastRetryMs = 15000;
        unsigned saveAgainMs = 30000;                      // after the server couldn't keep a save
        unsigned placeMs = 66;                             // how often the others are told where we are
    };
    Setup setup;

    void Run();
    void Stop() { m_Stop = true; }
    void Fail(const char* why);                            // instead of Run(): Refused, for a reason of the mod's own
    void Prepare();                                        // before each Run(): as if nothing had happened yet. Not while it runs

    // From any thread.
    State Now() const { return m_State; }
    uint32_t Number() const { return m_Number; }           // the player's number on the server
    uint32_t RoundTripMs() const { return m_RoundTrip; }
    uint32_t Pongs() const { return m_Pongs; }
    bool Known() const { return m_Known; }
    void GivePassword(const char* password);
    void Why(char (&out)[kMaxText + 1]);                   // what the server said last about not letting us in; may be ""
    bool SavesOnServer() const { return m_Mode == kTheirs; }     // means something once Online
    void At(const Place& place);                           // where the player is
    void At(const Place& place, const void* pose, size_t size);
    void Wears(const Look& look);                          // only when it has changed. Names nobody else could show are left out
    void Health(int life, int most);                       // in quarters of a heart. Any number of times: only a change is told
    void Down(bool down);                                  // see Kind::Down. Any number of times, too
    void Opened(const char* chest, const char* item);      // is told as soon as there is a server, up to 64 of them
    unsigned Others(Other* out, unsigned most);
    bool NameOf(uint32_t number, char (&out)[kMaxName + 1]);               // of another player
    bool Gone(const char* thing);                          // is told as soon as there is a server. False: too many are waiting
    bool Found(uint8_t what);                              // likewise
    void Taken(uint32_t number);                           // of something someone has dropped. Likewise, if it is still the same world then
    // These are for now or never: false when offline, or too much at once.
    bool Claim(const char* chest);
    bool Mobs(const Mob* mobs, unsigned count);            // at most kMaxMobs
    bool Hit(uint32_t mob, uint16_t lost);
    bool Strike(uint32_t whom, uint16_t quarters, bool down);
    bool Drop(uint32_t ours, const Thing& thing);
    bool Waited(float hour);                               // the player, at a fire or in bed
    bool Weather(uint8_t climate, uint8_t weather);
    bool Moon();
    bool WarpTo(uint32_t whom);                            // WorldEvents::Warp follows if they may, else a line on the screen says why not
    bool HelpUp(uint32_t whom);                            // of the server: may be asked again until they aren't down any more
    bool Beaten(uint32_t by);                              // 0: not by a player
    bool SendAddon(const char* channel, const void* data, size_t size);    // false: offline, or too much at once

private:
    enum : uint32_t { kUnknown, kOwn, kTheirs };
    void Say(const char* line) { if (setup.say) setup.say(line); }
    void Show(const char* text) { Say(text); if (setup.show) setup.show(text); }
    void SetWhy(const char* text);
    void Talk(int connection);
    bool Send(Writer& message);
    bool SendPing();
    bool Work(uint64_t now);                               // what has to be said by itself
    template <class W, class F> bool SendWaiting(W& waiting, Kind kind, F fields);
    bool SendTaken();
    bool Later(Writer& message);
    bool TakeWorld(Kind kind, Reader& fields);
    bool SendSaves();                                      // a piece of them
    void GiveUp(const char* why);
    bool Take(Kind kind, Reader fields);                   // false: hang up
    bool Answer(Reader& fields);
    bool TakeSave(Kind kind, Reader& fields);
    Other* Find(uint32_t number);
    void Wait(unsigned ms);

    Inbox m_In;
    int m_Connection = -1;
    std::atomic<bool> m_Stop{false}, m_Known{false}, m_HasPassword{false};
    bool m_AskedFor = false;                               // the password, in the connection that has just ended
    std::atomic<State> m_State{State::Offline};
    std::atomic<uint32_t> m_Number{0}, m_RoundTrip{0}, m_Pongs{0}, m_Mode{kUnknown};
    uint32_t m_PingNumber = 0, m_PongNumber = 0;           // the last ones
    uint64_t m_PingAt = 0, m_PlaceAt = 0, m_SaveAt = 0;     // m_SaveAt: not before
    bool m_LoggedIn = false;                               // a password was sent on this connection
    bool m_WorldKnown = false;                             // on this connection
    bool m_HaveSaves = false, m_Taking = false;
    bool m_Uploading = false, m_Sending = false;           // a save: the server hasn't answered yet; there is more of it to send
    size_t m_OutSize = 0, m_OutAt = 0;                     // of the file that is being sent
    uint32_t m_OutFiles = 0;
    bool m_Told = false;                                   // the player knows why we aren't in again
    char m_File[64] = {};                                  // of the save that is coming
    size_t m_FileSize = 0, m_FileAt = 0;
    uint32_t m_Files = 0;

    std::atomic_flag m_Busy = ATOMIC_FLAG_INIT;            // for all below
    char m_Password[64] = {}, m_Why[kMaxText + 1] = {};
    Place m_Place{};
    uint8_t m_Pose[kMaxPose];
    size_t m_PoseSize = 0;
    Look m_Look{};
    bool m_Placed = false, m_Dressed = false, m_LookNew = false, m_HealthNew = false, m_Down = false, m_DownNew = false;
    uint16_t m_Life = 0, m_Most = 0;
    struct Chest { char chest[kMaxChest], item[kMaxThing]; };
    struct Name { char text[kMaxChest]; };
    Waiting<Chest, 64> m_Chests;
    Waiting<Name, 1024> m_Gone;
    Waiting<uint8_t, kFinds> m_Found;
    // What we have taken, until the server has said so to all: only then nothing of it can come any more.
    struct { uint32_t number; bool sent; } m_Taken[256] = {};
    unsigned m_NextTaken = 0;
    uint32_t m_World = 0;                                  // see Kind::Rules
    Other m_Others[kMostOthers] = {};
    uint8_t m_AddonData[32 * 1024];                        // finished frames
    size_t m_AddonSize = 0;
};

}  // namespace mp
