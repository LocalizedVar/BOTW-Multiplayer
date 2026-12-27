#include "server.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <sstream>
#include "config.hpp"
#include "known.hpp"
#include "peer.hpp"
#include "../shared/sockets.hpp"

namespace mp {
namespace {

constexpr size_t kMostWaiting = 1024 * 1024;               // of a player who doesn't read
constexpr size_t kSaveAhead = 128 * 1024;                  // of a save, on its way to a player
constexpr size_t kMostSaved = 16 * 1024 * 1024;            // of one player, in one go
constexpr float kInSight = 250;                            // metres: further away nobody sees how someone stands
constexpr uint64_t kClaimMs = 30000;                       // to open a chest once one has begun
constexpr size_t kMostGone = 8000;                         // things of the map: half a megabyte for a player who joins
constexpr size_t kGoneAtOnce = 500;                        // so many make room when that is full: looking for the oldest takes a while
constexpr uint64_t kGoneMs = 168 * 60000;                  // between two blood moons, when the game puts them back
constexpr uint64_t kMobMs = 1500, kHitMs = 6000;           // without a word an enemy is free; who has hit it keeps it that long
constexpr size_t kMostMobs = 4000;
constexpr uint64_t kAgainMs = 30000;                       // an enemy that is told to be dead again so soon has not died twice
constexpr uint64_t kLooseMs = 20 * 60000;
constexpr uint64_t kStrikeMs = 150;                        // between two blows for the same player
constexpr int kMostStruck = 16;                            // at once: as many as the mod shows
constexpr int kMostHurt = 120;                             // quarter hearts
constexpr int kMostWrong = 5;                              // passwords from one address; then it has to wait
constexpr uint64_t kWrongMs = 60000;
constexpr int kMostNew = 10;                               // new players from one address in an hour: each gets a folder
constexpr uint64_t kNewMs = 60 * 60000;
constexpr size_t kMostKnocking = 8;                        // connections from one address that aren't in yet

// Of a table with `who`: whoever has most in it. They are the first to lose something when it is full.
template <class M> uint32_t Busiest(const M& all) {
    std::map<uint32_t, size_t> count;
    for (const auto& [number, one] : all) ++count[one.who];
    return std::max_element(count.begin(), count.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
}
static_assert(std::size(known::kChests) <= kMaxChests);    // only these are taken, so the mod has room for all of them

}  // namespace

uint64_t Now() {
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

bool InSight(const Place& a, const Place& b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return strcmp(a.map, b.map) == 0 && x * x + y * y + z * z < kInSight * kInSight;
}

bool SameName(const std::string& a, const std::string& b) {
    const auto small = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return small(x) == small(y); });
}

Server::Server(ServerSetup setup) : m_Setup(std::move(setup)), m_Accounts(m_Setup.players), m_Listener(static_cast<uintptr_t>(sockets::kNone)) {
    sockets::Begin();
    m_Hour = m_Setup.hour;
    m_HourAt = Now();
    m_HourSeen = m_Hour;
}

Server::~Server() {
    m_Peers.clear();
    if (const auto s = static_cast<sockets::Socket>(m_Listener); s != sockets::kNone) sockets::Close(s);
    sockets::End();
}

std::vector<uint32_t> Server::Numbers() const {
    std::vector<uint32_t> all;
    for (const auto& p : m_Peers) if (IsIn(p)) all.push_back(p->number);
    return all;
}

Server::Peer* Server::Find(uint32_t number) const {
    for (const auto& p : m_Peers) if (p && number && p->number == number) return p.get();
    return nullptr;
}
const std::string* Server::NameOf(uint32_t n) const { const Peer* p = Find(n); return p ? &p->player : nullptr; }
const Place* Server::PlaceOf(uint32_t n) const { const Peer* p = Find(n); return p && p->placed ? &p->place : nullptr; }

void Server::Say(uint32_t player, const std::string& text) {
    Writer m(Kind::Say);
    m.Text(text.c_str());
    SendAll(player, m);
}

void Server::Kick(uint32_t player, const std::string& why) { if (Peer* p = Find(player); p && !p->leaving) Refuse(*p, why); }

void Server::Send(uint32_t player, const char* channel, const void* data, size_t size) {
    Writer m(Kind::Addon);
    m.Text(channel).Bytes(data, size);
    if (m.Ok()) SendAll(player, m);
    else m_Setup.say(std::string("a message for ") + channel + " is too long and was not sent");
}

bool Server::Start(std::string& why) {
    ReadChests();
    ReadFound();
    sockaddr_in at{};
    at.sin_family = AF_INET;
    at.sin_port = htons(m_Setup.port);
    if (inet_pton(AF_INET, m_Setup.address.c_str(), &at.sin_addr) != 1) { why = "'" + m_Setup.address + "' is no address"; return false; }
    const sockets::Socket s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    m_Listener = static_cast<uintptr_t>(s);
    if (s != sockets::kNone) sockets::OnlyMine(s);
    if (s == sockets::kNone || bind(s, reinterpret_cast<sockaddr*>(&at), sizeof(at)) || listen(s, 16)) {
        why = "port " + std::to_string(m_Setup.port) + (sockets::Taken() ? " is taken" : " can't be opened, error " + std::to_string(sockets::Error()));
        return false;
    }
    sockets::DontWait(s);
    sockets::Length size = sizeof(at);
    getsockname(s, reinterpret_cast<sockaddr*>(&at), &size);
    m_Port = ntohs(at.sin_port);
    return true;
}

void Server::Accept() {
    for (;;) {
        sockaddr_in from{};
        sockets::Length size = sizeof(from);
        const sockets::Socket s = accept(static_cast<sockets::Socket>(m_Listener), reinterpret_cast<sockaddr*>(&from), &size);
        if (s == sockets::kNone) return;
        sockets::DontWait(s);
        sockets::AtOnce(s);
        char text[64] = "?";
        inet_ntop(AF_INET, &from.sin_addr, text, sizeof(text));
        const auto knocking = std::count_if(m_Peers.begin(), m_Peers.end(), [&](const auto& p) { return !p->number && p->from == text; });
        if (m_Peers.size() >= m_Setup.mostPlayers + 16 || static_cast<size_t>(knocking) >= kMostKnocking) { sockets::Close(s); continue; }
        auto p = std::make_unique<Peer>();
        p->socket = s;
        p->from = text;
        p->since = p->heard = Now();
        m_Peers.push_back(std::move(p));
    }
}

void Server::Step(int waitMs) {
    Forget();
    TellTime();
    for (const auto& p : m_Peers) if (p->sending) MoreOfTheSave(*p);
    std::vector<sockets::Watched> all{{static_cast<sockets::Socket>(m_Listener), POLLIN, 0}};
    for (const auto& p : m_Peers) all.push_back({p->socket, static_cast<short>(p->out.empty() ? POLLIN : POLLIN | POLLOUT), 0});
    if (sockets::Wait(all.data(), all.size(), waitMs) < 0) return;
    for (size_t i = 0; i + 1 < all.size(); ++i) {          // the time is asked anew each time: `heard` may be later than the start of this
        Peer& p = *m_Peers[i];
        const short what = all[i + 1].revents;
        const char* why = nullptr;
        if ((what & (POLLIN | POLLHUP | POLLERR)) && !Read(p)) why = "left";
        else if (!Flush(p)) why = "left";
        else if (p.leaving && p.out.empty()) why = "sent away";
        else if (!p.number && Now() - p.since > m_Setup.helloMs) why = "took too long to get in";
        else if (Now() - p.heard > m_Setup.silenceMs) why = "has gone silent";
        if (!why) continue;
        m_Setup.say((p.number ? "#" + std::to_string(p.number) + " " + p.player : p.from) + " " + why);
        if (p.number) {
            m_Events->Left(p.number);                      // while its name can still be asked for
            ForgetPlayer(p);
            Writer m(Kind::Left);
            m.U32(p.number);
            SendAll(0, m, &p);
        }
        m_Peers[i].reset();
    }
    std::erase(m_Peers, nullptr);
    if (!Players()) m_Moon = false;                        // their games go on without us: who comes back with one tonight says so
    if (all[0].revents) Accept();                          // last: `all` and `m_Peers` belong together above
}

bool Server::Read(Peer& p) {
    const int n = sockets::Receive(p.socket, p.in.Room(), p.in.RoomSize());
    if (n < 0 && sockets::NothingYet()) return true;
    if (n <= 0) return false;
    if (p.leaving) return true;                            // nothing it says counts any more
    p.heard = Now();
    p.in.Added(static_cast<size_t>(n));
    Kind kind; const uint8_t* fields; size_t size;
    while (!p.leaving && p.in.Next(kind, fields, size))
        if (!Take(p, kind, Reader(fields, size))) return false;
    if (p.leaving) p.in.Clear();
    return !p.in.Broken();
}

bool Server::Refuse(Peer& p, const std::string& why, Again again) {
    Writer m(Kind::Refused);
    m.Text(why.c_str()).U8(again);
    p.sending = false;
    Send(p, m);
    p.leaving = true;
    m_Setup.say((p.player.empty() ? p.from : p.player + " (" + p.from + ")") + " sent away: " + why);
    return true;
}

bool Server::Take(Peer& p, Kind kind, Reader fields) {
    if (p.step == Peer::kHello) return TakeHello(p, kind, fields);
    if (p.step == Peer::kPassword) return TakeLogin(p, kind, fields);
    switch (kind) {
        case Kind::Ping: {
            const uint32_t number = fields.U32();
            if (!fields.Done()) return false;
            Writer m(Kind::Pong);
            m.U32(number);
            Send(p, m);
            return true;
        }
        case Kind::Here: {
            Place at{};
            size_t size;
            const bool good = fields.Where(at);
            const uint8_t* pose = fields.Rest(size);
            if (!good || size > kMaxPose) return false;
            p.hidden = !m_Events->Moved(p.number, at);
            if (p.leaving) return true;
            p.place = at;
            p.placed = true;
            p.pose.assign(reinterpret_cast<const char*>(pose), size);
            for (const auto& o : m_Peers) if (IsIn(o) && o.get() != &p) SendPlace(p, *o);
            return true;
        }
        case Kind::Look: {
            if (!fields.Wears(p.look) || !fields.Done()) return false;
            p.dressed = true;
            Writer m(Kind::Looks);
            m.U32(p.number).Wears(p.look);
            SendAll(0, m, &p);
            return true;
        }
        case Kind::Opened: return TakeChest(p, fields);
        case Kind::Claim: return TakeClaim(p, fields);
        case Kind::Gone: return TakeGone(p, fields);
        case Kind::Mobs: return TakeMobs(p, fields);
        case Kind::Hit: return TakeHit(p, fields);
        case Kind::Strike: return TakeStrike(p, fields);
        case Kind::Drop: return TakeDrop(p, fields);
        case Kind::Taken: return TakeTaken(p, fields);
        case Kind::Warp: return TakeWarp(p, fields);
        case Kind::Time: return TakeTime(p, fields);
        case Kind::Weather: return TakeWeather(p, fields);
        case Kind::Moon: return TakeMoon(p, fields);
        case Kind::Health: return TakeHealth(p, fields);
        case Kind::Down: return TakeDown(p, fields);
        case Kind::HelpUp: return TakeHelpUp(p, fields);
        case Kind::Beaten: return TakeBeaten(p, fields);
        case Kind::Found: return TakeFound(p, fields);
        case Kind::Addon: {
            char channel[kMaxText + 1];
            fields.Text(channel);
            size_t n;
            const uint8_t* data = fields.Rest(n);
            if (!fields.Ok()) return false;
            m_Events->Message(p.number, channel, data, n);
            return true;
        }
        case Kind::SaveFile: case Kind::SaveData: case Kind::SaveEnd: return TakeSave(p, kind, fields);
        default: return false;
    }
}

bool Server::TakeHello(Peer& p, Kind kind, Reader& fields) {
    if (kind != Kind::Hello || fields.U32() != kMagic) return false;
    const uint16_t protocol = fields.U16();                // these three never change place, so that this answer always works
    if (!fields.Ok()) return false;
    if (protocol != kProtocol)
        return Refuse(
            p, protocol < kProtocol ? "Your mod is older than this server. Please update it." : "This server is older than your mod. It has to be updated.");
    char project[kMaxText + 1], player[kMaxText + 1];
    fields.Text(project);
    fields.Text(player);
    if (!fields.Done()) return false;
    if (!GoodName(player)) return Refuse(p, "A name has 1 to 16 letters, digits, _ or -");
    p.player = player;
    m_Setup.say(p.player + " knocks from " + p.from + " with " + project);
    if (m_Setup.allowClientSaves) return LetIn(p);
    if (TooManyWrong(p.from)) return Refuse(p, "Too many wrong passwords. Wait a minute.", kLater);
    p.known = m_Accounts.Find(p.player, p.account);
    if (!p.known) { Accounts::Random(p.account.salt, kSalt); p.account.rounds = kRounds; }
    Accounts::Random(p.nonce, kNonce);
    p.step = Peer::kPassword;
    Writer m(Kind::AskPassword);
    m.U8(p.known).Bytes(p.account.salt, kSalt).U32(p.account.rounds).Bytes(p.nonce, kNonce);
    Send(p, m);
    return true;
}

bool Server::TooManyWrong(const std::string& address) {
    const auto w = m_Wrong.find(address);
    if (w != m_Wrong.end() && Now() - w->second.last > kWrongMs) { m_Wrong.erase(w); return false; }
    return w != m_Wrong.end() && w->second.times >= kMostWrong;
}

bool Server::TakeLogin(Peer& p, Kind kind, Reader& fields) {
    if (kind == Kind::Register && !p.known) {
        fields.Bytes(p.account.stored.b, 32);
        if (!fields.Done()) return false;
        Wrong& made = m_New.try_emplace(p.from, Wrong{0, Now()}).first->second;
        if (Now() - made.last > kNewMs) made = {0, Now()};
        if (made.times >= kMostNew) return Refuse(p, "Too many new players from your address. Try again in an hour.", kLater);
        ++made.times;
        if (!m_Accounts.Add(p.player, p.account)) {
            m_Setup.say("CAN'T MAKE an account for " + p.player + ". Is the disk full, or is there a damaged account.txt in the folder of this name?");
            return Refuse(p, "This name can't be used. Ask the server's owner.");
        }
        m_Setup.say(p.player + " is new here");
        return LetIn(p);
    }
    if (kind != Kind::Login || !p.known) return false;
    uint8_t client[kNonce];
    Digest proof;
    fields.Bytes(client, kNonce);
    fields.Bytes(proof.b, 32);
    if (!fields.Done()) return false;
    if (TooManyWrong(p.from)) return Refuse(p, "Too many wrong passwords. Wait a minute.", kLater);        // again: others may have been waiting with it
    if (Proves(proof, p.account.stored, p.player.c_str(), p.nonce, client)) { m_Wrong.erase(p.from); return LetIn(p); }
    if (m_Wrong.size() > 10000) m_Wrong.clear();
    Wrong& w = m_Wrong[p.from];
    ++w.times;
    w.last = Now();
    return Refuse(p, "Wrong password for " + p.player, kOtherPassword);
}

bool Server::LetIn(Peer& p) {
    // The same player again: the old connection may be dead without the server knowing. With a password it is surely them.
    // It goes only once the new one is surely let in.
    Peer* before = nullptr;
    for (const auto& other : m_Peers) if (IsIn(other) && SameName(other->player, p.player)) before = other.get();
    if (before && m_Setup.allowClientSaves && before->from != p.from) return Refuse(p, "Someone here is already called " + p.player, kLater);
    if (Players() - (before ? 1 : 0) >= m_Setup.mostPlayers) return Refuse(p, "The server is full", kLater);
    std::string why = "The server doesn't let you in";
    if (!m_Events->Joining(p.player, p.from, why)) return Refuse(p, why);
    if (!m_Setup.allowClientSaves && !m_Accounts.Load(p.player, p.toSend)) {
        m_Setup.say("CAN'T READ the save of " + p.player + ". Is one of its files open somewhere, or damaged?");
        return Refuse(p, "Your save can't be read at the moment. Tell the server's owner", kLater);
    }
    if (before) Refuse(*before, "You have joined from somewhere else");

    p.number = m_NextNumber++;
    p.step = Peer::kIn;
    Writer welcome(Kind::Welcome);
    welcome.U32(p.number).U8(m_Setup.allowClientSaves).Text(m_Setup.name.c_str()).Text(("Joined " + m_Setup.name + " as " + p.player).c_str());
    Send(p, welcome);
    Writer rules(Kind::Rules);
    rules.U16(RuleBits()).U32(m_World).U16(static_cast<uint16_t>(m_Setup.tougherEnemies));
    Send(p, rules);
    p.sending = !m_Setup.allowClientSaves;
    Writer joined(Kind::Joined);
    joined.U32(p.number).Text(p.player.c_str());
    SendAll(0, joined, &p);
    for (const auto& other : m_Peers) {
        if (!IsIn(other) || other.get() == &p) continue;
        Writer m(Kind::Joined);
        m.U32(other->number).Text(other->player.c_str());
        Send(p, m);
        if (other->dressed) {
            Writer look(Kind::Looks);
            look.U32(other->number).Wears(other->look);
            Send(p, look);
        }
    }
    Introduce(p);
    // Not those they have opened themself: with an older save these are closed again, and what is in them is theirs.
    for (const auto& [number, chest] : m_Chests) if (!SameName(chest.who, p.player)) SendChest(p, chest);
    for (const auto& [number, thing] : m_Gone) {
        Writer m(Kind::Gone);
        m.Text(thing.name.c_str()).U32(0);
        Send(p, m);
    }
    for (const auto& [number, l] : m_Loose) {
        Writer m(Kind::Drop);
        m.U32(number).U32(l.who).U32(l.theirs).One(l.thing);
        Send(p, m);
    }
    m_Setup.say("#" + std::to_string(p.number) + " " + p.player + " joined");
    m_Events->Joined(p.number);
    return true;
}

// ---- chests ----------------------------------------------------------------
// The file has a line for each: its name, what was in it (- is nothing), who opened it.

void Server::ReadChests() {
    if (m_Setup.chests.empty()) return;
    std::ifstream in(m_Setup.chests);
    std::string line, name, item, who;
    size_t bad = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        if (!(words >> name)) continue;
        if (!(words >> item >> who) || !GoodChest(name.c_str()) || !known::Chest(NumberAtEnd(name.c_str())) || !(item == "-" || known::Item(item.c_str())) ||
            !GoodName(who.c_str())) {
            ++bad;
            continue;
        }
        m_Chests.try_emplace(NumberAtEnd(name.c_str()), name, item == "-" ? "" : item, who);
    }
    in.clear();
    if (in.is_open() && in.seekg(-1, std::ios::end) && in.get() != '\n') std::ofstream(m_Setup.chests, std::ios::app) << '\n';      // cut off by an editor
    if (bad) m_Setup.say(Utf8(m_Setup.chests) + ": " + std::to_string(bad) + " lines make no sense and were skipped");
}

