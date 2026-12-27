#include "accounts.hpp"
#include <cstdlib>
#include <fstream>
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
    // Under its name only when it is whole: else a full disk would block the name for good.
    if (Write(at / "account.new", Hex(a.salt, kSalt) + " " + std::to_string(a.rounds) + " " + Hex(a.stored.b, 32) + "\n")) {
        fs::rename(at / "account.new", at / "account.txt", e);
        if (!e) return true;
    }
    fs::remove(at / "account.new", e);
    return false;
}

bool Accounts::Load(const std::string& player, SaveFiles& all) const {
    all.clear();
    if (!Repair(Of(player))) return false;
    const fs::path at = Of(player) / "save";
    std::error_code e;
    const bool any = fs::exists(at, e);
    if (e || !any) return !e;                              // none: a new player
    for (fs::recursive_directory_iterator i(at, e), end; !e && i != end; i.increment(e)) {
        const std::string name = i->path().lexically_relative(at).generic_string();
        if (!i->is_regular_file(e) || !GoodSaveName(name.c_str())) { if (e) return false; continue; }
        const uintmax_t size = i->file_size(e);
        if (e || size > kMaxSaveFile || all.size() >= kMaxSaveFiles) return false;
        std::string& content = all[name];
        content.resize(static_cast<size_t>(size));
        std::ifstream in(i->path(), std::ios::binary);
        if (!in.is_open() || !in.read(content.data(), static_cast<std::streamsize>(size))) return false;
    }
    return !e;
}

bool Accounts::Repair(const fs::path& at) {
    std::error_code e;
    if (!fs::exists(at / "save", e)) {
        if (e) return false;
        const bool old = fs::exists(at / "save.old", e);
        if (e) return false;
        if (old) fs::rename(at / "save.old", at / "save", e);
        if (e) return false;                               // it is the only one: leave it where it is
    }
    fs::remove_all(at / "save.old", e);
    fs::remove_all(at / "save.new", e);
    return true;
}

Accounts::Kept Accounts::Keep(const std::string& player, const SaveFiles& changed) const {
    const fs::path at = Of(player), now = at / "save", fresh = at / "save.new", old = at / "save.old";
    if (!Repair(at)) return Kept::Failed;
    std::error_code e;
    fs::create_directories(fresh, e);
    size_t files = changed.size();
    uintmax_t bytes = 0;
    for (const auto& [name, content] : changed) bytes += content.size();
    const bool any = fs::exists(now, e);
    if (e) return Kept::Failed;
    if (any) for (fs::recursive_directory_iterator i(now, e), end; !e && i != end; i.increment(e)) {
        std::error_code f;
        const std::string name = i->path().lexically_relative(now).generic_string();
        if (!i->is_regular_file(f) || !GoodSaveName(name.c_str()) || changed.contains(name)) continue;
        bytes += i->file_size(f);
        if (f) return Kept::Failed;
        fs::create_directories((fresh / name).parent_path(), f);
        fs::create_hard_link(i->path(), fresh / name, f);  // no copy: a file is never written to again
        if (f) { f.clear(); fs::copy_file(i->path(), fresh / name, f); }
        if (f) return Kept::Failed;
        ++files;
    }
    if (e) return Kept::Failed;                            // else what wasn't seen would be lost
    if (files > kMaxSaveFiles || bytes > kMostKept) return Kept::NoRoom;
    for (const auto& [name, content] : changed) {
        fs::create_directories((fresh / name).parent_path(), e);
        if (!Write(fresh / name, content)) return Kept::Failed;
    }
    if (any) { fs::rename(now, old, e); if (e) return Kept::Failed; }
    fs::rename(fresh, now, e);
    const bool ok = !e;
    Repair(at);
    return ok ? Kept::Yes : Kept::Failed;
}

}  // namespace mp
