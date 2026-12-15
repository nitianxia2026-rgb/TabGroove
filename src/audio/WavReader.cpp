#include "audio/WavReader.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

namespace tabgroove {

namespace {

///////////字节拼接工具

uint16_t readLE16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
    //wav里数字都是低字节在前，把2个字节拼成uint16
}

uint32_t readLE32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
    //同上，把4个字节拼成uint32，拿来读采样率或者块长度
}

int32_t readLE24Signed(const uint8_t* p) {
    int32_t v = static_cast<int32_t>(p[0]) |
                (static_cast<int32_t>(p[1]) << 8) |
                (static_cast<int32_t>(p[2]) << 16);
    if (v & 0x800000) v |= ~0xFFFFFF;
    //24位有符号数，如果最高位是1说明是负数，要把高8位全补成1
    return v;
}

}
//匿名namespace





/////////////路径处理和资源查找

std::filesystem::path toFsPath(const std::string& utf8Path) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(utf8Path.begin(), utf8Path.end()));
    //c++20下u8path废弃了，改成用u8string构造
#else
    return std::filesystem::u8path(utf8Path);
    //c++17直接用u8path，不然windows下中文路径打不开文件
#endif
}
//////保证中文路径能打开
std::filesystem::path resolveAssetPath(const std::string& relativeUtf8Path) {
    const std::filesystem::path rel = toFsPath(relativeUtf8Path);
    if (rel.is_absolute() && std::filesystem::exists(rel)) {
        return rel;
    }

    std::error_code ec;
    std::filesystem::path base = std::filesystem::current_path(ec);
    //传error_code防止目录异常直接抛异常崩掉
    for (int depth = 0; depth < 5 && !base.empty(); ++depth) {
        std::filesystem::path candidate = base / rel;
        if (std::filesystem::exists(candidate, ec)) {
            return candidate;
        }
        if (base == base.parent_path()) break;
        base = base.parent_path();
        //最多往父目录找5层，兼容在build目录或者ide里直接运行的情况
    }
    return rel;
}
//////////////找文件






///////////////wav文件解析
/*
磁盘 .wav 文件
  │
  ├─① 读盘验身 (L74-L88)      整文件读进字节数组 buf，检查开头是不是 "RIFF" + "WAVE"
  │
  ├─② 扫描分块 (L90-L113)     逐块扫 chunk，忽略杂质块，只提取 fmt（参数）和 data（波形起点）
  │
  ├─③ 解码混音 (L115-L143)    按 16/24/32bit 统一归一化到 [-1, 1]，多声道取平均压成单声道 mono
  │
  └─④ 采样率对齐 (L145-L160)  采样率已等于 44.1kHz 直接 move 交出；不等则线性插值重采样
  │
  ▼
输出 vector<float>（可直接交给 DrumKitInstrument 放进内存随时触发）
*/
bool loadWavMonoFloat(const std::filesystem::path& path,
                      std::vector<float>& outSamples,
                      uint32_t targetSampleRate) {
    outSamples.clear();

    std::ifstream in(path, std::ios::binary | std::ios::ate);
    //ate打开直接跳到文件尾，下面tellg就能直接拿到总字节数
    if (!in.is_open()) return false;

    const std::streamsize fileSize = in.tellg();
    if (fileSize < 44) return false;
    //正常wav文件头至少有44个字节，比这短肯定不对
    in.seekg(0, std::ios::beg);

    std::vector<uint8_t> buf(static_cast<size_t>(fileSize));
    if (!in.read(reinterpret_cast<char*>(buf.data()), fileSize)) return false;
    //鼓采样文件都很小，直接整份读进内存省得反复读盘

    if (std::memcmp(buf.data(), "RIFF", 4) != 0 || std::memcmp(buf.data() + 8, "WAVE", 4) != 0) {
        return false;
    }
    //检查开头是不是RIFF和WAVE，不是的话就不是标准wav

    uint16_t audioFormat = 0;
    uint16_t numChannels = 0;
    uint32_t sampleRate = 0;
    uint16_t bitsPerSample = 0;
    const uint8_t* dataPtr = nullptr;
    uint32_t dataBytes = 0;

    size_t offset = 12;
    //从第12字节开始一个个找块，不写死44是因为有些wav中间会夹带LIST或者JUNK块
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
            //拿到编码格式、声道数、采样率和位深
        } else if (std::memcmp(chunkId, "data", 4) == 0) {
            dataPtr = buf.data() + offset;
            dataBytes = chunkSize;
            //记录真正的波形数据从哪开始、有多长
        }
        offset += chunkSize + (chunkSize & 1u);
        //wav要求块按偶数对齐，奇数长度后面会多补1字节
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
                //16位整型归一化到-1到1之间
            } else if (audioFormat == 1 && bitsPerSample == 24) {
                v = static_cast<float>(readLE24Signed(sp)) / 8388608.0f;
                //24位整型除以2的23次方
            } else if (audioFormat == 3 && bitsPerSample == 32) {
                std::memcpy(&v, sp, sizeof(float));
                //32位浮点直接按字节拷出来，避免强转指针出问题
            } else {
                return false;
            }
            sum += v;
        }
        float avg = sum / static_cast<float>(numChannels);
        mono.push_back(std::isfinite(avg) ? std::clamp(avg, -1.0f, 1.0f) : 0.0f);
        //多声道取平均混成单声道，顺便拦一下异常浮点值
    }

    if (sampleRate == targetSampleRate || mono.empty()) {
        outSamples = std::move(mono);
        //采样率正好对得上就直接move出去，不用拷贝
        return !outSamples.empty();
    }

    const double ratio = static_cast<double>(sampleRate) / static_cast<double>(targetSampleRate);
    const size_t outLen = std::max<size_t>(1, static_cast<size_t>(std::llround(mono.size() / ratio)));
    outSamples.resize(outLen);
    //采样率对不上的话（比如48k转44.1k），做个简单的线性插值重采样
    for (size_t i = 0; i < outLen; ++i) {
        const double pos = static_cast<double>(i) * ratio;
        const size_t idx0 = std::min(static_cast<size_t>(pos), mono.size() - 1);
        const size_t idx1 = std::min(idx0 + 1, mono.size() - 1);
        const float frac = static_cast<float>(pos - static_cast<double>(idx0));
        outSamples[i] = mono[idx0] * (1.0f - frac) + mono[idx1] * frac;
    }
    return true;
}

}