// The keys of a shrine are needed by everyone who does it alone. So are two things a quest or a shrine waits for, unless everyone gets them.
bool Server::Shares(const std::string& item) const {
    if (item.starts_with("KeySmall")) return false;
    return m_Setup.sharedProgression || (item != "Obj_Maracas" && item != "Obj_Armor_115_Head");
}

void Server::SendChest(Peer& p, const Chest& c) {
    if (!Shares(c.item)) return;
    Writer m(Kind::Opened);
    m.Text(c.name.c_str()).Text(m_Setup.sharedProgression ? c.item.c_str() : "").Text(c.who.c_str());
    Send(p, m);
}

bool Server::TakeChest(Peer& p, Reader& fields) {
    char name[kMaxChest], item[kMaxThing];
    if (!fields.Name(name) || !fields.Name(item) || !fields.Done() || !GoodChest(name) || !GoodItem(item)) return false;
    const uint32_t number = NumberAtEnd(name);
    if (!known::Chest(number)) { m_Setup.say(p.player + " names a chest that the game doesn't have: " + name); return true; }
    if (!known::Item(item)) {                              // would go into the others' saves
        if (item[0]) m_Setup.say(p.player + " names something that is in no chest: " + item);
        item[0] = 0;
    }
    if (m_Chests.contains(number)) return true;            // opened before, and everyone has been told
    if (!m_Events->Opened(p.number, name, item) || p.leaving) return true;
    const Chest& chest = m_Chests[number] = {name, item, p.player};
    m_Claims.erase(number);
    m_Setup.say(p.player + " opened " + name + (item[0] ? std::string(", ") + item : ""));
    if (!m_Setup.chests.empty()) {
        std::ofstream out(m_Setup.chests, std::ios::app);
        out << name << ' ' << (item[0] ? item : "-") << ' ' << p.player << std::endl;
        if (!out) m_Setup.say("CAN'T WRITE " + Utf8(m_Setup.chests) + ". Is the disk full?");
    }
    for (const auto& o : m_Peers) if (IsIn(o) && o.get() != &p) SendChest(*o, chest);
    return true;
}

