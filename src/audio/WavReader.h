#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace tabgroove {

std::filesystem::path toFsPath(const std::string& utf8Path);
//把utf8路径转成filesystem能认的路径，防止windows中文路径乱码

std::filesystem::path resolveAssetPath(const std::string& relativeUtf8Path);
//从当前目录往上级找assets目录，不管在哪个目录启动都能找到鼓采样

bool loadWavMonoFloat(const std::filesystem::path& path,
                      std::vector<float>& outSamples,
                      uint32_t targetSampleRate = 44100);
//读取wav文件并转成单声道浮点数组，采样率不一样的话顺便重采样

}
