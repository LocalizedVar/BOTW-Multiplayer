#pragma once
// SHA-256, HMAC and PBKDF2 as published (FIPS 180-4, RFC 2104, RFC 8018). For the login; no library needed.
#include <cstddef>
#include <cstdint>

namespace mp {

struct Digest { uint8_t b[32]; };
// Always takes as long, so that the time tells nothing about where they differ.
inline bool Same(const Digest& x, const Digest& y) {
    uint8_t d = 0;
    for (int i = 0; i < 32; ++i) d |= x.b[i] ^ y.b[i];
    return d == 0;
}

class Sha256 {
public:
    Sha256& Add(const void* data, size_t size) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        m_Total += size;
        while (size--) { m_Block[m_Have++] = *p++; if (m_Have == 64) { Round(); m_Have = 0; } }
        return *this;
    }
    Digest End() {
        const uint64_t bits = m_Total * 8;
        uint8_t b = 0x80;
        Add(&b, 1);
        b = 0;
        while (m_Have != 56) Add(&b, 1);
        for (int i = 7; i >= 0; --i) { b = static_cast<uint8_t>(bits >> (8 * i)); Add(&b, 1); }
        Digest d;
        for (int i = 0; i < 32; ++i) d.b[i] = static_cast<uint8_t>(m_H[i / 4] >> (24 - 8 * (i % 4)));
        return d;
    }

private:
    static uint32_t R(uint32_t v, int n) { return v >> n | v << (32 - n); }
    void Round() {
        static constexpr uint32_t k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
            0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
            0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
            0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
            0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
            0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        uint32_t w[64], v[8];
        for (int i = 0; i < 16; ++i)
            w[i] = static_cast<uint32_t>(m_Block[4 * i]) << 24 | m_Block[4 * i + 1] << 16 | m_Block[4 * i + 2] << 8 | m_Block[4 * i + 3];
        for (int i = 16; i < 64; ++i)
            w[i] = w[i - 16] + (R(w[i - 15], 7) ^ R(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (R(w[i - 2], 17) ^ R(w[i - 2], 19) ^ w[i - 2] >> 10);
        for (int i = 0; i < 8; ++i) v[i] = m_H[i];
        for (int i = 0; i < 64; ++i) {
            const uint32_t a = v[7] + (R(v[4], 6) ^ R(v[4], 11) ^ R(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
            const uint32_t b = (R(v[0], 2) ^ R(v[0], 13) ^ R(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + a; v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = a + b;
        }
        for (int i = 0; i < 8; ++i) m_H[i] += v[i];
    }
    uint32_t m_H[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t m_Block[64];
    size_t m_Have = 0;
    uint64_t m_Total = 0;
};

inline Digest Hash(const void* data, size_t size) { return Sha256().Add(data, size).End(); }

class Hmac {                                               // the key is worked in once, then it can be used many times
public:
    Hmac(const void* key, size_t size) {
        uint8_t k[64] = {}, in[64], out[64];
        if (size > 64) { const Digest d = Hash(key, size); for (int i = 0; i < 32; ++i) k[i] = d.b[i]; }
        else for (size_t i = 0; i < size; ++i) k[i] = static_cast<const uint8_t*>(key)[i];
        for (int i = 0; i < 64; ++i) { in[i] = k[i] ^ 0x36; out[i] = k[i] ^ 0x5c; }
        m_In.Add(in, 64);
        m_Out.Add(out, 64);
    }
    Digest Of(const void* a, size_t n, const void* b = nullptr, size_t m = 0) const {
        const Digest d = Sha256(m_In).Add(a, n).Add(b, m).End();
        return Sha256(m_Out).Add(d.b, 32).End();
    }

private:
    Sha256 m_In, m_Out;
};

inline Digest Pbkdf2(const char* password, const uint8_t* salt, size_t saltSize, uint32_t rounds) {
    size_t n = 0;
    while (password[n]) ++n;
    const Hmac h(password, n);
    const uint8_t one[4] = {0, 0, 0, 1};
    Digest u = h.Of(salt, saltSize, one, 4), t = u;
    for (uint32_t i = 1; i < rounds; ++i) {
        u = h.Of(u.b, 32);
        for (int k = 0; k < 32; ++k) t.b[k] ^= u.b[k];
    }
    return t;
}

// ---- the login ------------------------------------------------------------
// Like SCRAM (RFC 5802). The password never leaves the player's machine. The server keeps the salt and `Stored`, which are not enough to log in.
// Each login proves itself with fresh numbers from both sides, so a recorded one can't be used again.
//
// But the connection isn't encrypted. Whoever hears a login can try passwords against it at home, as fast as they like. And whoever also has `Stored`,
// from the server's disk or because they heard the player register, gets the key out of it and can log in as them. Only a VPN helps against that.

inline constexpr size_t kSalt = 16, kNonce = 16;
inline constexpr uint32_t kRounds = 20000;

inline Digest KeyOf(const char* password, const uint8_t (&salt)[kSalt], uint32_t rounds) {
    const Digest salted = Pbkdf2(password, salt, kSalt, rounds);
    return Hmac(salted.b, 32).Of("Client Key", 10);
}
inline Digest StoredOf(const Digest& key) { return Hash(key.b, 32); }
inline Digest SignatureOf(const Digest& stored, const char* player, const uint8_t (&server)[kNonce], const uint8_t (&client)[kNonce]) {
    size_t n = 0;
    while (player[n]) ++n;
    uint8_t both[2 * kNonce];
    for (size_t i = 0; i < kNonce; ++i) { both[i] = server[i]; both[kNonce + i] = client[i]; }
    return Hmac(stored.b, 32).Of(both, sizeof(both), player, n);
}
inline Digest Mix(const Digest& a, const Digest& b) { Digest d; for (int i = 0; i < 32; ++i) d.b[i] = a.b[i] ^ b.b[i]; return d; }
inline Digest ProofOf(const Digest& key, const char* player, const uint8_t (&server)[kNonce], const uint8_t (&client)[kNonce]) {
    return Mix(key, SignatureOf(StoredOf(key), player, server, client));
}
inline bool Proves(const Digest& proof, const Digest& stored, const char* player, const uint8_t (&server)[kNonce], const uint8_t (&client)[kNonce]) {
    return Same(StoredOf(Mix(proof, SignatureOf(stored, player, server, client))), stored);
}

}  // namespace mp