// ---- the world -------------------------------------------------------------
// None of this is kept when the server ends: the saves have it.

// Whoever begins first opens it. One who doesn't finish, because there was no room for what is in it, leaves it to the others after a while.
// One that isn't shared is still closed for the others, and full.
bool Server::TakeClaim(Peer& p, Reader& fields) {
    char name[kMaxChest];
    if (!fields.Name(name) || !fields.Done() || !GoodChest(name)) return false;
    const uint32_t number = NumberAtEnd(name);
    const auto chest = m_Chests.find(number);
    const auto claim = m_Claims.find(number);
    // Their own again: with an older save.
    bool yours = chest == m_Chests.end() || !Shares(chest->second.item) || SameName(chest->second.who, p.player);
    if (yours && claim != m_Claims.end()) yours = claim->second.who == p.number || !Find(claim->second.who) || Now() - claim->second.since > kClaimMs;
    if (yours && known::Chest(number)) m_Claims[number] = {p.number, Now()};
    Writer m(Kind::Claim);
    m.Text(name).U8(yours);
    Send(p, m);
    return true;
}

bool Server::TakeGone(Peer& p, Reader& fields) {
    char name[kMaxChest];
    if (!fields.Name(name) || !fields.Done() || !GoodThing(name)) return false;
    const uint32_t number = NumberAtEnd(name);
    if (!m_Setup.sharedWorld || !number) return true;
    if (!m_Gone.contains(number) && m_Gone.size() >= kMostGone) MakeRoomForGone();
    const auto before = m_Gone.find(number);
    const bool died = before == m_Gone.end() || Now() - before->second.since > kAgainMs;
    m_Gone[number] = {name, p.number, Now()};
    Writer m(Kind::Gone);
    m.Text(name).U32(p.number);
    SendAll(0, m, &p);                                     // also when it was gone before: then it had come back for them
    const std::string thing = name;                        // "MainField_Enemy_Bokoblin_Junior_1234"
    const size_t from = thing.find('_') + 1;
    if (died && thing.compare(from, 6, "Enemy_") == 0) m_Events->Killed(p.number, thing.substr(from, thing.rfind('_') - from).c_str());
    return true;
}

