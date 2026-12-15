#pragma once

#include "DataTypes.h"
#include "core/Track.h"

#include <string>

namespace tabgroove {

Result saveProjectToJson(const SongSnapshot& song, const std::string& utf8Path);
//把当前曲谱快照存成json工程文件，支持中文路径

Result loadProjectFromJson(const std::string& utf8Path, SongModel& outSong);
//读取json工程还原成SongModel，文件坏了就温和报错不崩溃

}
