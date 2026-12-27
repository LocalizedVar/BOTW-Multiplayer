#pragma once
// What the server keeps of a player when AllowClientSaves is false: players/<name>/account.txt and players/<name>/save/.
//
// A new save is put together in save.new, with the files that haven't changed, and then the folders change places: save to save.old, save.new to
// save. Wherever the server is stopped on the way, there is always one whole save: see Repair().
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include "../shared/sha256.hpp"

namespace mp {

struct Account { uint8_t salt[kSalt]; uint32_t rounds; Digest stored; };
using SaveFiles = std::map<std::string, std::string>;      // name, content

class Accounts {
public:
    explicit Accounts(std::filesystem::path folder) : m_Folder(std::move(folder)) {}
    bool Find(const std::string& player, Account& out) const;
    bool Add(const std::string& player, const Account& account) const;                     // false: it exists, or can't be written
    // False: there is a save, but it can't be read as a whole. Whoever got only a part of it would write over the rest.
    bool Load(const std::string& player, SaveFiles& out) const;
    // All of them or none. NoRoom: with these it would be more than one player may have.
    enum class Kept : uint8_t { Yes, NoRoom, Failed };
    Kept Keep(const std::string& player, const SaveFiles& changed) const;
    static constexpr size_t kMostKept = 32 * 1024 * 1024;  // of one player. All the saves the game has room for are about 10 MB
    static void Random(void* to, size_t size);

private:
    std::filesystem::path Of(const std::string& player) const;
    static bool Repair(const std::filesystem::path& player);               // after a change of folders that wasn't finished. False: it still isn't
    std::filesystem::path m_Folder;
};

}  // namespace mp
