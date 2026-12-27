#include "client.hpp"

namespace mp {
namespace {

template <size_t N> void Copy(char (&to)[N], const char* from) {
    size_t i = 0;
    for (; from[i] && i + 1 < N; ++i) to[i] = from[i];
    to[i] = 0;
}
bool Equal(const Place& a, const Place& b) {
    for (size_t i = 0; i < sizeof(a.map); ++i) { if (a.map[i] != b.map[i]) return false; if (!a.map[i]) break; }
    return a.x == b.x && a.y == b.y && a.z == b.z && a.turn == b.turn && a.motion == b.motion;
}

}  // namespace

void Client::GivePassword(const char* password) {
    Lock l(m_Busy);
    Copy(m_Password, password);
    m_HasPassword = password[0] != 0;
}
void Client::SetWhy(const char* text) { Lock l(m_Busy); Copy(m_Why, text); }
void Client::Why(char (&out)[kMaxText + 1]) { Lock l(m_Busy); Copy(out, m_Why); }
void Client::At(const Place& place) { At(place, nullptr, 0); }
void Client::At(const Place& place, const void* pose, size_t size) {
    Lock l(m_Busy);
    m_Place = place;
    m_PoseSize = size <= kMaxPose ? size : 0;
    for (size_t i = 0; i < m_PoseSize; ++i) m_Pose[i] = static_cast<const uint8_t*>(pose)[i];
    m_Placed = true;
}
void Client::Wears(const Look& look) {
    Lock l(m_Busy);
    m_Look = look;
    for (int i = 0; i < 6; ++i) if (!GoodClothes(i, look.clothes[i])) m_Look.clothes[i][0] = 0;
    for (int i = 0; i < 3; ++i) if (!GoodWeapon(i, look.weapon[i])) m_Look.weapon[i][0] = 0;
    m_Dressed = m_LookNew = true;
}
void Client::Opened(const char* chest, const char* item) {
    if (!GoodChest(chest)) return;
    Lock l(m_Busy);
    if (m_ChestCount == 64) return;
    Copy(m_Chests[m_ChestCount].chest, chest);
    Copy(m_Chests[m_ChestCount++].item, GoodItem(item) ? item : "");
}

unsigned Client::Others(Other* out, unsigned most) {
    if (m_State != State::Online) return 0;
    Lock l(m_Busy);
    unsigned n = 0;
    for (const Other& o : m_Others) if (o.number && n < most) out[n++] = o;
    return n;
}

bool Client::SendAddon(const char* channel, const void* data, size_t size) {
    if (m_State != State::Online || size > kMaxFrame - kMaxText - 2) return false;
    Writer m(Kind::Addon);
    return Later(m.Text(channel).Bytes(data, size));
}
bool Client::Later(Writer& m) {
    if (m_State != State::Online || !m.Ok()) return false;
    Lock l(m_Busy);
    if (m_AddonSize + m.Size() > sizeof(m_AddonData)) return false;
    const uint8_t* f = m.Frame();
    for (size_t i = 0; i < m.Size(); ++i) m_AddonData[m_AddonSize++] = f[i];
    return true;
}

void Client::Gone(const char* thing) {
    if (!GoodThing(thing)) return;
    Lock l(m_Busy);
    if (m_GoneCount < 256) Copy(m_GoneThings[m_GoneCount++], thing);
}
bool Client::Claim(const char* chest) { Writer m(Kind::Claim); return GoodChest(chest) && Later(m.Text(chest)); }
bool Client::Hit(uint32_t mob, uint16_t lost) { Writer m(Kind::Hit); return mob && Later(m.U32(mob).U16(lost)); }
bool Client::Strike(uint32_t whom, uint16_t quarters, bool down) { Writer m(Kind::Strike); return Later(m.U32(whom).U16(quarters).U8(down)); }
bool Client::Drop(uint32_t ours, const Thing& thing) { Writer m(Kind::Drop); return GoodLoose(thing.name) && Later(m.U32(ours).One(thing)); }
bool Client::Taken(uint32_t number) { Writer m(Kind::Taken); return Later(m.U32(number)); }
bool Client::Mobs(const Mob* mobs, unsigned count) {
    if (!count || count > kMaxMobs) return false;
    Writer m(Kind::Mobs);
    m.U8(static_cast<uint8_t>(count));
    for (unsigned i = 0; i < count; ++i) {
        Mob one = mobs[i];
        if (!names::Plain(one.does, kMaxThing)) one.does[0] = 0;           // else the server would hang up
        m.One(one);
    }
    return Later(m);
}
bool Client::NameOf(uint32_t number, char (&out)[kMaxName + 1]) {
    Lock l(m_Busy);
    const Other* o = Find(number);
    if (o) Copy(out, o->player);
    return o != nullptr;
}

Other* Client::Find(uint32_t number) {
    for (Other& o : m_Others) if (number && o.number == number) return &o;
    return nullptr;
}

void Client::Wait(unsigned ms) {
    const uint64_t until = network::Milliseconds() + ms;
    while (!m_Stop && network::Milliseconds() < until) network::Sleep(ms < 50 ? ms : 50);
}

void Client::Prepare() {
    SetWhy("");
    m_Stop = m_Known = m_HaveSaves = m_Uploading = false;
    m_Mode = kUnknown;
    m_Number = 0;
    m_State = State::Connecting;
}

bool Client::Send(Writer& m) { return m.Ok() && network::Send(m_Connection, m.Frame(), m.Size()); }

void Client::Run() {
    if (!network::Start()) { SetWhy("There is no network"); Say("no network"); m_State = State::Refused; return; }
    unsigned retry = setup.firstRetryMs;
    bool told = false;                                     // one line for a server that is away, not one per try
    while (!m_Stop) {
        m_State = State::Connecting;
        m_Number = 0;                                      // else a failed try would look like one more lost connection
        m_Connection = network::Open(setup.address, setup.port);
        if (m_Connection < 0) {
            if (!told) Say("the server can't be reached, trying again");
            told = true;
        } else {
            Talk(m_Connection);
            network::Close(m_Connection);
            m_Connection = -1;
            if (m_Uploading) { setup.saves->Done(false); m_Uploading = false; }
        }
        const bool wasIn = m_Number != 0;
        {
            Lock l(m_Busy);
            for (Other& o : m_Others) o = {};
            m_AddonSize = 0;
        }
        if (m_State == State::Refused) return;             // asking again would change nothing
        if (m_State == State::NeedsPassword) {
            while (!m_Stop && !m_HasPassword) network::Sleep(50);
            continue;
        }
        m_State = State::Offline;
        if (wasIn) { retry = setup.firstRetryMs; told = false; Show("Connection lost. Trying again..."); }
        Wait(retry);
        if (!wasIn) retry = retry * 2 < setup.lastRetryMs ? retry * 2 : setup.lastRetryMs;
    }
}

void Client::Talk(int connection) {
    m_In.Clear();
    m_LoggedIn = m_Taking = false;
    m_File[0] = 0;
    m_FileSize = m_FileAt = 0;
    m_Files = 0;
    m_SaveAt = 0;
    Writer hello(Kind::Hello);
    hello.U32(kMagic).U16(kProtocol).Text(setup.project).Text(setup.player);
    if (!Send(hello)) return;
    uint64_t heard = network::Milliseconds();
    m_PingAt = heard;
    while (!m_Stop) {
        const int n = network::Receive(connection, m_In.Room(), m_In.RoomSize(), 15);
        const uint64_t now = network::Milliseconds();
        if (n < 0) { Say("the connection is gone"); return; }
        if (n > 0) {
            heard = now;
            m_In.Added(static_cast<size_t>(n));
            Kind kind; const uint8_t* fields; size_t size;
            while (m_In.Next(kind, fields, size))
                if (!Take(kind, Reader(fields, size))) return;
            if (m_In.Broken()) { Say("this isn't our server"); return; }
        }
        if (now - heard > setup.silenceMs) { Say("no word from the server"); return; }
        if (m_State == State::Online && !Work(now)) { Say("the connection is gone"); return; }
    }
}

bool Client::Work(uint64_t now) {
    if (now - m_PingAt >= setup.pingMs) {
        m_PingAt = now;
        Writer ping(Kind::Ping);
        ping.U32(++m_PingNumber);
        if (!Send(ping)) return false;
    }
    if (now - m_PlaceAt >= setup.placeMs) {
        Writer here(Kind::Here), look(Kind::Look);
        bool any, dressed;
        {
            Lock l(m_Busy);
            any = m_Placed;
            dressed = m_LookNew;
            if (any) here.Where(m_Place).Bytes(m_Pose, m_PoseSize);
            if (dressed) look.Wears(m_Look);
            m_Placed = m_LookNew = false;
        }
        if (any) m_PlaceAt = now;
        if ((dressed && !Send(look)) || (any && !Send(here))) return false;
    }
    if (!SendChests() || !SendGone()) return false;
    size_t addons;
    { Lock l(m_Busy); addons = m_AddonSize; }
    if (addons) {                                          // only this thread takes away, others only add at the end
        if (!network::Send(m_Connection, m_AddonData, addons)) return false;
        Lock l(m_Busy);
        for (size_t i = addons; i < m_AddonSize; ++i) m_AddonData[i - addons] = m_AddonData[i];
        m_AddonSize -= addons;
    }
    return m_Mode != kTheirs || !m_HaveSaves || m_Uploading || now < m_SaveAt || !setup.saves->Changed() || SendSaves();
}

bool Client::SendChests() {
    for (;;) {
        Writer m(Kind::Opened);
        {
            Lock l(m_Busy);
            if (!m_ChestCount) return true;
            m.Text(m_Chests[0].chest).Text(m_Chests[0].item);
        }
        if (!Send(m)) return false;                        // it stays in the list for the next connection
        Lock l(m_Busy);                                    // only this thread takes away, others only add at the end
        --m_ChestCount;
        for (unsigned i = 0; i < m_ChestCount; ++i) m_Chests[i] = m_Chests[i + 1];
    }
}

bool Client::SendGone() {                                  // as SendChests()
    for (;;) {
        Writer m(Kind::Gone);
        {
            Lock l(m_Busy);
            if (!m_GoneCount) return true;
            m.Text(m_GoneThings[0]);
        }
        if (!Send(m)) return false;
        Lock l(m_Busy);
        --m_GoneCount;
        for (unsigned i = 0; i < m_GoneCount; ++i) Copy(m_GoneThings[i], m_GoneThings[i + 1]);
    }
}

bool Client::SendSaves() {
    m_Uploading = true;
    uint32_t files = 0;
    char file[64];
    size_t size;
    while (setup.saves->Next(file, size)) {
        Writer m(Kind::SaveFile);
        m.Text(file).U32(static_cast<uint32_t>(size));
        if (!Send(m)) return false;
        ++files;
        for (size_t at = 0; at < size;) {
            uint8_t part[kChunk];
            const size_t n = setup.saves->Get(at, part, size - at < kChunk ? size - at : kChunk);
            if (!n) { Say("a save file can't be read"); return false; }
            Writer d(Kind::SaveData);
            d.Bytes(part, n);
            if (!Send(d)) return false;
            at += n;
        }
    }
    Writer end(Kind::SaveEnd);
    end.U32(files);
    return Send(end);
}

bool Client::Answer(Reader& fields) {
    uint8_t salt[kSalt], server[kNonce], mine[kNonce];
    m_Known = fields.U8() != 0;
    fields.Bytes(salt, kSalt);
    const uint32_t rounds = fields.U32();
    fields.Bytes(server, kNonce);
    if (!fields.Done() || rounds < kRounds || rounds > 1000000) { Say("a broken question for the password"); return false; }
    char password[sizeof(m_Password)];
    { Lock l(m_Busy); Copy(password, m_Password); }
    if (!password[0]) { m_State = State::NeedsPassword; return false; }
    const Digest key = KeyOf(password, salt, rounds);
    m_LoggedIn = true;
    if (!m_Known) {
        Writer m(Kind::Register);
        m.Bytes(StoredOf(key).b, 32);
        return Send(m);
    }
    network::Random(mine, kNonce);
    Writer m(Kind::Login);
    m.Bytes(mine, kNonce).Bytes(ProofOf(key, setup.player, server, mine).b, 32);
    return Send(m);
}

bool Client::Take(Kind kind, Reader fields) {
    char text[kMaxText + 1];
    switch (kind) {
        case Kind::AskPassword: return m_State == State::Connecting && !m_LoggedIn && Answer(fields);
        case Kind::Welcome: {
            const uint32_t number = fields.U32(), mode = fields.U8() ? kOwn : kTheirs;
            fields.Text(text);
            fields.Text(text);
            if (!fields.Ok() || !number) { Say("a broken welcome"); return false; }
            const char* no = nullptr;
            if (m_Mode != kUnknown && m_Mode != mode) no = "The server has changed who keeps the saves. Please restart the game.";
            else if (mode == kTheirs && !setup.saves) no = "This server keeps the saves, and this mod can't do that";
            if (no) { SetWhy(no); Show(no); m_State = State::Refused; return false; }
            m_Mode = mode;
            m_Number = number;
            m_PlaceAt = 0;
            { Lock l(m_Busy); m_LookNew = m_Dressed; }
            SetWhy("");
            m_State = State::Online;
            Show(text);
            return true;
        }
        case Kind::Refused:
            fields.Text(text);
            SetWhy(text);
            Show(text);
            if (m_LoggedIn && !m_Number) {                 // most likely the password: ask for it again
                GivePassword("");
                m_State = State::NeedsPassword;
            } else m_State = State::Refused;
            return false;
        case Kind::Pong:
            if (fields.U32() == m_PingNumber && fields.Ok()) {
                m_RoundTrip = static_cast<uint32_t>(network::Milliseconds() - m_PingAt);
                m_Pongs = m_Pongs + 1;
            }
            return true;
        case Kind::Joined: {
            const uint32_t number = fields.U32();
            fields.Text(text);
            if (!fields.Ok() || !number) return false;
            Lock l(m_Busy);
            Other* o = Find(number);
            for (Other& free : m_Others) if (!o && !free.number) o = &free;
            if (!o) return true;
            *o = {};
            o->number = number;
            Copy(o->player, text);
            return true;
        }
        case Kind::Left: {
            const uint32_t number = fields.U32();
            Lock l(m_Busy);
            if (Other* o = Find(number)) *o = {};
            return true;
        }
        case Kind::There: {
            const uint32_t number = fields.U32();
            Place p{};
            if (!fields.Where(p)) return true;
            Lock l(m_Busy);
            size_t size;
            const uint8_t* pose = fields.Rest(size);
            if (Other* o = Find(number); o && size <= kMaxPose) {
                if (!size && o->placed && Equal(o->place, p) && !o->poseSize) return true;
                o->place = p;
                o->placed = true;
                for (size_t i = 0; i < size; ++i) o->pose[i] = pose[i];
                o->poseSize = static_cast<uint16_t>(size);
                ++o->news;
            }
            return true;
        }
        case Kind::Looks: {
            const uint32_t number = fields.U32();
            Look look;
            if (!fields.Wears(look)) return true;
            Lock l(m_Busy);
            if (Other* o = Find(number)) { o->look = look; o->dressed = true; }
            return true;
        }
        case Kind::Opened: {
            char chest[kMaxChest], item[kMaxThing];
            const bool good = fields.Name(chest) && fields.Name(item);
            fields.Text(text);
            if (good && fields.Ok() && GoodChest(chest) && GoodItem(item) && setup.opened) setup.opened(chest, item, text);
            return true;
        }
        case Kind::Rules: case Kind::Claim: case Kind::Gone: case Kind::Mobs: case Kind::Hit: case Kind::Strike: case Kind::Drop: case Kind::Taken:
            return !setup.world || TakeWorld(kind, fields);
        case Kind::SaveFile: case Kind::SaveData: case Kind::SaveEnd: return m_Mode == kTheirs && TakeSave(kind, fields);
        case Kind::SaveKept:
            if (m_Uploading) { m_Uploading = false; setup.saves->Done(true); Say("the server has kept the save"); }
            return true;
        case Kind::SaveNotKept: {
            const bool again = fields.U8() != 0;
            fields.Text(text);
            if (!m_Uploading || !fields.Ok()) return true;
            m_Uploading = false;
            m_SaveAt = network::Milliseconds() + setup.saveAgainMs;
            setup.saves->Done(!again);
            Show(text);
            return true;
        }
        case Kind::Say:
            fields.Text(text);
            Show(text);
            return true;
        case Kind::Addon: {
            fields.Text(text);
            size_t n;
            const uint8_t* data = fields.Rest(n);
            if (fields.Ok() && setup.addon) setup.addon(text, data, n);
            return true;
        }
        default: return true;                              // from a newer server: not for us
    }
}

bool Client::TakeWorld(Kind kind, Reader& fields) {
    WorldEvents& to = *setup.world;
    char name[kMaxChest];
    if (kind == Kind::Rules) {
        const uint8_t rules = fields.U8();
        if (fields.Ok()) to.Rules(rules);
    } else if (kind == Kind::Claim) {
        const bool good = fields.Name(name), ours = fields.U8() != 0;
        if (good && fields.Ok() && GoodChest(name)) to.Claimed(name, ours);
    } else if (kind == Kind::Gone) {
        const bool good = fields.Name(name);
        const uint32_t who = fields.U32();
        if (good && fields.Ok() && GoodThing(name)) to.Gone(name, who);
    } else if (kind == Kind::Mobs) {
        const uint32_t whose = fields.U32();
        const uint8_t n = fields.U8();
        Mob all[kMaxMobs];
        for (uint8_t i = 0; i < n; ++i) if (n > kMaxMobs || !fields.One(all[i])) return true;
        if (fields.Ok()) to.Mobs(whose, all, n);
    } else if (kind == Kind::Hit) {
        const uint32_t who = fields.U32(), mob = fields.U32();
        const uint16_t lost = fields.U16();
        if (fields.Ok()) to.Hit(who, mob, lost);
    } else if (kind == Kind::Strike) {
        const uint32_t who = fields.U32();
        const uint16_t quarters = fields.U16();
        const bool down = fields.U8() != 0;
        if (fields.Ok()) to.Struck(who, quarters, down);
    } else if (kind == Kind::Drop) {
        const uint32_t number = fields.U32(), who = fields.U32(), theirs = fields.U32();
        Thing t{};
        if (fields.One(t) && number) to.Dropped(number, who, theirs, t);
    } else {
        const uint32_t number = fields.U32(), who = fields.U32();
        if (fields.Ok()) to.Taken(number, who);
    }
    return true;
}

bool Client::TakeSave(Kind kind, Reader& fields) {
    if (m_HaveSaves) return true;                          // back after a lost connection: what the game has is newer
    if (!m_Taking) { m_Taking = true; setup.saves->Clear(); }
    const auto bad = [this](const char* why) { Say(why); return false; };
    if (kind == Kind::SaveFile) {
        char name[kMaxText + 1];
        fields.Text(name);
        m_FileSize = fields.U32();
        if (!fields.Done() || !GoodSaveName(name) || m_FileSize > kMaxSaveFile || ++m_Files > kMaxSaveFiles) return bad("a broken save file");
        Copy(m_File, name);
        m_FileAt = 0;
        return setup.saves->Put(m_File, 0, nullptr, 0, m_FileSize) || bad("a save file can't be written");
    }
    if (kind == Kind::SaveData) {
        size_t n;
        const uint8_t* data = fields.Rest(n);
        if (!m_File[0] || n > m_FileSize - m_FileAt) return bad("a broken save file");
        if (!setup.saves->Put(m_File, m_FileAt, data, n, m_FileSize)) return bad("a save file can't be written");
        m_FileAt += n;
        return true;
    }
    if (fields.U32() != m_Files || m_FileAt != m_FileSize) return bad("the save hasn't come as a whole");
    m_HaveSaves = true;
    setup.saves->Ready();
    return true;
}

}  // namespace mp
