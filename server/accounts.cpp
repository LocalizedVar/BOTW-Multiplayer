#include "accounts.hpp"
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include <unistd.h>
#endif
#include "../shared/protocol.hpp"

namespace mp {
namespace fs = std::filesystem;
namespace {

std::string Hex(const uint8_t* p, size_t n) {
    std::string s;
    for (size_t i = 0; i < n; ++i) { s += "0123456789abcdef"[p[i] >> 4]; s += "0123456789abcdef"[p[i] & 15]; }
    return s;
}
bool Unhex(const std::string& s, uint8_t* p, size_t n) {
    if (s.size() != 2 * n || s.find_first_not_of("0123456789abcdef") != std::string::npos) return false;
    for (size_t i = 0; i < n; ++i) p[i] = static_cast<uint8_t>(std::stoi(s.substr(2 * i, 2), nullptr, 16));
    return true;
}
bool Write(const fs::path& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    out.close();
    return !out.fail();
}

}  // namespace

void Accounts::Random(void* to, size_t size) {
#ifdef _WIN32
    if (BCryptGenRandom(nullptr, static_cast<PUCHAR>(to), static_cast<ULONG>(size), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) abort();
#else
    if (getentropy(to, size) != 0) abort();                // at most 256 bytes, far more than a login needs
#endif
}

// Small letters, so that "Zelda" and "zelda" are one player. The mark keeps "con" and "nul", which Windows won't have, usable.
fs::path Accounts::Of(const std::string& player) const {
    std::string s = player;
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return m_Folder / (s + "+");
}

bool Accounts::Find(const std::string& player, Account& out) const {
    std::ifstream in(Of(player) / "account.txt");
    std::string salt, stored;
    return in >> salt >> out.rounds >> stored && out.rounds > 0 && out.rounds <= 1000000 && Unhex(salt, out.salt, kSalt) && Unhex(stored, out.stored.b, 32);
}

bool Accounts::Add(const std::string& player, const Account& a) const {
    const fs::path at = Of(player);
    std::error_code e;
    fs::create_directories(at, e);
    if (fs::exists(at / "account.txt", e)) return false;   // a damaged one, too: it is the owner's to look at
    return Write(at / "account.txt", Hex(a.salt, kSalt) + " " + std::to_string(a.rounds) + " " + Hex(a.stored.b, 32) + "\n");
}

SaveFiles Accounts::Load(const std::string& player) const {
    SaveFiles all;
    const fs::path at = Of(player) / "save";
    std::error_code e;
    for (fs::recursive_directory_iterator i(at, e), end; !e && i != end; i.increment(e)) {
        const std::string name = i->path().lexically_relative(at).generic_string();
        if (!i->is_regular_file(e) || !GoodSaveName(name.c_str()) || name.ends_with(".new") || i->file_size(e) > kMaxSaveFile || all.size() >= kMaxSaveFiles) continue;
        std::ifstream in(i->path(), std::ios::binary);
        std::ostringstream s;
        s << in.rdbuf();
        all[name] = s.str();
    }
    return all;
}

bool Accounts::Keep(const std::string& player, const SaveFiles& changed) const {
    const fs::path at = Of(player) / "save";
    std::error_code e;
    std::vector<std::pair<fs::path, fs::path>> made;       // first all of them beside the old ones, then the quick part
    bool ok = true;
    for (const auto& [name, content] : changed) {
        const fs::path to = at / name, beside = to.string() + ".new";
        fs::create_directories(to.parent_path(), e);
        ok = ok && Write(beside, content);
        made.emplace_back(beside, to);
    }
    for (const auto& [beside, to] : made) {
        if (ok) { fs::rename(beside, to, e); ok = !e; }
        else fs::remove(beside, e);
    }
    return ok;
}

}  // namespace mp
