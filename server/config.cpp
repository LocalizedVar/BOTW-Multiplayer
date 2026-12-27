#include "config.hpp"
#include <algorithm>
#include <fstream>
#include <sstream>

namespace mp {
namespace {

std::string Trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return s;
}

}  // namespace

void Config::Read() {
    std::ifstream in(m_File);
    bool first = true;
    for (std::string line; std::getline(in, line); first = false) {
        if (first && line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);                 // what Windows' editor puts before UTF-8
        line = Trim(line);
        const size_t e = line.find('=');
        if (line.empty() || line[0] == '#' || e == std::string::npos) continue;
        m_Values.emplace_back(Lower(Trim(line.substr(0, e))), new std::string(Trim(line.substr(e + 1))));
    }
}

const std::string& Config::Text(const std::string& key, const std::string& usual, const std::string& about) {
    for (const auto& [k, v] : m_Values) if (k == Lower(key)) return *v;
    std::error_code e;
    std::filesystem::create_directories(m_File.parent_path(), e);
    const bool fresh = !std::filesystem::exists(m_File, e) || std::filesystem::file_size(m_File, e) == 0;
    std::ofstream out(m_File, std::ios::app);
    out << (fresh ? "" : "\n");
    for (size_t at = 0; at < about.size();) {
        const size_t end = std::min(about.find('\n', at), about.size());
        out << "# " << about.substr(at, end - at) << "\n";
        at = end + 1;
    }
    out << key << " = " << usual << "\n";
    m_Values.emplace_back(Lower(key), new std::string(usual));
    return *m_Values.back().second;
}

bool Config::Yes(const std::string& key, bool usual, const std::string& about) {
    const std::string v = Lower(Text(key, usual ? "true" : "false", about));
    if (v == "true" || v == "yes" || v == "on" || v == "1") return true;
    if (v == "false" || v == "no" || v == "off" || v == "0") return false;
    m_Complaints.push_back(key + " has to be true or false, not '" + v + "'. Using " + (usual ? "true" : "false"));
    return usual;
}

int Config::Number(const std::string& key, int usual, int least, int most, const std::string& about) {
    const std::string v = Text(key, std::to_string(usual), about);
    if (!v.empty() && v.size() < 9 && v.find_first_not_of("0123456789") == std::string::npos)
        if (const int n = std::stoi(v); n >= least && n <= most) return n;
    m_Complaints.push_back(key + " has to be a number from " + std::to_string(least) + " to " + std::to_string(most) + ", not '" + v + "'. Using " +
                           std::to_string(usual));
    return usual;
}

void EachLine(const std::filesystem::path& file, const std::function<void(const std::string&)>& say, const std::function<bool(std::istream&)>& take) {
    std::ifstream in(file);
    size_t bad = 0;
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        if (!(words >> std::ws).eof() && !take(words)) ++bad;
    }
    in.clear();
    if (in.is_open() && in.seekg(-1, std::ios::end) && in.get() != '\n') std::ofstream(file, std::ios::app) << '\n';        // cut off by an editor
    if (bad) say(Utf8(file) + ": " + std::to_string(bad) + " lines make no sense and were skipped");
}

}  // namespace mp
