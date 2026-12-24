#pragma once
// What client and server say to each other. Both are built from this file. No library is needed: it also runs in the game.
//
// Over TCP. Every message is a frame: 2 bytes length of what follows, 1 byte kind, then its fields.
// Numbers are little-endian whatever machine it runs on (the Wii U is big-endian). A text is 1 byte length and UTF-8.
#include <bit>
#include <cstddef>
#include <cstdint>

namespace mp {

inline constexpr uint16_t kProtocol = 3;                   // raise it when a message changes
inline constexpr uint16_t kDefaultPort = 26190;
inline constexpr uint32_t kMagic = 0x57544F42;             // "BOTW"
inline constexpr size_t kMaxFrame = 16 * 1024;                  // kind and fields
inline constexpr size_t kMaxText = 255;
inline constexpr size_t kMaxName = 16;                     // of a player: letters, digits, _ and -
inline constexpr size_t kMaxPose = 512;                    // bytes
inline constexpr size_t kMaxThing = 40, kMaxChest = 64;    // with the 0 at the end
inline constexpr size_t kChunk = 8 * 1024;                 // of a file, in one message
inline constexpr size_t kMaxSaveFile = 4 << 20, kMaxSaveFiles = 64;

enum class Kind : uint8_t {
    // Getting in. "c" the client says, "s" the server.
    Hello = 1,       // c: u32 magic, u16 protocol, text project, text player. The first three fields never change place
    Welcome = 2,     // s: u32 the player's number, u8 1 = play with your own save, text the server's name, text greeting
    Refused = 3,     // s: text why; then it hangs up
    Ping = 4,        // c: u32 any number
    Pong = 5,        // s: the same number
    AskPassword = 6, // s: u8 1 = the player is known, 0 = this will be the password; 16 bytes salt, u32 rounds, 16 bytes nonce
    Login = 7,       // c: 16 bytes nonce, 32 bytes proof (sha256.hpp)
    Register = 8,    // c: 32 bytes, the stored key

    // The world. Only what others need to draw a player.
    Here = 10,       // c: a Place, and the rest is how the player stands: up to kMaxPose bytes the server knows nothing about
    Joined = 11,     // s: u32 number, text player
    Left = 12,       // s: u32 number
    There = 13,      // s: u32 number, a Place, the same bytes. None for players who are too far away to see them
    Look = 14,       // c: a Look, whenever it changes
    Looks = 15,      // s: u32 number, a Look

    // Shared.
    Opened = 16,     // c: text chest, text item: the player has opened it, and this was in it
                     // s: text chest, text item, text who: open it here, too. The item is for this player; "" is none

    // Saves the server keeps. After Welcome it sends all it has; the client sends what the game has written.
    SaveFile = 20,   // both: text name, u32 size
    SaveData = 21,   // both: bytes, until the size is reached
    SaveEnd = 22,    // both: u32 how many files. Only now they count
    SaveKept = 23,   // s: they are on the disk

