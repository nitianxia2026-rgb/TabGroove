# Third-Party Single-Header Dependencies (Subsystem A Only)

本目录仅用于存放子系统 A（纯 C++ 音频与工程 IO 层）使用的两个开源单头文件库（子系统 B 的 Qt GUI 代码无需引用此目录）：

- `miniaudio.h`（Public Domain / MIT-0）：跨平台实时 PCM 音频输出（macOS CoreAudio / Windows WASAPI）
- `json.hpp`（`nlohmann/json`, MIT）：标准 `.json` 工程文件序列化与反序列化
