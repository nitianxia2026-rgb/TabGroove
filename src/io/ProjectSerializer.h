#pragma once

#include "DataTypes.h"
#include "core/Track.h"

#include <string>

namespace tabgroove {

// 将曲谱快照持久化为 UTF-8 格式 JSON 工程文件（支持中文路径）
Result saveProjectToJson(const SongSnapshot& song, const std::string& utf8Path);

// 从 UTF-8 JSON 工程文件反序列化为 SongModel（容错解析，坏文件返回 Result{false, ...}，绝不崩溃）
Result loadProjectFromJson(const std::string& utf8Path, SongModel& outSong);

} // namespace tabgroove