    // Everything else.
    Say = 30,        // s: text for the screen
    Addon = 31,      // both: text channel, bytes. Between a plugin of the server and a mod
};

struct Place {
    char map[32];                                          // two players see each other if this is the same
    float x, y, z, turn;
    uint8_t motion;                                        // see Motion
};
enum Motion : uint8_t { kStand, kWalk, kRun, kInTheAir, kMotions };

struct Look {                                              // names of the game; "" is nothing
    char clothes[6][kMaxThing];                            // head, body, legs, three small ones
    uint8_t dye[6];
    char weapon[3][kMaxThing];                             // weapon, shield, bow
};

namespace names {
inline bool Begins(const char* s, const char* with) { for (; *with; ++s, ++with) if (*s != *with) return false; return true; }
inline bool Has(const char* s, const char* part) { for (; *s; ++s) if (Begins(s, part)) return true; return false; }
inline bool Plain(const char* s, size_t room) {            // letters, digits and _, and short enough
    size_t n = 0;
    for (; s[n]; ++n) if (n + 1 >= room || !((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= 'A' && s[n] <= 'Z') || (s[n] >= '0' && s[n] <= '9') || s[n] == '_')) return false;
    return true;
}
}  // namespace names

// What the game may be told to put on a player: nothing else can be worn there.
inline bool GoodClothes(int place, const char* s) {
    if (!s[0]) return true;
    if (!names::Plain(s, kMaxThing)) return false;
    if (place == 5) return names::Begins(s, "Item_Conductor");
    return names::Begins(s, "Armor_") && names::Has(s, place == 0 ? "_Head" : place == 1 ? "_Upper" : place == 2 ? "_Lower" : "_Extra_");
}
inline bool GoodWeapon(int place, const char* s) {
    if (!s[0]) return true;
    if (!names::Plain(s, kMaxThing)) return false;
    if (place) return names::Begins(s, place == 1 ? "Weapon_Shield_" : "Weapon_Bow_");
    return names::Begins(s, "Weapon_Sword_") || names::Begins(s, "Weapon_Lsword_") || names::Begins(s, "Weapon_Spear_");
}
// "MainField_TBox_Field_Stone_3063385243": the flag the game keeps for it.
inline bool GoodChest(const char* s) {
    if (!names::Plain(s, kMaxChest) || !names::Has(s, "_TBox_") || s[0] == '_') return false;
    size_t n = 0, digits = 0;
    for (; s[n]; ++n) digits = s[n] >= '0' && s[n] <= '9' ? digits + 1 : 0;
    return digits > 0 && digits < n && s[n - digits - 1] == '_';
}
inline bool GoodItem(const char* s) { return names::Plain(s, kMaxThing); }

class Writer {
public:
    explicit Writer(Kind kind) { U8(static_cast<uint8_t>(kind)); }
    Writer& U8(uint8_t v) { if (m_Size < kMaxFrame) m_Data[2 + m_Size++] = v; else m_Ok = false; return *this; }
    Writer& U16(uint16_t v) { return U8(static_cast<uint8_t>(v)).U8(static_cast<uint8_t>(v >> 8)); }
    Writer& U32(uint32_t v) { return U16(static_cast<uint16_t>(v)).U16(static_cast<uint16_t>(v >> 16)); }
    Writer& Text(const char* s) {                          // longer ones are cut
        size_t n = 0;
        while (n < kMaxText && s[n]) ++n;
        U8(static_cast<uint8_t>(n));
        for (size_t i = 0; i < n; ++i) U8(static_cast<uint8_t>(s[i]));
        return *this;
    }
    Writer& F32(float v) { return U32(std::bit_cast<uint32_t>(v)); }
    Writer& Bytes(const void* data, size_t n) { for (size_t i = 0; i < n; ++i) U8(static_cast<const uint8_t*>(data)[i]); return *this; }
    Writer& Where(const Place& p) { return Text(p.map).F32(p.x).F32(p.y).F32(p.z).F32(p.turn).U8(p.motion); }
    Writer& Wears(const Look& l) {
        for (int i = 0; i < 6; ++i) Text(l.clothes[i]).U8(l.dye[i]);
        for (const auto& w : l.weapon) Text(w);
        return *this;
    }
    bool Ok() const { return m_Ok; }
    const uint8_t* Frame() { m_Data[0] = static_cast<uint8_t>(m_Size); m_Data[1] = static_cast<uint8_t>(m_Size >> 8); return m_Data; }
    size_t Size() const { return m_Size + 2; }

private:
    uint8_t m_Data[kMaxFrame + 2];
    size_t m_Size = 0;
    bool m_Ok = true;
};

// Reads one message. Never past its end: from the first field that isn't there on, everything is 0 and Ok() is false.
class Reader {
public:
    Reader(const uint8_t* data, size_t size) : m_Data(data), m_Size(size) {}
    uint8_t U8() { if (m_At < m_Size) return m_Data[m_At++]; m_Ok = false; return 0; }
    uint16_t U16() { const uint16_t a = U8(); return static_cast<uint16_t>(a | U8() << 8); }
    uint32_t U32() { const uint32_t a = U16(); return a | static_cast<uint32_t>(U16()) << 16; }
    // Always ends with 0. Control characters become '?': the text is shown and logged.
    void Text(char (&out)[kMaxText + 1]) {
        const size_t n = U8();
        size_t i = 0;
        for (; i < n && m_Ok; ++i) { const uint8_t c = U8(); out[i] = static_cast<char>(c < 0x20 || c == 0x7f ? '?' : c); }
        out[m_Ok ? i : 0] = 0;
    }
    float F32() { return std::bit_cast<float>(U32()); }
    void Bytes(void* to, size_t n) { for (size_t i = 0; i < n; ++i) static_cast<uint8_t*>(to)[i] = U8(); }
    const uint8_t* Rest(size_t& n) { n = m_Ok ? m_Size - m_At : 0; const uint8_t* p = m_Data + m_At; m_At = m_Size; return p; }
    // False for numbers no place has: they would do harm in the game.
    bool Where(Place& p) {
        char map[kMaxText + 1];
        Text(map);
        size_t i = 0;
        for (; map[i] && i + 1 < sizeof(p.map); ++i) p.map[i] = map[i];
        p.map[i] = 0;
        p.x = F32(); p.y = F32(); p.z = F32(); p.turn = F32(); p.motion = U8();
        const auto fine = [](float v, float most) { return v > -most && v < most; };       // false for "not a number", too
        return m_Ok && p.motion < kMotions && fine(p.x, 20000) && fine(p.y, 20000) && fine(p.z, 20000) && fine(p.turn, 10);
    }
    // False if a name doesn't fit.
    template <size_t N> bool Name(char (&out)[N]) {
        char text[kMaxText + 1];
        Text(text);
        size_t i = 0;
        for (; text[i] && i + 1 < N; ++i) out[i] = text[i];
        const bool whole = !text[i];
        for (; i < N; ++i) out[i] = 0;
        return m_Ok && whole;
    }
    bool Wears(Look& l) {                                  // false if there is anything in it that can't be worn
        bool good = true;
        for (int i = 0; i < 6; ++i) { good = Name(l.clothes[i]) && GoodClothes(i, l.clothes[i]) && good; l.dye[i] = U8(); }
        for (int i = 0; i < 3; ++i) good = Name(l.weapon[i]) && GoodWeapon(i, l.weapon[i]) && good;
        return good && m_Ok;
    }
    bool Ok() const { return m_Ok; }
    bool Done() const { return m_Ok && m_At == m_Size; }   // all fields there, and nothing left over

private:
    const uint8_t* m_Data;
    size_t m_Size, m_At = 0;
    bool m_Ok = true;
};

// Puts frames together from bytes that arrive in any pieces.
class Inbox {
public:
    // Where the next bytes go, and how many fit. Never 0 after Next() has returned false without Broken().
    uint8_t* Room() { return m_Data + m_Have; }
    size_t RoomSize() const { return sizeof(m_Data) - m_Have; }
    void Added(size_t n) { m_Have += n; }
    // The next whole message; it is valid until the next call.
    bool Next(Kind& kind, const uint8_t*& fields, size_t& size) {
        Drop();
        if (m_Have < 2) return false;
        const size_t n = m_Data[0] | static_cast<size_t>(m_Data[1]) << 8;
        if (n == 0 || n > kMaxFrame) { m_Broken = true; return false; }
        if (m_Have < n + 2) return false;
        kind = static_cast<Kind>(m_Data[2]);
        fields = m_Data + 3;
        size = n - 1;
        m_Used = n + 2;
        return true;
    }
    bool Broken() const { return m_Broken; }               // not our protocol: hang up
    void Clear() { m_Have = m_Used = 0; m_Broken = false; }

private:
    void Drop() {
        for (size_t i = m_Used; i < m_Have; ++i) m_Data[i - m_Used] = m_Data[i];
        m_Have -= m_Used;
        m_Used = 0;
    }
    uint8_t m_Data[2 * (kMaxFrame + 2)];
    size_t m_Have = 0, m_Used = 0;
    bool m_Broken = false;
};

// Names that can be files and folders on any system.
inline bool GoodName(const char* s) {
    size_t n = 0;
    for (; s[n]; ++n) {
        const char c = s[n];
        if (n >= kMaxName || !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
    }
    return n > 0;
}
// "option.sav", "0/game_data.sav", "tracker/trackblock00.sav": small letters, digits, _, one folder at most, and a dot only inside a name.
inline bool GoodSaveName(const char* s) {
    size_t n = 0, folders = 0;
    char last = '/';
    for (; s[n]; last = s[n++]) {
        const char c = s[n];
        if (n >= 63) return false;
        if (c == '/') { if (last == '/' || last == '.' || ++folders > 1) return false; }
        else if (c == '.') { if (last == '/' || last == '.') return false; }
        else if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return n > 0 && last != '/' && last != '.';
}

}  // namespace mp
