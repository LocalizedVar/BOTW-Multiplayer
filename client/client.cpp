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
void Client::At(const Place& place) { Lock l(m_Busy); m_Place = place; m_Placed = true; }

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
    m.Text(channel).Bytes(data, size);
    Lock l(m_Busy);
    if (m_AddonSize + m.Size() > sizeof(m_AddonData)) return false;
    const uint8_t* f = m.Frame();
    for (size_t i = 0; i < m.Size(); ++i) m_AddonData[m_AddonSize++] = f[i];
    return true;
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
        static_assert(sizeof(Place) < 64);
        Place p{};
        bool any;
        { Lock l(m_Busy); p = m_Place; any = m_Placed; m_Placed = false; }
        if (any) {
            m_PlaceAt = now;
            Writer here(Kind::Here);
            here.Where(p);
            if (!Send(here)) return false;
        }
    }
    size_t addons;
    { Lock l(m_Busy); addons = m_AddonSize; }
    if (addons) {                                          // only this thread takes away, others only add at the end
        if (!network::Send(m_Connection, m_AddonData, addons)) return false;
        Lock l(m_Busy);
        for (size_t i = addons; i < m_AddonSize; ++i) m_AddonData[i - addons] = m_AddonData[i];
        m_AddonSize -= addons;
    }
    return m_Mode != kTheirs || !m_HaveSaves || m_Uploading || !setup.saves->Changed() || SendSaves();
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
            if (Other* o = Find(number); o && !(o->placed && Equal(o->place, p))) { o->place = p; o->placed = true; ++o->news; }
            return true;
        }
        case Kind::SaveFile: case Kind::SaveData: case Kind::SaveEnd: return m_Mode == kTheirs && TakeSave(kind, fields);
        case Kind::SaveKept:
            if (m_Uploading) { m_Uploading = false; setup.saves->Done(true); Say("the server has kept the save"); }
            return true;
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
