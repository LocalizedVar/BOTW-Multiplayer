#pragma once
// Small helpers for texts, for the mod, the client and the server.
#include <cstddef>
#include <cstdint>

namespace mp {

template <size_t N> void Copy(char (&to)[N], const char* from) {           // cut if it is too long. The rest becomes 0, so that no old letters are sent
    size_t i = 0;
    for (; from[i] && i + 1 < N; ++i) to[i] = from[i];
    for (; i < N; ++i) to[i] = 0;
}

// The number a thing has on the map: it ends the name, as in "MainField_TBox_Field_Stone_3063385243". 0 if there is none.
inline uint32_t NumberAtEnd(const char* name) {
    uint64_t number = 0;
    for (; *name; ++name) {
        const bool digit = *name >= '0' && *name <= '9';
        number = digit && number <= UINT32_MAX ? number * 10 + static_cast<uint64_t>(*name - '0') : digit ? number : 0;
    }
    return number <= UINT32_MAX ? static_cast<uint32_t>(number) : 0;
}

// "192.168.0.10": four numbers up to 255 with dots.
inline bool ReadAddress(const char* s, uint8_t (&out)[4]) {
    for (int i = 0; i < 4; ++i, ++s) {
        unsigned v = 0, digits = 0;
        for (; *s >= '0' && *s <= '9' && digits < 4; ++s, ++digits) v = v * 10 + static_cast<unsigned>(*s - '0');
        if (!digits || v > 255 || *s != (i < 3 ? '.' : '\0')) return false;
        out[i] = static_cast<uint8_t>(v);
    }
    return true;
}

// Lines such as "port=26190": f(const char* key, const char* value) for each. Spaces in the key don't count, nor those around the value.
inline bool Blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }

template <class F> void EachSetting(const char* text, size_t size, F f) {
    constexpr unsigned kRoom = 64;
    const bool mark = size >= 3 && text[0] == '\xEF' && text[1] == '\xBB' && text[2] == '\xBF';           // what Windows' editor puts before UTF-8
    for (size_t i = mark ? 3 : 0; i < size; ++i) {
        char key[kRoom] = {}, value[kRoom] = {};
        unsigned k = 0, v = 0;
        for (; i < size && text[i] != '=' && text[i] != '\n'; ++i) if (text[i] > ' ' && k + 1 < kRoom) key[k++] = text[i];
        if (i == size || text[i] != '=') continue;
        for (++i; i < size && text[i] != '\n'; ++i) if ((v || !Blank(text[i])) && v + 1 < kRoom) value[v++] = text[i];
        while (v && Blank(value[v - 1])) value[--v] = 0;
        f(static_cast<const char*>(key), static_cast<const char*>(value));
    }
}

}  // namespace mp
