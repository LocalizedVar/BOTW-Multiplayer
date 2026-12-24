#pragma once
// What client and server say to each other. Both are built from this file. No library is needed: it also runs in the game.
//
// Over TCP. Every message is a frame: 2 bytes length of what follows, 1 byte kind, then its fields.
// Numbers are little-endian whatever machine it runs on (the Wii U is big-endian). A text is 1 byte length and UTF-8.
#include <cstddef>
#include <cstdint>

namespace mp {

inline constexpr uint16_t kProtocol = 1;                   // raise it when a message changes
inline constexpr uint16_t kDefaultPort = 26190;
inline constexpr uint32_t kMagic = 0x57544F42;             // "BOTW"
inline constexpr size_t kMaxFrame = 1024;                  // kind and fields
inline constexpr size_t kMaxText = 255;

enum class Kind : uint8_t {
    Hello = 1,                                             // client: u32 magic, u16 protocol, text project, text player
    Welcome = 2,                                           // server: u32 the player's number, text greeting
    Refused = 3,                                           // server: text why; then it hangs up
    Ping = 4,                                              // client: u32 any number
    Pong = 5,                                              // server: the same number
};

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

}  // namespace mp
