// How the players fare together: hearts next to names, helping each other up, what they have found, what plugins show and give.
// What they know of each other is in together.cpp.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include "config.hpp"
#include "known.hpp"
#include "peer.hpp"
#include "server.hpp"

namespace mp {
namespace {

constexpr float kHelpFrom = 6;                             // metres. The mod asks from nearer: both may have moved meanwhile
constexpr uint64_t kBlameMs = 10000, kBeatenMs = 3000;     // a blow counts as the reason that long; between two ends of the same player

std::string NameOfFind(uint8_t what) {                     // as in found.txt
    char name[16];
    const bool tower = what >= kFirstTower;
    snprintf(name, sizeof(name), tower ? "tower %02d" : "shrine %03d", tower ? what - kFirstTower : what);
    return name;
}

}  // namespace

// ---- hearts --------------------------------------------------------------------

void Server::SendHealth(const Peer& of, Peer& to) {        // it belongs to the name: where that is hidden this is, too
    if (!of.most || !(TagOf(of, to) & kTagName)) return;
    Writer m(Kind::Health);
    m.U32(of.number).U16(of.life).U16(of.most);
    Send(to, m);
}

bool Server::TakeHealth(Peer& p, Reader& fields) {
    const uint16_t life = fields.U16(), most = fields.U16();
    if (!fields.Done() || !most || life > kMostHealth || most > kMostHealth) return false;
    p.life = life;
    p.most = most;
    for (const auto& o : m_Peers) if (IsIn(o) && o.get() != &p) SendHealth(p, *o);
    return true;
}

// ---- down, and up again ----------------------------------------------------------
// Whether someone lies there is up to their game, and so is when it is too late.

void Server::SetDown(Peer& p, bool down) {
    if (p.down == down) return;
    p.down = down;
    Writer m(Kind::Down);
    m.U32(p.number).U8(down);
    SendAll(0, m, &p);
}

bool Server::TakeDown(Peer& p, Reader& fields) {
    const bool down = fields.U8() != 0;
    if (!fields.Done()) return false;
    SetDown(p, down && m_Setup.helpUp);
    return true;
}

bool Server::TakeHelpUp(Peer& p, Reader& fields) {
    const uint32_t whom = fields.U32();
    if (!fields.Done()) return false;
    Peer* o = Find(whom);
    if (!o || o == &p || o->leaving || !o->down || p.down || !(TagOf(*o, p) & kTagFriend) || !o->placed || !p.placed) return true;
    const float x = o->place.x - p.place.x, y = o->place.y - p.place.y, z = o->place.z - p.place.z;
    if (strcmp(o->place.map, p.place.map) != 0 || x * x + y * y + z * z > kHelpFrom * kHelpFrom) return true;
    SetDown(*o, false);
    m_Setup.say(p.player + " helped " + o->player + " up");
    Writer m(Kind::HelpUp);
    m.U32(p.number);
    Send(*o, m);
    return true;
}

bool Server::TakeBeaten(Peer& p, Reader& fields) {
    const uint32_t by = fields.U32();
    if (!fields.Done()) return false;
    SetDown(p, false);
    if (p.beaten && Now() - p.beaten < kBeatenMs) return true;
    p.beaten = Now();
    const bool so = by && by == p.hurtBy && Find(by) && Now() - p.hurtAt < kBlameMs;                   // else it is only what the game says
    m_Events->Beaten(p.number, so ? by : 0);
    return true;
}

// ---- for plugins ------------------------------------------------------------------

void Server::Board(uint32_t to, const std::string& title, const std::vector<std::pair<std::string, std::string>>& lines) {
    Writer m(Kind::Board);
    const auto n = static_cast<uint8_t>(lines.size() < kMaxBoard ? lines.size() : kMaxBoard);
    m.Text(title.c_str()).U8(n);
    for (uint8_t i = 0; i < n; ++i) m.Text(lines[i].first.c_str()).Text(lines[i].second.c_str());
    SendAll(to, m);
}

void Server::Countdown(uint32_t to, const std::string& text, uint16_t seconds) {
    Writer m(Kind::Countdown);
    m.Text(text.c_str()).U16(seconds);
    SendAll(to, m);
}

bool Server::Give(uint32_t to, const std::string& item) {  // only what is in chests: anything else could harm a save
    if (item.empty() || !known::Item(item) || (to ? !Find(to) : !Players())) return false;
    Writer m(Kind::Give);
    m.Text(item.c_str());
    SendAll(to, m);
    return true;
}

bool Server::HealthOf(uint32_t player, int& life, int& most, bool& down) const {
    const Peer* p = Find(player);
    if (!p || !p->most) return false;
    life = p->life;
    most = p->most;
    down = p->down;
    return true;
}

// ---- shrines and towers ----------------------------------------------------------
// The file has a line for each: "shrine 012 Zelda". Only what is found while SharedDiscoveries is on gets there.

void Server::ReadFound() {
    if (m_Setup.found.empty()) return;
    std::ifstream in(m_Setup.found);
    std::string line, kind, who;
    size_t bad = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        if (!(words >> kind)) continue;
        int number = -1;
        const bool tower = kind == "tower";
        if (!(words >> number >> who) || (!tower && kind != "shrine") || number < 0 || number >= (tower ? kFinds - kFirstTower : kFirstTower) ||
            !GoodFind(static_cast<uint8_t>(tower ? kFirstTower + number : number)) || !GoodName(who.c_str())) {
            ++bad;
            continue;
        }
        m_Found.try_emplace(static_cast<uint8_t>(tower ? kFirstTower + number : number), who);
    }
    in.clear();
    if (in.is_open() && in.seekg(-1, std::ios::end) && in.get() != '\n') std::ofstream(m_Setup.found, std::ios::app) << '\n';        // cut off by an editor
    if (bad) m_Setup.say(Utf8(m_Setup.found) + ": " + std::to_string(bad) + " lines make no sense and were skipped");
}

void Server::SendAllFound(uint32_t to) {
    for (const auto& f : m_Found) {
        Writer m(Kind::Found);
        m.U8(f.first).Text("");
        SendAll(to, m);
    }
}

bool Server::TakeFound(Peer& p, Reader& fields) {
    const uint8_t what = fields.U8();
    if (!fields.Done() || !GoodFind(what)) return false;
    if (!m_Setup.sharedDiscoveries || !m_Found.try_emplace(what, p.player).second) return true;
    m_Setup.say(p.player + " found " + NameOfFind(what));
    if (!m_Setup.found.empty()) {
        std::ofstream out(m_Setup.found, std::ios::app);
        out << NameOfFind(what) << ' ' << p.player << std::endl;
        if (!out) m_Setup.say("CAN'T WRITE " + Utf8(m_Setup.found) + ". Is the disk full?");
    }
    Writer m(Kind::Found);
    m.U8(what).Text(p.player.c_str());
    SendAll(0, m, &p);
    return true;
}

}  // namespace mp
