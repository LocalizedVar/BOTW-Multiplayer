#pragma once
// What client and server say to each other. Both are built from this file. No library is needed: it also runs in the game.
//
// Over TCP. Every message is a frame: 2 bytes length of what follows, 1 byte kind, then its fields.
// Numbers are little-endian whatever machine it runs on (the Wii U is big-endian). A text is 1 byte length and UTF-8.
#include <bit>
#include <cstddef>
#include <cstdint>
#include "text.hpp"

namespace mp {

inline constexpr uint16_t kProtocol = 8;                   // raise it when a message changes
inline constexpr uint16_t kDefaultPort = 26190;
inline constexpr uint32_t kMagic = 0x57544F42;             // "BOTW"
inline constexpr size_t kMaxFrame = 16 * 1024;                  // kind and fields
inline constexpr size_t kMaxText = 255;
inline constexpr size_t kMaxName = 16;                     // of a player: letters, digits, _ and -
inline constexpr size_t kMaxPose = 512;                    // bytes
inline constexpr size_t kMaxThing = 40, kMaxChest = 64;    // with the 0 at the end
inline constexpr size_t kMaxChests = 2048;                 // the game has about 1600
inline constexpr size_t kMaxLoose = 300;                   // things that lie around, on the whole server
inline constexpr size_t kMaxMobs = 24;                     // in one message
inline constexpr uint16_t kMostHealth = 400;               // quarters of a heart. The game has 30 hearts, and yellow ones on top
inline constexpr size_t kChunk = 8 * 1024;                 // of a file, in one message
inline constexpr size_t kMaxSaveFile = 4 << 20, kMaxSaveFiles = 64;

enum class Kind : uint8_t {
    // Getting in. "c" the client says, "s" the server.
    Hello = 1,       // c: u32 magic, u16 protocol, text project, text player. The first three fields never change place
    Welcome = 2,     // s: u32 the player's number, u8 1 = play with your own save, text the server's name, text greeting
    Refused = 3,     // s: text why, u8 see enum Again; then it hangs up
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

    Rules = 17,      // s: u16, see enum Rule (they may change: RulesNow); u32 which world; u16 by how many percent each
                     // further player near an enemy makes it tougher. After Welcome
                     // Another world means that the numbers of Drop begin anew
    Claim = 18,      // c: text chest: the player is about to open it
                     // s: text chest, u8 1 = go on, 0 = someone else was first, what is in it is theirs
    Gone = 19,       // c: text thing (GoodThing): the player has taken, broken or killed it
                     // s: text thing, u32 who; 0: before you came

    // Saves the server keeps. After Welcome it sends all it has; the client sends what the game has written.
    SaveFile = 20,   // both: text name, u32 size
    SaveData = 21,   // both: bytes, until the size is reached
    SaveEnd = 22,    // both: u32 how many files. Only now they count
    SaveKept = 23,   // s: they are on the disk
    SaveNotKept = 29,// s: u8 1 = try again later, 0 = the server doesn't want this one; text why

    // Enemies. One player's game moves each of them; the server says whose: the last one to hit it, else who took it first.
    Mobs = 24,       // c: u8 how many, then that many Mob; s: u32 whose, the same
    Hit = 25,        // c: u32 the enemy's number, u16 life it lost. s: u32 who, the same
    // Between players.
    Strike = 26,     // c: u32 whom, u16 quarter hearts, u8 1 = it knocks them down. s: u32 who, the same. Only with kPvP
    Drop = 27,       // c: u32 any number, a Thing: it lies there for everyone
                     // s: u32 its number, u32 who, u32 their number, a Thing
    Taken = 28,      // c: u32 its number. s: u32 its number, u32 who; 0: nobody, but it isn't there any more

