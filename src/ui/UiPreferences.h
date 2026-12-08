#pragma once
#include <string>
#include <vector>

namespace tabgroove {

// 子系统 B 本地界面偏好配置持久化类（C++ 标准文件流读写 ui_config.cfg）
class UiPreferences {
public:
    explicit UiPreferences(std::string configPath = "ui_config.cfg");

    bool load();
    bool save() const;

    void addRecentFile(const std::string& utf8Path);
    const std::vector<std::string>& recentFiles() const { return recentFiles_; }

private:
    std::string configPath_;
    std::vector<std::string> recentFiles_;
};

} // namespace tabgroove
