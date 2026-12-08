#include "ui/UiPreferences.h"

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace tabgroove {

namespace {
std::filesystem::path toPath(const std::string& utf8) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
#else
    return std::filesystem::u8path(utf8);
#endif
}
} // namespace

UiPreferences::UiPreferences(std::string configPath) : configPath_(std::move(configPath)) {}

bool UiPreferences::load() {
    std::ifstream in(toPath(configPath_));
    if (!in.is_open()) return false;
    recentFiles_.clear();
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) recentFiles_.push_back(line);
    }
    return true;
}

bool UiPreferences::save() const {
    std::ofstream out(toPath(configPath_), std::ios::trunc);
    if (!out.is_open()) return false;
    for (const auto& p : recentFiles_) {
        out << p << "\n";
    }
    return true;
}

void UiPreferences::addRecentFile(const std::string& utf8Path) {
    if (utf8Path.empty()) return;
    recentFiles_.erase(std::remove(recentFiles_.begin(), recentFiles_.end(), utf8Path),
                       recentFiles_.end());
    recentFiles_.insert(recentFiles_.begin(), utf8Path);
    if (recentFiles_.size() > 8) {
        recentFiles_.resize(8);
    }
    save();
}

} // namespace tabgroove