    // Together.
    Tag = 32,        // s: u32 number, u8 see enum Tag, u8 team or 0: what this player may know of that one. After Joined, and when it changes
    RulesNow = 33,   // s: u16, see enum Rule
    Time = 34,       // c: f32 hour: the player has waited until then, at a fire or in bed
                     // s: f32 hour, u8 1 = it has passed, so that a day ends at midnight; 0 = only set the clock right
    Weather = 35,    // c: u8 climate the player is in or kNoClimate, u8 weather there
                     // s: u8 climate, u8 weather to have there; kNatural: what the game wants, and tell it. kNoClimate: everywhere
    Warp = 36,       // c: u32 to whom. s: a Place: go there
    Health = 37,     // c: u16 quarters of a heart, u16 at most: the player's, whenever they change. s: u32 number, the same: with the name only
    Down = 38,       // c: u8 1 = the player has lost the last heart and lies there until someone helps, 0 = not any more. s: u32 number, the same
    HelpUp = 39,     // c: u32 whom. s: u32 who has helped this player up
    Beaten = 40,     // c: u32 which player it was or 0: the player's hearts are gone, and nobody can help
    Found = 41,      // c: u8 which shrine or tower, see GoodFind(). s: the same, text by whom: "" if that was before this player came

    Moon = 42,       // c: in the player's game there will be a blood moon tonight. s: u8 1 = there is one for all tonight, 0 = it is over: midnight

    // From plugins of the server, for the screen and the bag.
    Board = 43,      // s: text title, u8 how many lines up to kMaxBoard, for each two texts, left and right. No title and no lines:
                     // away with it
    Countdown = 44,  // s: text, u16 seconds; 0: away with it
    Give = 45,       // s: text the item, as in a chest