void Server::MakeRoomForGone() {                           // the oldest ones of whoever has taken most
    const uint32_t most = Busiest(m_Gone);
    std::vector<std::pair<uint64_t, uint32_t>> theirs;
    for (const auto& [number, g] : m_Gone) if (g.who == most) theirs.emplace_back(g.since, number);
    std::sort(theirs.begin(), theirs.end());
    theirs.resize(std::min(theirs.size(), kGoneAtOnce));
    for (const auto& [since, number] : theirs) m_Gone.erase(number);
    m_Setup.say("Too much is gone in the world. Who comes later doesn't hear of the " + std::to_string(theirs.size()) + " oldest things that #" +
                std::to_string(most) + " has taken");
}

void Server::SendNear(const Peer& p, Writer& message) {
    for (const auto& o : m_Peers)
        if (IsIn(o) && o.get() != &p && o->placed && p.placed && InSight(o->place, p.place)) Send(*o, message);
}

// An enemy is moved by one player's game, its owner's. Whoever tells of one that has no owner gets it. It changes hands
//   - when its owner hasn't told of it for kMobMs: they are away, or it sleeps there;
//   - when someone hits it (TakeHit): it turns to them;
//   - when someone asks for it (`mine`), because they are clearly nearer or have just hit it: but not within kHitMs after another one's hit.
// What others say of it is left out; only the owner's word goes to those who can see it.
bool Server::TakeMobs(Peer& p, Reader& fields) {
    const uint8_t n = fields.U8();
    if (n > kMaxMobs) return false;
    Mob all[kMaxMobs];
    uint8_t good = 0;
    const uint64_t now = Now();
    for (uint8_t i = 0; i < n; ++i) {
        Mob& m = all[good];
        if (!fields.One(m)) return false;
        const auto found = m_Mobs.find(m.number);
        if (found == m_Mobs.end() && m_Mobs.size() >= kMostMobs) continue;
        const bool isFree = found == m_Mobs.end() || now - found->second.heard > kMobMs || !Find(found->second.who);
        if (!isFree && found->second.who != p.number && (!m.mine || now - found->second.hit < kHitMs)) continue;
        Owner& o = m_Mobs[m.number];
        o = {p.number, now, o.who == p.number ? o.hit : 0};
        ++good;
    }
    if (!fields.Done()) return false;
    if (!m_Setup.sharedWorld || !good) return true;
    Writer m(Kind::Mobs);
    m.U32(p.number).U8(good);
    for (uint8_t i = 0; i < good; ++i) m.One(all[i]);
    SendNear(p, m);
    return true;
}

