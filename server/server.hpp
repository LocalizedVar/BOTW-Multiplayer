#pragma once
// The server without its window: the tests run it, too. One thread; call Step() again and again.
//
// Whatever arrives is untrusted: anyone who can reach the port can send anything.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>
#include "../shared/protocol.hpp"
#include "accounts.hpp"

namespace mp {

struct ServerSetup {
    std::string name = "My BOTW server";
    std::string address = "127.0.0.1";                     // only this PC. "0.0.0.0": everyone who can reach it
    uint16_t port = kDefaultPort;                          // 0: any free one, see Port()
    // The usual values of server.cfg. What they mean is said where it is written: main.cpp.
    size_t mostPlayers = 16;
    bool allowClientSaves = true, sharedProgression = false, sharedWorld = true, pvp = true, pvpSlowTime = false, friendlyFire = false;
    bool nameTags = true, findPlayers = true, warpToPlayers = true, sharedTime = true, sharedWeather = true;
    bool helpUp = true, sharedMoon = true, sharedDiscoveries = false;
    int tougherEnemies = 50;                               // percent
    double hour = 8;                                       // when the server starts
    std::filesystem::path players = "players";             // the saves; only used without allowClientSaves
    std::filesystem::path chests;                          // the file with the opened ones; empty: forgotten when the server ends
    std::filesystem::path found;                           // likewise, for shrines and towers
    unsigned helloMs = 10000, silenceMs = 30000;           // time to get in, and to say anything afterwards
    std::function<void(const std::string&)> say = [](const std::string&) {};
};

class Events {                                             // for the plugins. Players are told by their number
public:
    virtual ~Events() = default;
    virtual bool Joining(const std::string& /*player*/, const std::string& /*address*/, std::string& /*why*/) { return true; }
    virtual void Joined(uint32_t) {}
    virtual void Left(uint32_t) {}
    virtual bool Moved(uint32_t, const Place&) { return true; }            // false: until the next one nobody sees them
    virtual void Message(uint32_t, const char* /*channel*/, const uint8_t*, size_t) {}
    virtual bool Opened(uint32_t, const char* /*chest*/, const char* /*item*/) { return true; }       // false: it isn't shared
    virtual bool Waiting(uint32_t, float /*hour*/) { return true; }                    // false: the time stays as it was, for them too
    virtual bool Warping(uint32_t, uint32_t /*to*/) { return true; }
    virtual bool Hurting(uint32_t, uint32_t /*whom*/, uint32_t /*quarters*/) { return true; }
    virtual void Killed(uint32_t, const char* /*enemy*/) {}
    virtual void Beaten(uint32_t, uint32_t /*by: another player, or 0*/) {}
    virtual bool Saving(uint32_t, const std::string& /*file*/, const std::string& /*content*/) { return true; }
};

class Server {
public:
    explicit Server(ServerSetup setup);
    ~Server();
    Server(const Server&) = delete;
    bool Start(std::string& why);
    void Step(int waitMs);                                 // waits at most that long for something to do
    void Listen(Events* events) { m_Events = events ? events : &m_Nobody; }
    uint16_t Port() const { return m_Port; }