    // Everything else.
    Say = 30,        // s: text for the screen
    Addon = 31,      // both: text channel, bytes. Between a plugin of the server and a mod
};

struct Place {
    char map[32];                                          // two players see each other if this is the same. "": not known
    float x, y, z, turn;
    uint8_t motion;                                        // see Motion
};
enum Motion : uint8_t { kStand, kWalk, kRun, kInTheAir, kMotions };

struct Look {                                              // names of the game; "" is nothing
    char clothes[6][kMaxThing];                            // head, body, legs, three small ones
    uint8_t dye[6];
    char weapon[3][kMaxThing];                             // weapon, shield, bow
};

enum Again : uint8_t { kForGood, kOtherPassword, kLater };                   // after Refused, what trying again needs: nothing helps; another password; a while

enum Rule : uint16_t { kPvP = 1, kPvPSlowTime = 2, kSharedWorld = 4, kSharedTime = 8, kSharedWeather = 16,
                       kHelpUp = 32, kSharedMoon = 64, kSharedDiscoveries = 128 };
                                                                // kPvPSlowTime: flurry rush and slow time while aiming stay as they are

// The name is shown; where they are; one may go there; a friend: of the same team, or both of none.
enum Tag : uint8_t { kTagName = 1, kTagFind = 2, kTagWarp = 4, kTagFriend = 8 };
inline constexpr uint8_t kNoClimate = 255, kNatural = 255, kMostClimates = 32, kWeathers = 9;             // the numbers are the game's

// Shrines are 0 to 119, towers kFirstTower + 1 to 15: the numbers in the game's names. One tower belongs to the story, everyone needs their own.
inline constexpr uint8_t kFirstTower = 120, kFinds = kFirstTower + 16, kStoryTower = 7;
inline constexpr bool GoodFind(uint8_t what) { return what < kFinds && what != kFirstTower && what != kFirstTower + kStoryTower; }

inline constexpr unsigned kMaxBoard = 10;                    // lines
struct BoardLine { char left[kMaxText + 1], right[kMaxText + 1]; };

struct Mob {                                               // an enemy that belongs to the map
    uint32_t number;                                       // on the map
    float x, y, z, turn;
    uint16_t life;
    uint8_t mine;                                          // 1: the player has just hit it or come nearer, and wants to have it
    uint8_t hurt;                                          // 1: somebody has hit it. See TougherEnemies in server.cfg
    char does[kMaxThing];                                  // the animation it plays
};
struct Thing {                                             // that lies around and is not from the map
    Place at;
    char name[kMaxThing];
    uint32_t life;                                         // how much a weapon still holds; 0 if it has none
    uint32_t power, powerBy;                               // what is special about a weapon, as the game has it: which, and how much
};

namespace names {
inline bool Begins(const char* s, const char* with) { for (; *with; ++s, ++with) if (*s != *with) return false; return true; }
inline bool Has(const char* s, const char* part) { for (; *s; ++s) if (Begins(s, part)) return true; return false; }
inline bool Plain(const char* s, size_t room) {            // letters, digits and _, and short enough
    size_t n = 0;
    for (; s[n]; ++n)
        if (n + 1 >= room || !((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= 'A' && s[n] <= 'Z') || (s[n] >= '0' && s[n] <= '9') || s[n] == '_')) return false;
    return true;
}
inline size_t NumberLength(const char* s) {                // how many digits "..._123" ends with; 0 without the _
    size_t n = 0, digits = 0;
    for (; s[n]; ++n) digits = s[n] >= '0' && s[n] <= '9' ? digits + 1 : 0;
    return digits < n && s[n - digits - 1] == '_' ? digits : 0;
}
inline bool Arrow(const char* s) {                         // one that lies around, or a bundle. Not the ancient ones: none are on the map
    static constexpr const char* kKinds[] = {"Obj_Arrow", "Obj_BombArrow", "Obj_FireArrow", "Obj_IceArrow", "Obj_ElectricArrow"};
    for (const char* kind : kKinds) if (Begins(s, kind)) return true;
    return false;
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
    return names::Plain(s, kMaxChest) && names::Has(s, "_TBox_") && s[0] != '_' && names::NumberLength(s);
}
// "MainField_Weapon_Lsword_032_3793099266", also a flag of the game. Only what everyone may lose without a quest or a fight going wrong.
inline bool GoodThing(const char* s) {
    if (!names::Plain(s, kMaxChest) || s[0] == '_') return false;
    if (const size_t digits = names::NumberLength(s); !digits || digits > 10) return false;
    while (*s && *s != '_') ++s;
    if (!*s++) return false;
    if (names::Begins(s, "Weapon_Sword_070")) return false;                // the Master Sword is pulled, not found
    if (names::Begins(s, "Enemy_"))
        return !names::Begins(s, "Enemy_SiteBoss") && !names::Begins(s, "Enemy_Ganon") && !names::Begins(s, "Enemy_Assassin_Boss") &&
               !names::Begins(s, "Enemy_Priest");
    static constexpr const char* kKinds[] = {"Item_", "Weapon_", "Barrel", "Kibako", "Pot_", "BoxWater",
        "Obj_BarrelOld", "Obj_BreakBox", "Obj_Mineral", "PutRupee", "Animal_Insect_"};
    for (const char* kind : kKinds) if (names::Begins(s, kind)) return true;
    return names::Arrow(s);
}
// What the game may be told to put on the ground.
inline bool GoodLoose(const char* s) {
    if (!names::Plain(s, kMaxThing) || names::Has(s, "_Sheath") || names::Begins(s, "Weapon_Quiver") || names::Has(s, "sheath")) return false;
    static constexpr const char* kKinds[] = {"Item_Fruit_",    "Item_Mushroom",    "Item_Plant",        "Item_Material",  "Item_Meat",     "Item_Fish",
                                             "Item_FishGet",   "Item_Insect",      "Item_Enemy_",       "Item_Ore_",      "Item_Roast",    "Item_Boiled",
                                             "Item_Chilled",   "Animal_Insect_",   "Weapon_Sword_",     "Weapon_Lsword_", "Weapon_Spear_", "Weapon_Bow_",
                                             "Weapon_Shield_", "PutRupee",         "Obj_AncientArrow", "Obj_FireWoodBundle"};
    for (const char* kind : kKinds) if (names::Begins(s, kind)) return true;
    return names::Arrow(s);
}
// What a weapon that lies around may have at most: what the game itself gives, with its best bonus.
inline void Tame(Thing& t) {
    constexpr uint32_t kMostLife = 120000, kAttackOrGuard = 0x101, kMostOfThese = 60, kMostBy = 40000;     // life and bonuses in hundredths, thousandths
    if (t.life > kMostLife) t.life = kMostLife;
    const uint32_t most = t.power & kAttackOrGuard ? kMostOfThese : kMostBy;
    if (t.powerBy > most) t.powerBy = most;
}
inline bool GoodItem(const char* s) { return names::Plain(s, kMaxThing); }

class Writer {
public:
    explicit Writer(Kind kind) { U8(static_cast<uint8_t>(kind)); }
    Writer& U8(uint8_t v) { if (m_Size < kMaxFrame) m_Data[2 + m_Size++] = v; else m_Ok = false; return *this; }
    Writer& U16(uint16_t v) { return U8(static_cast<uint8_t>(v)).U8(static_cast<uint8_t>(v >> 8)); }
    Writer& U32(uint32_t v) { return U16(static_cast<uint16_t>(v)).U16(static_cast<uint16_t>(v >> 16)); }
    Writer& Text(const char* s) {                          // longer ones are cut, not within a letter
        size_t n = 0;
        while (n < kMaxText && s[n]) ++n;
        if (s[n]) while (n && (s[n] & 0xC0) == 0x80) --n;
        U8(static_cast<uint8_t>(n));
        for (size_t i = 0; i < n; ++i) U8(static_cast<uint8_t>(s[i]));
        return *this;
    }
    Writer& F32(float v) { return U32(std::bit_cast<uint32_t>(v)); }
    Writer& Bytes(const void* data, size_t n) { for (size_t i = 0; i < n; ++i) U8(static_cast<const uint8_t*>(data)[i]); return *this; }
    Writer& Where(const Place& p) { return Text(p.map).F32(p.x).F32(p.y).F32(p.z).F32(p.turn).U8(p.motion); }
    Writer& One(const Mob& m) { return U32(m.number).F32(m.x).F32(m.y).F32(m.z).F32(m.turn).U16(m.life).U8(m.mine).U8(m.hurt).Text(m.does); }
    Writer& One(const Thing& t) { return Where(t.at).Text(t.name).U32(t.life).U32(t.power).U32(t.powerBy); }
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
    static bool Fine(const Place& p) { return p.motion < kMotions && Fine(p.x, p.y, p.z, p.turn); }            // false for numbers no place has
    // False for those: they would do harm in the game.
    bool Where(Place& p) {
        char map[kMaxText + 1];
        Text(map);
        size_t i = 0;
        for (; map[i] && i + 1 < sizeof(p.map); ++i) p.map[i] = map[i];
        p.map[i] = 0;
        p.x = F32(); p.y = F32(); p.z = F32(); p.turn = F32(); p.motion = U8();
        return m_Ok && Fine(p);
    }
    bool One(Mob& m) {
        m.number = U32(); m.x = F32(); m.y = F32(); m.z = F32(); m.turn = F32(); m.life = U16(); m.mine = U8(); m.hurt = U8();
        return Name(m.does) && names::Plain(m.does, kMaxThing) && m.number && Fine(m.x, m.y, m.z, m.turn);
    }
    bool One(Thing& t) {
        const bool there = Where(t.at) && Name(t.name);
        t.life = U32(); t.power = U32(); t.powerBy = U32();
        return there && m_Ok && GoodLoose(t.name);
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
    static bool Fine(float x, float y, float z, float turn) {
        const auto fine = [](float v, float most) { return v > -most && v < most; };       // false for "not a number", too
        return fine(x, 20000) && fine(y, 20000) && fine(z, 20000) && fine(turn, 10);
    }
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