// Whoever hits an enemy has it from then on: it turns to them, and they see at once what the hit does.
bool Server::TakeHit(Peer& p, Reader& fields) {
    const uint32_t number = fields.U32();
    const uint16_t lost = fields.U16();
    if (!fields.Done() || !number) return false;
    if (!m_Setup.sharedWorld || !lost) return true;
    if (m_Mobs.contains(number) || m_Mobs.size() < kMostMobs) m_Mobs[number] = {p.number, Now(), Now()};
    Writer m(Kind::Hit);
    m.U32(p.number).U32(number).U16(lost);
    SendNear(p, m);
    return true;
}

bool Server::TakeStrike(Peer& p, Reader& fields) {
    const uint32_t whom = fields.U32();
    const int hurt = std::min<int>(fields.U16(), kMostHurt);
    const uint8_t down = fields.U8();
    if (!fields.Done()) return false;
    Peer* o = Find(whom);
    if (!m_Setup.pvp || !hurt || !o || o == &p || o->leaving || !o->placed || !p.placed || !InSight(o->place, p.place)) return true;
    const uint64_t now = Now();                            // one blow can reach several, but each of them only once
    std::erase_if(p.struck, [&](const auto& s) { return now - s.second >= kStrikeMs; });
    if (p.struck.contains(whom) || p.struck.size() >= kMostStruck) return true;
    p.struck[whom] = now;
    if (p.team && p.team == o->team && !m_Setup.friendlyFire) return true;
    if (!m_Events->Hurting(p.number, whom, static_cast<uint32_t>(hurt)) || p.leaving || o->leaving) return true;
    Writer m(Kind::Strike);
    m.U32(p.number).U16(static_cast<uint16_t>(hurt)).U8(down != 0);
    Send(*o, m);
    o->hurtBy = p.number;
    o->hurtAt = now;
    return true;
}

