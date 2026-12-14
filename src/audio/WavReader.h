#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace tabgroove {

// 跨平台 UTF-8 路径转换（兼容 C++17 / C++20）
std::filesystem::path toFsPath(const std::string& utf8Path);

// 跨平台资源路径查找：从当前工作目录逐级向上探测 assets/，兼容不同 IDE/CLI 工作目录
std::filesystem::path resolveAssetPath(const std::string& relativeUtf8Path);

// 纯 C++17 WAV 读取器：支持 16/24-bit PCM 与 32-bit Float，自动转单声道 float[-1,1] 并重采样到目标采样率
bool loadWavMonoFloat(const std::filesystem::path& path,
                      std::vector<float>& outSamples,
                      uint32_t targetSampleRate = 44100);

} // namespace tabgroove
