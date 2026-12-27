#pragma once
// Settings files: "Key = value", one per line, # begins a comment. A setting that is missing is added with its usual value.
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <string>
#include <utility>
#include <vector>

namespace mp {

inline std::string Utf8(const std::filesystem::path& p) { const auto s = p.u8string(); return {s.begin(), s.end()}; }     // string() fails for some letters

// Files the server adds lines to: `take` gets the words of each line that isn't empty, and says whether they make sense. The others are reported.
void EachLine(const std::filesystem::path& file, const std::function<void(const std::string&)>& say, const std::function<bool(std::istream&)>& take);

class Config {
public:
    explicit Config(std::filesystem::path file) : m_File(std::move(file)) { Read(); }
    // `about`: a comment for the file. The value stays where it is until the Config goes.
    const std::string& Text(const std::string& key, const std::string& usual, const std::string& about = "");
    bool Yes(const std::string& key, bool usual, const std::string& about = "");          // true/false, yes/no, on/off, 1/0
    int Number(const std::string& key, int usual, int least, int most, const std::string& about = "");
    const std::vector<std::string>& Complaints() const { return m_Complaints; }            // values that make no sense

private:
    void Read();
    std::filesystem::path m_File;
    std::vector<std::pair<std::string, std::string*>> m_Values;                            // never freed: plugins hold pointers into them
    std::vector<std::string> m_Complaints;
};

}  // namespace mp
