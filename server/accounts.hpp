#pragma once
// What the server keeps of a player when AllowClientSaves is false: players/<name>/account.txt and players/<name>/save/.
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
    std::filesystem::path m_Folder;
};

}  // namespace mp
