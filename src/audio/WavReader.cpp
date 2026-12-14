#include "audio/WavReader.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

namespace tabgroove {

namespace {

uint16_t readLE16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t readLE32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

int32_t readLE24Signed(const uint8_t* p) {
    int32_t v = static_cast<int32_t>(p[0]) |
                (static_cast<int32_t>(p[1]) << 8) |
                (static_cast<int32_t>(p[2]) << 16);
    if (v & 0x800000) v |= ~0xFFFFFF;
    return v;
}

} // namespace

std::filesystem::path toFsPath(const std::string& utf8Path) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(utf8Path.begin(), utf8Path.end()));
#else
    return std::filesystem::u8path(utf8Path);
#endif
}

std::filesystem::path resolveAssetPath(const std::string& relativeUtf8Path) {
    const std::filesystem::path rel = toFsPath(relativeUtf8Path);
    if (rel.is_absolute() && std::filesystem::exists(rel)) {
        return rel;
    }

    std::error_code ec;
    std::filesystem::path base = std::filesystem::current_path(ec);
    for (int depth = 0; depth < 5 && !base.empty(); ++depth) {
        std::filesystem::path candidate = base / rel;
        if (std::filesystem::exists(candidate, ec)) {
            return candidate;
        }
        if (base == base.parent_path()) break;
        base = base.parent_path();
    }
    return rel;
}

bool loadWavMonoFloat(const std::filesystem::path& path,
                      std::vector<float>& outSamples,
                      uint32_t targetSampleRate) {
    outSamples.clear();
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) return false;

    const std::streamsize fileSize = in.tellg();
    if (fileSize < 44) return false;
    in.seekg(0, std::ios::beg);

    std::vector<uint8_t> buf(static_cast<size_t>(fileSize));
    if (!in.read(reinterpret_cast<char*>(buf.data()), fileSize)) return false;

    if (std::memcmp(buf.data(), "RIFF", 4) != 0 || std::memcmp(buf.data() + 8, "WAVE", 4) != 0) {
        return false;
    }

    uint16_t audioFormat = 0;
    uint16_t numChannels = 0;
    uint32_t sampleRate = 0;
    uint16_t bitsPerSample = 0;
    const uint8_t* dataPtr = nullptr;
    uint32_t dataBytes = 0;

    // 逐块扫描 RIFF chunk，兼容 LIST / JUNK / fact 等任意附加元数据块
    size_t offset = 12;
    while (offset + 8 <= buf.size()) {
        const uint8_t* chunkId = buf.data() + offset;
        const uint32_t chunkSize = readLE32(buf.data() + offset + 4);
        offset += 8;
        if (offset + chunkSize > buf.size()) break;

        if (std::memcmp(chunkId, "fmt ", 4) == 0 && chunkSize >= 16) {
            audioFormat = readLE16(buf.data() + offset);
            numChannels = readLE16(buf.data() + offset + 2);
            sampleRate = readLE32(buf.data() + offset + 4);
            bitsPerSample = readLE16(buf.data() + offset + 14);
        } else if (std::memcmp(chunkId, "data", 4) == 0) {
            dataPtr = buf.data() + offset;
            dataBytes = chunkSize;
        }
        offset += chunkSize + (chunkSize & 1u); // WAV 偶数字节对齐
    }

    if (!dataPtr || numChannels == 0 || sampleRate == 0 || bitsPerSample == 0) {
        return false;
    }

    const size_t bytesPerSample = bitsPerSample / 8;
    const size_t frameBytes = bytesPerSample * numChannels;
    if (frameBytes == 0) return false;
    const size_t numFrames = dataBytes / frameBytes;

    std::vector<float> mono;
    mono.reserve(numFrames);

    for (size_t i = 0; i < numFrames; ++i) {
        float sum = 0.0f;
        const uint8_t* frame = dataPtr + i * frameBytes;
        for (uint16_t ch = 0; ch < numChannels; ++ch) {
            const uint8_t* sp = frame + ch * bytesPerSample;
            float v = 0.0f;
            if (audioFormat == 1 && bitsPerSample == 16) {
                const int16_t s16 = static_cast<int16_t>(readLE16(sp));
                v = static_cast<float>(s16) / 32768.0f;
            } else if (audioFormat == 1 && bitsPerSample == 24) {
                v = static_cast<float>(readLE24Signed(sp)) / 8388608.0f;
            } else if (audioFormat == 3 && bitsPerSample == 32) {
                std::memcpy(&v, sp, sizeof(float));
            } else {
                return false;
            }
            sum += v;
        }
        float avg = sum / static_cast<float>(numChannels);
        mono.push_back(std::isfinite(avg) ? std::clamp(avg, -1.0f, 1.0f) : 0.0f);
    }

    if (sampleRate == targetSampleRate || mono.empty()) {
        outSamples = std::move(mono);
        return !outSamples.empty();
    }

    // 若采样率与目标不一致，线性插值重采样
    const double ratio = static_cast<double>(sampleRate) / static_cast<double>(targetSampleRate);
    const size_t outLen = std::max<size_t>(1, static_cast<size_t>(std::llround(mono.size() / ratio)));
    outSamples.resize(outLen);
    for (size_t i = 0; i < outLen; ++i) {
        const double pos = static_cast<double>(i) * ratio;
        const size_t idx0 = std::min(static_cast<size_t>(pos), mono.size() - 1);
        const size_t idx1 = std::min(idx0 + 1, mono.size() - 1);
        const float frac = static_cast<float>(pos - static_cast<double>(idx0));
        outSamples[i] = mono[idx0] * (1.0f - frac) + mono[idx1] * frac;
    }
    return true;
}

} // namespace tabgroove
