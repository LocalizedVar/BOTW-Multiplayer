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
    SaveFiles Load(const std::string& player) const;
    bool Keep(const std::string& player, const SaveFiles& changed) const;                  // all of them or none
    static void Random(void* to, size_t size);

private:
    std::filesystem::path Of(const std::string& player) const;
    static void Repair(const std::filesystem::path& player);                               // after a change of folders that wasn't finished
    std::filesystem::path m_Folder;
};

}  // namespace mp
