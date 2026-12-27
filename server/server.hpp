#pragma once
// The server without its window: the tests run it, too. One thread; call Step() again and again.
//
// Whatever arrives is untrusted: anyone who can reach the port can send anything.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "../shared/protocol.hpp"
#include "accounts.hpp"

namespace mp {

struct ServerSetup {
    std::string name = "BOTW server";
    std::string address = "127.0.0.1";                     // only this PC. "0.0.0.0": everyone who can reach it
    uint16_t port = kDefaultPort;                          // 0: any free one, see Port()
    size_t mostPlayers = 16;
    bool allowClientSaves = true;                          // false: a password, and the server keeps the saves
    std::filesystem::path players = "players";             // where; only used without allowClientSaves
    bool sharedProgression = false;                        // true: who has a chest opened for them also gets what was in it
    bool sharedWorld = true;                               // what one player takes from the ground, breaks or kills is gone for all
    bool pvp = true, pvpSlowTime = false;                  // players can hurt each other; with flurry rush and slow time while aiming
    std::filesystem::path chests;                          // the file with the opened ones; empty: forgotten when the server ends
    unsigned helloMs = 10000, silenceMs = 30000;           // time to get in, and to say anything afterwards
    std::function<void(const std::string&)> say = [](const std::string&) {};
};

class Events {                                             // for the plugins. Players are told by their number
public:
    virtual ~Events() = default;
    virtual bool Joining(const std::string& /*player*/, const std::string& /*address*/, std::string& /*why*/) { return true; }
    virtual void Joined(uint32_t) {}
    virtual void Left(uint32_t) {}
    virtual bool Moved(uint32_t, const Place&) { return true; }
    virtual void Message(uint32_t, const char* /*channel*/, const uint8_t*, size_t) {}
    virtual bool Opened(uint32_t, const char* /*chest*/, const char* /*item*/) { return true; }       // false: it isn't shared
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

private:
    struct Peer;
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
    void SendChest(Peer& p, const std::string& chest);
    bool TakeSave(Peer& p, Kind kind, Reader& fields);
    bool LetIn(Peer& p);
    void Send(Peer& p, Writer& message);
    void SendAll(uint32_t to, Writer& message, const Peer* except = nullptr);
    bool Flush(Peer& p);
    void MoreOfTheSave(Peer& p);
    bool Refuse(Peer& p, const std::string& why);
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
    struct Chest { std::string item, who; };
    std::map<std::string, Chest> m_Chests;                 // opened ones, and by whom first
    struct Claimed { uint32_t who; uint64_t since; };
    std::map<std::string, Claimed> m_Claims;               // chests that are being opened
    std::map<std::string, uint64_t> m_Gone;                // things of the map, and when
    struct Owner { uint32_t who; uint64_t heard, hit; };
    std::map<uint32_t, Owner> m_Mobs;                      // whose game moves an enemy
    struct Loose { uint32_t who, theirs; Thing thing; uint64_t since; };
    std::map<uint32_t, Loose> m_Loose;
    uint32_t m_NextLoose = 1;
    uint64_t m_Forgot = 0;
    std::map<std::string, Wrong> m_Wrong;                  // passwords, by address
};

}  // namespace mp
