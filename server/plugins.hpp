#pragma once
// Loads the DLLs (on Linux the .so files) of the folder "plugins" and passes on what happens. See ServerSDK/plugin.h.
#include <filesystem>
#include <memory>
#include <vector>
#include "server.hpp"

namespace mp {

class Plugins : public Events {                            // at most one at a time: plugin.h has no place for "which server"
public:
    Plugins(Server& server, std::filesystem::path folder, std::function<void(const std::string&)> say);
    ~Plugins() override;
    size_t Load();                                         // how many are in use
    void Tick(uint32_t milliseconds);

    bool Joining(const std::string& player, const std::string& address, std::string& why) override;
    void Joined(uint32_t player) override;
    void Left(uint32_t player) override;
    bool Moved(uint32_t player, const Place& place) override;
    void Message(uint32_t player, const char* channel, const uint8_t* data, size_t size) override;
    bool Opened(uint32_t player, const char* chest, const char* item) override;
    bool Waiting(uint32_t player, float hour) override;
    bool Warping(uint32_t player, uint32_t to) override;
    bool Hurting(uint32_t player, uint32_t whom, uint32_t quarters) override;
    void Killed(uint32_t player, const char* enemy) override;
    void Beaten(uint32_t player, uint32_t by) override;
    bool Saving(uint32_t player, const std::string& file, const std::string& content) override;

    struct Plugin;

private:
    std::filesystem::path m_Folder;
    std::vector<std::unique_ptr<Plugin>> m_All;
};

}  // namespace mp