bool Server::TakeDrop(Peer& p, Reader& fields) {
    const uint32_t theirs = fields.U32();
    Thing t{};
    if (!fields.One(t) || !fields.Done()) return false;
    if (!m_Setup.sharedWorld) return true;
    for (const auto& [number, l] : m_Loose) if (l.who == p.number && l.theirs == theirs) return true;      // told twice
    if (m_Loose.size() >= kMaxLoose) {                    // the oldest one of whoever has dropped most makes room
        const uint32_t most = Busiest(m_Loose);
        const auto goes = std::find_if(m_Loose.begin(), m_Loose.end(), [&](const auto& l) { return l.second.who == most; });
        Writer old(Kind::Taken);
        old.U32(goes->first).U32(0);
        SendAll(0, old);
        m_Loose.erase(goes);
    }
    Tame(t);
    const uint32_t number = m_NextLoose++;
    m_Loose[number] = {p.number, theirs, t, Now()};
    Writer m(Kind::Drop);
    m.U32(number).U32(p.number).U32(theirs).One(t);
    SendAll(0, m);
    return true;
}

bool Server::TakeTaken(Peer& p, Reader& fields) {
    const uint32_t number = fields.U32();
    if (!fields.Done()) return false;
    if (!m_Loose.erase(number)) return true;               // someone was faster
    Writer m(Kind::Taken);
    m.U32(number).U32(p.number);
    SendAll(0, m);
    return true;
}

