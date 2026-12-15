#pragma once

#include "DataTypes.h"

#include <cstdint>
#include <string>
#include <vector>

namespace tabgroove {

std::vector<float> renderSongToStereoPcm(const SongSnapshot& song, uint32_t sampleRate = 44100);
//把整首歌离线算成交错立体声浮点数组（左0右0左1右1）

Result exportSongToWav(const SongSnapshot& song,
                       const std::string& utf8Path,
                       uint32_t sampleRate = 44100);
//导出44.1kHz 16位立体声wav文件，支持中文路径

Result exportSongToMidi(const SongSnapshot& song, const std::string& utf8Path);
//导出多轨midi文件，鼓放第10通道，可以直接拖进Guitar Pro打开

}