    // These may be called from an event, too. A player's number is never used again.
    size_t Players() const { return Numbers().size(); }
    std::vector<uint32_t> Numbers() const;
    const std::string* NameOf(uint32_t player) const;
    const Place* PlaceOf(uint32_t player) const;           // null: not in the world yet
    void Say(uint32_t player, const std::string& text);    // 0: everyone
    void Kick(uint32_t player, const std::string& why);
    void Send(uint32_t player, const char* channel, const void* data, size_t size);        // 0: everyone
    // Together.cpp. In the first two 0 is everyone who is here now: later ones have to be told of anew.
    void ShowName(uint32_t of, uint32_t to, bool shown);
    void LetFind(uint32_t of, uint32_t to, bool may);
    void SetTeam(uint32_t player, uint8_t team);           // 0: none
    uint8_t TeamOf(uint32_t player) const;
    bool SetRule(const std::string& name, bool on);        // as in server.cfg. False: there is no such one, or it can't change while playing
    // Only on the map they are on, which `to` may leave out. False: they aren't in the world, or there is no such place. Their game may still not do it.
    bool Warp(uint32_t player, Place to);
    // Party.cpp. For their screens and their bags; 0 is everyone who is here now. A line has a left and a right end; at most kMaxBoard of them.
    void Board(uint32_t to, const std::string& title, const std::vector<std::pair<std::string, std::string>>& lines);
    void Countdown(uint32_t to, const std::string& text, uint16_t seconds);
    bool Give(uint32_t to, const std::string& item);       // false: nobody there, or no such item
    bool HealthOf(uint32_t player, int& life, int& most, bool& down) const;                                // false: not known
    double Hour() const;
    void SetHour(double hour, bool passed);                // passed: a day ends at midnight, as if they had waited
    bool SetMoon();                                        // a blood moon tonight. False: SharedBloodMoon or SharedTime is off
    void SetWeather(uint8_t weather);                      // for all, everywhere; kNatural: as the game wants

private:
    struct Peer;
    struct Chest;
    using Hidden = std::set<std::pair<uint32_t, uint32_t>>;                // of, to
    static bool IsIn(const std::unique_ptr<Peer>& p);
    uint8_t TagOf(const Peer& of, const Peer& to) const;
    void SendTag(const Peer& of, Peer& to);
    void SendTags();
    void SendPlace(const Peer& of, Peer& to);
    void NotKnown(const Peer& of, Peer& to);               // where they are, from now on
    void Hide(Hidden& what, uint32_t of, uint32_t to, bool shown);
    uint16_t RuleBits() const;
    void SendTime(uint32_t to, bool passed);
    void TellTime();
    void SendMoon(uint32_t to);
    void Midnight();
    bool TakeMoon(Peer& p, Reader& fields);
    void SendWeather(uint32_t to, uint8_t climate, uint8_t weather);
    void LeaveClimate(Peer& p);
    void WeatherAnew();
    void Introduce(Peer& p);                               // to the others, and the others to it
    void ForgetPlayer(Peer& p);
    bool TakeWarp(Peer& p, Reader& fields);
    bool TakeTime(Peer& p, Reader& fields);
    bool TakeWeather(Peer& p, Reader& fields);
    bool TakeHealth(Peer& p, Reader& fields);              // party.cpp
    void SendHealth(const Peer& of, Peer& to);
    bool TakeDown(Peer& p, Reader& fields);
    bool TakeHelpUp(Peer& p, Reader& fields);
    bool TakeBeaten(Peer& p, Reader& fields);
    void SetDown(Peer& p, bool down);
    void ReadFound();
    void SendAllFound(uint32_t to);
    bool TakeFound(Peer& p, Reader& fields);
    void Accept();
    bool Read(Peer& p);                                    // false: hang up
    bool Take(Peer& p, Kind kind, Reader fields);
    bool TakeHello(Peer& p, Kind kind, Reader& fields);
    bool TakeLogin(Peer& p, Kind kind, Reader& fields);
    bool TakeChest(Peer& p, Reader& fields);
    bool TakeClaim(Peer& p, Reader& fields);
    bool TakeGone(Peer& p, Reader& fields);
    bool TakeMobs(Peer& p, Reader& fields);
    bool TakeHit(Peer& p, Reader& fields);
    bool TakeStrike(Peer& p, Reader& fields);
    bool TakeDrop(Peer& p, Reader& fields);
    bool TakeTaken(Peer& p, Reader& fields);
    void SendNear(const Peer& p, Writer& message);         // to the others who can see it
    void Forget();                                         // what is too old
    void ReadChests();
    bool Shares(const std::string& item) const;
    void SendChest(Peer& p, const Chest& chest);
    bool TakeSave(Peer& p, Kind kind, Reader& fields);
    bool LetIn(Peer& p);
    void Send(Peer& p, Writer& message);
    void SendAll(uint32_t to, Writer& message, const Peer* except = nullptr);
    bool Flush(Peer& p);
    void MoreOfTheSave(Peer& p);
    bool Refuse(Peer& p, const std::string& why, Again again = kForGood);
    void MakeRoomForGone();
    Peer* Find(uint32_t number) const;

    ServerSetup m_Setup;
    Accounts m_Accounts;
    Events m_Nobody;
    Events* m_Events = &m_Nobody;
    uintptr_t m_Listener;
    uint16_t m_Port = 0;
    uint32_t m_NextNumber = 1;
    std::vector<std::unique_ptr<Peer>> m_Peers;
    struct Wrong { int times = 0; uint64_t last = 0; };
    bool TooManyWrong(const std::string& address);
    std::map<std::string, Wrong> m_New;                    // new players, by address; `last` is when the first of them came
    // By their numbers on the map: a name can be made up in many ways for one number.
    struct Chest { std::string name, item, who; };
    std::map<uint32_t, Chest> m_Chests;                    // opened ones, and by whom first
    std::map<uint8_t, std::string> m_Found;                // shrines and towers, and by whom first
    struct Claimed { uint32_t who; uint64_t since; };
    std::map<uint32_t, Claimed> m_Claims;                  // chests that are being opened
    struct GoneThing { std::string name; uint32_t who; uint64_t since; };
    std::map<uint32_t, GoneThing> m_Gone;                  // things of the map
    struct Owner { uint32_t who; uint64_t heard, hit; };
    std::map<uint32_t, Owner> m_Mobs;                      // whose game moves an enemy
    struct Loose { uint32_t who, theirs; Thing thing; uint64_t since; };
    std::map<uint32_t, Loose> m_Loose;
    const uint32_t m_World = std::random_device{}();       // m_Loose isn't kept: after a new start its numbers begin again
    uint32_t m_NextLoose = 1;
    uint64_t m_Forgot = 0;
    Hidden m_NoName, m_NoPlace;
    double m_Hour;                                         // at m_HourAt
    uint64_t m_HourAt, m_TimeTold = 0;
    double m_HourSeen = 0;                                 // at the last look: earlier than now, unless it is another day
    bool m_Moon = false;                                   // a blood moon tonight
    uint64_t m_LastMoon = 0;
    uint8_t m_Weather = kNatural;                          // for all, from an addon
    struct ClimateNow { uint32_t who; uint8_t weather; };
    std::map<uint8_t, ClimateNow> m_Climates;              // where someone is, and whose game says what the weather is there
    std::map<std::string, Wrong> m_Wrong;                  // passwords, by address
};

}  // namespace mp
