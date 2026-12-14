#pragma once

#include "DataTypes.h"

#include <cstdint>
#include <string>
#include <vector>

namespace tabgroove {

// 离线渲染整首曲谱为交错立体声浮点 PCM（[L0, R0, L1, R1, ...]）
std::vector<float> renderSongToStereoPcm(const SongSnapshot& song, uint32_t sampleRate = 44100);

// 导出整首曲谱为标准 44.1kHz 16-bit 立体声 WAV 文件（支持 UTF-8 / 中文路径）
Result exportSongToWav(const SongSnapshot& song,
                       const std::string& utf8Path,
                       uint32_t sampleRate = 44100);

// 导出整首曲谱为标准 SMF Format 1 (PPQ=480) MIDI 文件（兼容 Guitar Pro 多轨与 GM 10 通道鼓映射）
Result exportSongToMidi(const SongSnapshot& song, const std::string& utf8Path);

} // namespace tabgroove