void Server::Forget() {
    const uint64_t now = Now();
    if (now - m_Forgot < 5000) return;
    m_Forgot = now;
    std::erase_if(m_New, [&](const auto& n) { return now - n.second.last > kNewMs; });
    std::erase_if(m_Claims, [&](const auto& c) { return now - c.second.since > kClaimMs; });
    std::erase_if(m_Gone, [&](const auto& g) { return now - g.second.since > kGoneMs; });
    std::erase_if(m_Mobs, [&](const auto& m) { return now - m.second.heard > 60000; });
    while (!m_Loose.empty() && now - m_Loose.begin()->second.since > kLooseMs) {
        Writer m(Kind::Taken);
        m.U32(m_Loose.begin()->first).U32(0);
        SendAll(0, m);
        m_Loose.erase(m_Loose.begin());
    }
}

// A file is only taken while it is asked for, so that a slow player costs no more than one save in memory.
void Server::MoreOfTheSave(Peer& p) {
    while (p.out.size() < kSaveAhead) {
        if (p.toSend.empty()) {
            Writer m(Kind::SaveEnd);
            m.U32(p.files);
            Send(p, m);
            p.sending = false;
            return;
        }
        const auto& [name, content] = *p.toSend.begin();
        if (p.sent == 0) {
            Writer m(Kind::SaveFile);
            m.Text(name.c_str()).U32(static_cast<uint32_t>(content.size()));
            Send(p, m);
            ++p.files;
        }
        const size_t n = std::min(kChunk, content.size() - p.sent);
        if (n) {
            Writer m(Kind::SaveData);
            m.Bytes(content.data() + p.sent, n);
            Send(p, m);
            p.sent += n;
        }
        if (p.sent == content.size()) { p.toSend.erase(p.toSend.begin()); p.sent = 0; }
    }
}

// A save comes as SaveFile (name and size), then its content in as many SaveData as it takes, and so on for each file; SaveEnd says how many there were.
// Nothing is kept before that. `whole`: the last file is as long as it was said to be.
bool Server::TakeSave(Peer& p, Kind kind, Reader& fields) {
    if (m_Setup.allowClientSaves) return false;
    const bool whole = p.file.empty() || p.arriving[p.file].size() == p.fileSize;
    if (kind == Kind::SaveFile) {
        char name[kMaxText + 1];
        fields.Text(name);
        const uint32_t size = fields.U32();
        if (!fields.Done() || !whole || !GoodSaveName(name) || size > kMaxSaveFile || p.arriving.contains(name) || p.arriving.size() >= kMaxSaveFiles ||
            p.arrived + size > kMostSaved)
            return false;
        p.arrived += size;
        p.file = name;
        p.fileSize = size;
        p.arriving[p.file];
        return true;
    }
    if (kind == Kind::SaveData) {
        size_t n;
        const uint8_t* data = fields.Rest(n);
        if (p.file.empty() || n > p.fileSize - p.arriving[p.file].size()) return false;
        p.arriving[p.file].append(reinterpret_cast<const char*>(data), n);
        return true;
    }
    if (fields.U32() != p.arriving.size() || !fields.Done() || !whole) return false;
    const SaveFiles files = std::move(p.arriving);
    p.arriving.clear();
    p.file.clear();
    p.fileSize = p.arrived = 0;
    bool wanted = true;
    for (const auto& [name, content] : files) wanted = wanted && m_Events->Saving(p.number, name, content);
    if (p.leaving) return true;
    using Kept = Accounts::Kept;
    const Kept kept = wanted ? m_Accounts.Keep(p.player, files) : Kept::NoRoom;
    if (kept == Kept::Yes) m_Setup.say(p.player + " saved, " + std::to_string(files.size()) + " files");
    else if (kept == Kept::Failed) m_Setup.say("CAN'T WRITE the save of " + p.player + ". Is the disk full?");
    else m_Setup.say(p.player + "'s save " + (wanted ? "is more than one player may have here" : "was turned down by a plugin"));
    Writer m(kept == Kept::Yes ? Kind::SaveKept : Kind::SaveNotKept);
    if (kept == Kept::Failed) m.U8(1).Text("The server couldn't keep your save! It is sent again soon.");
    else if (kept == Kept::NoRoom)
        m.U8(0).Text(wanted ? "Your saves are more than the server keeps for one player. This one was not kept!"
                            : "The server doesn't want this save. It was not kept!");
    Send(p, m);
    return true;
}

void Server::SendAll(uint32_t to, Writer& message, const Peer* except) {
    for (const auto& p : m_Peers) if (IsIn(p) && p.get() != except && (!to || p->number == to)) Send(*p, message);
}

void Server::Send(Peer& p, Writer& message) {
    const uint8_t* frame = message.Frame();
    p.out.append(reinterpret_cast<const char*>(frame), message.Size());
}

bool Server::Flush(Peer& p) {
    while (!p.out.empty()) {
        const int n = sockets::Send(p.socket, p.out.data(), p.out.size());
        if (n < 0 && sockets::NothingYet()) break;
        if (n <= 0) return false;
        p.out.erase(0, static_cast<size_t>(n));
    }
    return p.out.size() <= kMostWaiting;
}

}  // namespace mp
