# 《TabGroove》项目工程蓝图与接口规范（定稿基线）

> **更新日期**：2026-12-08  
> **团队成员**：倪天夏 / 毛毛（队长，macOS，负责子系统 A） · 刘翔宇（队员，Windows，负责子系统 B）  
> **里程碑节点**：冲刺 **第 16 周周二（2026-12-15）** 课堂演示（备选第 17 周 12-22），全部材料于 **2026-12-30 22:00** 前提交学委。

---

## 零、相对初版同步文档的已拍板变更汇总

经过从宏观到微观逐项推演，以下 5 项设计已正式拍板定型（后续开发以此为准）：

1. **文件格式与真 Guitar Pro 互通（方案 5-2）**：
   - 废弃自造的 `.tgp` 后缀，本软件完整工程统一采用标准 **`.json`** 保存与读取；
   - 支持导出标准 **`.wav`** 成品音频；
   - 新增导出国际标准 **`.mid`（Standard MIDI File Format 1，含 GM 第 10 通道标准鼓轨）**，导出的 `.mid` 可直接拖入正版 Guitar Pro 打开看谱与播放。
2. **乐器发声方案（方案 2B 混合引擎）**：
   - **吉他（6 弦）与贝斯（4 弦）**：纯 C++ Karplus-Strong 拨弦物理建模合成；
   - **爵士鼓组**：默认加载 **8 个轻量真实 `.wav` 短采样**（纯 C++ 解析 WAV 二进制文件），缺失采样时自动回退纯 C++ 算法合成兜底；内置 **闭镲自动截断开镲延音（Hi-Hat Choke）** 真鼓细节。
3. **谱线与记谱体系（Songsterr 多乐器专属演奏谱）**：
   - **吉他轨**：**6 线 TAB 谱**（填品位 `0~24`）；
   - **贝斯轨**：**4 线 TAB 谱**（填品位 `0~24`，与吉他共用同一画布类 `TabCanvasWidget`，按 `stringCount` 动态绘制）；
   - **爵士鼓轨**：**正统 5 线打击乐谱（鼓画法 A）**——拉宽五线谱行距防误触，鼓类画实心圆 `●`、镲片画叉号 `×`（开镲画 `⊗`），画布最左侧对齐标注鼓件名称提示。
4. **画布视图与轨道面板精简**：
   - 画布采用 **单轨聚焦编辑视图（4A）+ 横向单行长卷轴（排法 A）**（后台播放仍为多轨同时混音）；
   - 左侧每条轨道精简为：**音量滑块 + `[M 静音]` `[S 独奏]` + 3 个效果器开关按钮（`OD 失真` / `DLY 延迟` / `LPF 低通`）**，不做 Pan 声像滑块。
5. **MVP 范围严控**：
   - 主题换肤、A-B 段变速循环、常用和弦一键填入、底部实时波形示波器 **全部移出第一阶段 MVP**，确保 7 天内高质量跑通核心闭环；
   - UI 层（子系统 B）保留两套天然必做的多态体系：`ScoreCanvasWidget`（乐谱画布多态）与 `TrackToolBarWidget`（轨道专属编辑工具栏多态）。

---

## 一、宏观蓝图：交付物形态与技术栈

### 1. 软件运行形态
- **本地离线原生桌面窗口程序**（无需联网、无需浏览器、无需外装商业音源）：
  - **macOS（队长开发与课堂投屏演示主力）**：编译产出 `TabGroove.app`；
  - **Windows（队员开发与机房运行兼容）**：编译产出 `TabGroove.exe`（附带运行所需最小 Qt DLL 即可双击离线运行）。

### 2. 核心技术栈
- **语言与构建**：`C++17` + `CMake 3.16+`（统一开启 UTF-8 源编码编译选项）
- **GUI 框架**：仅依赖 **`Qt6::Widgets`**（纯 C++ 代码构建界面，不使用 `.ui` XML 拖拽文件）
- **随源码打包的单头文件库**（置于 `third_party/`）：
  - `miniaudio.h`：跨平台实时 PCM 音频输出（macOS CoreAudio / Windows WASAPI）
  - `json.hpp`（`nlohmann/json`）：标准 `.json` 工程文件序列化与反序列化

### 3. 课程最终提交物清单（12.30 截止）
- **小组源码包（1 份，队长提交）**：`第x组TabGroove系统源码`（仅含 `CMakeLists.txt`、`include/`、`src/`、`third_party/`、`assets/`，不含 `build/` 与 IDE 缓存）。
- **个人综合实训报告（每人 1 份，电子版 + 纸质版）**：`学号姓名--第x组`，重点阐述各自负责子系统的类设计、核心实现与测试，末尾必须完整填写 **「附1：小组分工」** 与 **「附2：AI使用报告」**。

---

## 二、中观蓝图：主窗口布局与交互细则

### 1. 主窗口四区布局（默认 `1280 × 760`）

```text
+-----------------------------------------------------------------------------------+
| [新建] [打开.json] [保存.json] [Demo预设▼] [导出.wav] [导出.mid] | [撤销] [重做]   |
| [ ▶ 播放/暂停(Space) ] [ ⏹ 停止 ]   BPM:[ 120 ▲▼]  拍号:[4/4▼]  [🔔节拍器]  01:03 |
+----------------------+------------------------------------------------------------+
| 轨道列表 [+新增轨道]  | 当前轨道工具条（随选中轨道多态切换）：                      |
|----------------------| • 弦乐轨：时值 [全][二分][四分][八分][十六分]               |
| ▶ 1. 电吉他 (6弦)    |           技巧 [普通][PM闷音][延音][/滑音]     [删除音符]   |
|   [M] [S] 音量[===o] | • 爵士鼓：力度 [普通][重音 >][轻音Ghost] 踩镲[闭×|开⊗] [清空]|
|   [OD] [DLY] [LPF]   +------------------------------------------------------------+
|                      | 中央单轨聚焦画布（横向单行长卷轴滚动，红线 ┃ 跟随播放推进）  |
|   2. 电贝斯 (4弦)    |                                                            |
|   [M] [S] 音量[==o=] |  [选中吉他轨 → 显示 6 线 TAB；选中贝斯轨 → 显示 4 线 TAB]    |
|   [OD] [DLY] [LPF]   |   小节 1 (4/4拍固定16个等宽十六分音符槽，每4格一拍加深分隔)  |
|                      | e |---0-------3---|---5-------12--|---...                  |
|   3. 爵士鼓 (鼓谱)    | B |---1---┃---0---|---5-------12--|---...                  |
|   [M] [S] 音量[====o]| G |---0---┃---0---|---6-----------|---...                  |
|   [OD] [DLY] [LPF]   | D |---2---┃---0---|---7-----------|---...                  |
|                      | A |---3---┃---2---|---7-----------|---...                  |
|                      | E |-------┃---3---|---5-----------|---...                  |
|                      |                                                            |
|                      |  [选中爵士鼓轨 → 切换显示带左侧文字提示的正统 5 线鼓谱]      |
|                      |  Crash   ---*---------------   (上加一线 ×)                 |
|                      |  Hi-Hat    ×   ×   ⊗   ×      (5线上方：×闭镲 / ⊗开镲)     |
|                      |  Ride    ═════════×═════════  (第5线 ×)                    |
|                      |  Hi-Tom            ●          (第4间 ●)                    |
|                      |          ═══════════════════  (第4线)                      |
|                      |  Snare         ●       ●      (第3间 ●)                    |
|                      |          ═══════════════════  (第3线)                      |
|                      |  Fl-Tom                ●      (第2间 ●)                    |
|                      |          ═══════════════════  (第2线)                      |
|                      |  Kick      ●       ●          (第1间 ●)                    |
|                      |          ═══════════════════  (第1线)                      |
|                      |       [+ 添加小节]  [- 删除末尾小节]                        |
+----------------------+------------------------------------------------------------+
```

### 2. 核心交互与边界行为规则
- **工程初始与最小下限防呆**：
  - 启动或执行 `newProject()` 时：默认 `120 BPM`、`4/4` 拍、初始 `4` 个小节，并**默认自动创建 2 条轨道**（`轨道 0：过载电吉他 6 弦`、`轨道 1：标准爵士鼓`），确保打开窗口即可画谱试听，杜绝空轨道空白态。
  - **最小保留下限**：工程强制保留 **至少 1 条轨道、至少 1 个小节**（只剩 1 条轨或 1 个小节时，`removeTrack` / `removeLastMeasure` 安全忽略，UI 对应删除按钮置灰）。
  - **播放终止与工程切换保护**：播完最后一小节末尾槽位后**自动停止并归零**（`isPlaying = false, measure = 0, slot = 0`）；执行 `newProject / loadDemo / loadProjectJson` 时，引擎内部自动先停止播放并清空 Undo/Redo 栈，UI 在收到重绘通知后若发现 `selectedTrackIdx >= tracks.size()` 自动重置为 `0`。
- **统一等宽时间轴与节拍换算**：
  - `BPM` 定义为每分钟四分音符（1 拍）数，1 拍固定切分为 **4 个十六分音符步进槽（Slot）**；单槽精确时长 `slotSeconds = 15.0 / bpm`（如 `120 BPM` 下单槽 `0.125s`）。
  - `4/4` 拍每小节 `16` 槽（`0..15`，拍点为 `0, 4, 8, 12`）；`3/4` 拍每小节 `12` 槽（`0..11`，拍点为 `0, 4, 8`）；每 4 槽绘制较粗拍线或交替浅底色辅助对齐。
  - **节拍器发声规则**：仅在拍点槽发声——每小节 `slot 0` 为强拍高音脉冲（`1200 Hz`, `35ms`），其余拍点槽为弱拍低音脉冲（`800 Hz`, `35ms`）。
  - **拍号切换规则**：`4/4 → 3/4` 时将 `12..15` 槽存入命令快照后裁剪（支持 `Undo` 无损恢复）；`3/4 → 4/4` 时末尾自动补 4 个空槽。
- **吉他 / 贝斯录入与同弦单音物理约束**：
  - 鼠标点击 `(弦, 槽)` 或方向键 `↑ ↓ ← →` 移动高亮选框；
  - 键盘输入数字 `0~9`：支持 **400ms 双位数连输判定**（如 400ms 内连按 `1`、`2` 且组合值 `≤ 24` 记为 `12` 品，若超 `24` 则覆盖为新个位数）；录入瞬间触发单音试听；
  - **不跨小节自动裁剪**：单音符 `durationSteps`（1/2/4/8/16）自动限制在本小节剩余槽数 `min(durationSteps, slotsPerBar - slotIdx)` 内，MVP 不做跨小节延音弧线；
  - **同弦单音互斥（对齐 Guitar Pro）**：在同一小节同一根弦的 `slot S` 写入持续 `D` 格的新音符时，引擎自动：① 将前面延伸越过 `S` 的同弦旧音符截断至 `S` 结束；② 清除 `[S+1, S+D-1]` 覆盖区间内的同弦旧音符。`Delete/Backspace` 删除当前格音符。
- **爵士鼓 5 线谱录入与同槽规则**：
  - 采用宽间距 5 线谱（建议半线距 `halfStep = 14px`，相邻黑线间距 `28px`），最左侧固定绘制鼓件名称辅助定位；MVP 不做复杂连梁符尾（`♫`），同列多鼓点仅用一条简单竖直细线（符干）连接符头；
  - **左键单击**吸附最近的鼓件 `step` 坐标：放置或取消该鼓点（放置瞬间响一声对应采样）；踩镲行按工具栏当前选中的“闭镲 `×` / 开镲 `⊗`”落点；
  - **同槽叠加与开闭镲互斥**：同一 `slot` 允许不同鼓件同时叠加（如 `踩镲 + 军鼓 + 底鼓`），但同槽内 `ClosedHiHat` 与 `OpenHiHat` 自动互斥替换；
  - **右键单击**已有鼓点：在 `普通 Normal` → `重音 Accent（符头旁标 >）` → `轻音 Ghost（符头加括号 () 或缩小）` 之间循环切换。
- **多轨播放同步**：按 `Space` 或点播放键，后台多轨混音输出，UI 主线程通过 `30ms QTimer` 轮询 `getPlayhead()` 更新红线位置并自动横向滚屏。

---

## 三、微观蓝图：目录树、类体系、数据映射与接口契约

### 1. 工程目录与物理分工隔离

```text
TabGroove/
├── CMakeLists.txt                  # 跨平台构建配置
├── .gitignore                      # 忽略 build/、.DS_Store、IDE 本地配置
├── include/                        # 【共享契约层：Day 1 确认后冻结】
│   ├── DataTypes.h                 # 只读曲谱快照 DTO、枚举与常量映射
│   └── TabGrooveFacade.h           # A 向 B 暴露的唯一门面类接口
├── third_party/
│   ├── miniaudio.h                 # 单头文件跨平台音频输出
│   └── json.hpp                    # 单头文件 JSON 库
├── assets/
│   ├── samples/drums/              # 8 个真鼓采样 .wav（总大小 < 1MB）
│   └── demos/                      # 2 首内置演示工程（demo_rock.json, demo_groove.json）
├── src/
│   ├── core/                       # 【子系统 A - 倪天夏】模型 + 撤销命令栈 + 门面实现
│   │   ├── Track.h / .cpp          # Track → StringTrack, DrumTrack
│   │   ├── EditCommand.h / .cpp    # EditCommand → 具体编辑命令派生类 + CommandHistory
│   │   └── TabGrooveFacade.cpp     # 门面实现（Day 1 先提供假数据 Stub）
│   ├── audio/                      # 【子系统 A - 倪天夏】物理建模 + 采样鼓 + 效果器 + 混音播放
│   │   ├── Instrument.h / .cpp     # Instrument → PluckedStringSynth, SampledDrumKit, SynthDrumKit
│   │   ├── AudioEffect.h / .cpp    # AudioEffect → OverdriveEffect, DelayEffect, LowPassFilter
│   │   ├── WavReader.h / .cpp      # 纯 C++ 读取解析 PCM .wav 鼓采样
│   │   └── AudioEngine.h / .cpp    # 多轨混音、节拍器、Hi-Hat Choke、miniaudio 回调与播放头时钟
│   ├── io/                         # 【子系统 A - 倪天夏】JSON 工程存取 + WAV/MIDI 导出
│   │   ├── ProjectSerializer.h/.cpp# .json 工程读写
│   │   └── FileExporter.h / .cpp   # FileExporter → WavExporter(.wav), MidiExporter(.mid)
│   ├── ui/                         # 【子系统 B - 刘翔宇】Qt6::Widgets 界面与自绘画布
│   │   ├── MainWindow.h / .cpp     # 主窗口、菜单快捷键、30ms QTimer 播放头轮询、文件弹窗
│   │   ├── TransportBar.h / .cpp   # 顶部传输控制栏
│   │   ├── TrackSidebar.h / .cpp   # 左侧轨道列表与音量/M/S/效果器开关卡片
│   │   ├── TrackToolBar.h / .cpp   # TrackToolBarWidget → StringToolBarWidget, DrumToolBarWidget
│   │   ├── ScoreCanvas.h / .cpp    # ScoreCanvasWidget → TabCanvasWidget, DrumStaffCanvasWidget
│   │   └── UiPreferences.h / .cpp  # 纯 C++ 文件流读写 ui_config.cfg（保存最近打开文件路径）
│   └── app/
│       └── main.cpp                # 【子系统 B - 刘翔宇】程序入口
└── tests/
    └── engine_cli_test.cpp         # 【子系统 A - 倪天夏】纯 C++ 命令行独立测试程序
```

### 2. 双人 OOP 类继承与多态体系

```mermaid
classDiagram
    class Track { <<abstract>> +kind() +clearMeasure()* }
    Track <|-- StringTrack
    Track <|-- DrumTrack

    class Instrument { <<abstract>> +noteOn()* +processSample()* }
    Instrument <|-- PluckedStringSynth
    Instrument <|-- SampledDrumKit
    Instrument <|-- SynthDrumKit

    class AudioEffect { <<abstract>> +process(float)* +reset()* }
    AudioEffect <|-- OverdriveEffect
    AudioEffect <|-- DelayEffect
    AudioEffect <|-- LowPassFilter

    class EditCommand { <<abstract>> +execute()* +undo()* }
    EditCommand <|-- SetStringNoteCommand
    EditCommand <|-- SetDrumHitCommand
    EditCommand <|-- StructureEditCommand

    class FileExporter { <<abstract>> +exportToFile(SongSnapshot, path)* }
    FileExporter <|-- WavExporter
    FileExporter <|-- MidiExporter

    class ScoreCanvasWidget { <<abstract>> +paintScore()* +hitTest()* }
    ScoreCanvasWidget <|-- TabCanvasWidget
    ScoreCanvasWidget <|-- DrumStaffCanvasWidget

    class TrackToolBarWidget { <<abstract>> +resetState()* }
    TrackToolBarWidget <|-- StringToolBarWidget
    TrackToolBarWidget <|-- DrumToolBarWidget
```

### 3. 乐理基准、声学实现与工业标准导出规范

#### （1）弦序坐标系与标准定弦表（强制从上到下编号）
- **铁律**：**`stringIdx = 0` 永远代表屏幕最顶上一根线 = 第 1 弦（最高音细弦）**；下标越大位置越靠下、音高越低：
  - **6 弦吉他（`stringCount = 6`）**：`idx 0`=`1弦 e4 (MIDI 64, 329.63Hz)`，`idx 1`=`2弦 B3 (59, 246.94Hz)`，`idx 2`=`3弦 G3 (55, 196.00Hz)`，`idx 3`=`4弦 D3 (50, 146.83Hz)`，`idx 4`=`5弦 A2 (45, 110.00Hz)`，`idx 5`=`6弦 E2 (40, 82.41Hz)`。
  - **4 弦电贝斯（`stringCount = 4`）**：`idx 0`=`1弦 G2 (MIDI 43, 98.00Hz)`，`idx 1`=`2弦 D2 (38, 73.42Hz)`，`idx 2`=`3弦 A1 (33, 55.00Hz)`，`idx 3`=`4弦 E1 (28, 41.20Hz)`。
- **音高与频率公式**：`midiNote = tuningMidi[stringIdx] + fret`，`freqHz = 440.0 * std::pow(2.0, (midiNote - 69) / 12.0)`。

#### （2）4 种弦乐演奏技巧的三位一体规范（单音自包含属性）
| `Articulation` 枚举 | UI 画布画法（B） | 物理建模声学实现（A） | MIDI 导出映射（A） |
| :--- | :--- | :--- | :--- |
| `Normal`（普通） | 品位数字 + 右侧持续槽横条 | Karplus-Strong 标准衰减（反馈 `0.996`），`durationSteps` 到期施加阻尼止音 | 标准时长 `NoteOn → NoteOff`，力度 `96` |
| `PalmMute`（闷音） | 数字正上方标 `PM` | 环路加重低通滤波 + 短促衰减（反馈 `0.975`），呈现“噗噗”护弦闷音 | 有效导出时长缩短为 `50%`，力度 `88` |
| `LetRing`（延音） | 数字正上方标 `LR` | 忽略 `durationSteps` 止音点，长余振（反馈 `0.9985`）直至同弦下次触发 | `NoteOff` 延长至同弦下一音符起点或小节末 |
| `Slide`（滑音） | 数字左侧标斜杠（如 `/7`） | 同小节前紧邻音符同弦时从前一音品位 `45ms` 线性扫频滑入；否则从 `max(0, fret-2)` 品 `45ms` 无头滑入 | 输出目标音高标准音符（免复杂弯音包络） |

#### （3）爵士鼓 8 音色 ↔ PAS 5 线谱整数步长 ↔ GM 第 10 通道 MIDI 映射
- **5 条黑色五线谱横线固定绘制在**：`step = 2`（第 5 线）、`4`（第 4 线）、`6`（第 3 线）、`8`（第 2 线）、`10`（第 1 线）；像素纵坐标 `y = staffTopY + step * halfStep`（推荐 `halfStep = 14px`）：

| `DrumPiece` 枚举 | 中文名 | 5 线谱半线距坐标 `step` | 符头绘制 | GM MIDI 键号 (Ch.10) | 采样文件名 | 特殊音频逻辑 |
| :--- | :--- | :--- | :---: | :---: | :--- | :--- |
| `Crash` | 吊镲 | `step = 0`（上加一线，带短加线） | `×` | `49` | `crash.wav` | 长延音镲片 |
| `ClosedHiHat` | 闭镲 | `step = 1`（第 5 线上方） | `×` | `42` | `hh_closed.wav` | **触发时立即截断 `OpenHiHat` 尾音（Choke）** |
| `OpenHiHat` | 开镲 | `step = 1`（第 5 线上方，同高互斥） | `⊗` | `46` | `hh_open.wav` | 可被后续 `ClosedHiHat` 截断 |
| `Ride` | 叮叮镲 | `step = 2`（正压第 5 线） | `×` | `51` | `ride.wav` | 金属叮叮声 |
| `HighTom` | 高音桶鼓 | `step = 3`（第 4 间） | `●` | `48` | `tom_hi.wav` | 中高频桶鼓 |
| `Snare` | 军鼓 | `step = 5`（第 3 间） | `●` | `38` | `snare.wav` | 核心军鼓 |
| `FloorTom` | 落地桶鼓 | `step = 7`（第 2 间） | `●` | `41` | `tom_fl.wav` | 低频桶鼓 |
| `Kick` | 底鼓 | `step = 9`（第 1 间） | `●` | `36` | `kick.wav` | 核心底鼓 |

- **力度系数 `VelocityLevel`**：`Ghost`（增益 `0.45f`，MIDI 力度 `55`）、`Normal`（增益 `0.80f`，MIDI 力度 `96`）、`Accent`（增益 `1.00f`，MIDI 力度 `124`）。

#### （4）音频信号链、采样规格与 WAV / MIDI 二进制规范
- **三类弦乐默认音色配置**：`AcousticGuitar` 柔和噪声激励（效果器默认全关）；`ElectricGuitar` 锐利拨片激励（**新建轨道默认开启 `Overdrive`**）；`ElectricBass` 厚重低频激励（默认全关）。
- **单轨信号链与混音**：`乐器干声 → Overdrive(tanh 软削波) → LowPass(一阶 IIR 1.8kHz) → Delay(250ms 反馈 0.35 干湿比 0.25) → × track.volume`；每条 `StringTrack` 按弦数维护独立 `KarplusStrongVoice` 实例（天然满足同弦单音截断、异弦和弦共鸣）。
- **DAW 标准 Mute / Solo 判定公式**：设 `anySolo` 表示是否存在任意轨道 `soloed == true`，则某轨发声条件固定为 `bool audible = !track.muted && (!anySolo || track.soloed);`；总线求和后经 `std::tanh(sum * 0.7f)` 软限幅防爆音，以 `44100 Hz` 立体声双声道（左右同相）输出。
- **采样与 `.wav` 导出规格**：`assets/samples/drums/` 预置采样统一为 `44100 Hz, 16-bit Signed PCM, 单声道 .wav`（免重采样，缺失文件自动切 `SynthDrumKit`）；导出 `.wav` 为标准 44 字节 RIFF 头、`44100 Hz, 16-bit PCM, Stereo`。
- **`.mid` 导出规格（兼容真 Guitar Pro 8）**：标准 **SMF Format 1** 大端序二进制，`PPQ = 480 ticks`（**1 个 `slot` 精确等于 `120 ticks`**）；`MTrk 0` 存 Tempo 与拍号元事件；弦乐轨分配 0-based 通道 `0, 1, 2...`（**严格跳过 `9`**）并写入 GM Program Change（木吉他 `25`、清音电吉他 `27`、失真电吉他 `29`、电贝斯 `33`）；爵士鼓轨**强制固定 0-based 通道 `9`（即 GM 第 10 打击乐通道，`0x99/0x89`）**。

---

### 4. A ↔ B 唯一共享头文件契约（可编译级定稿，采用 PImpl 物理隔离）

#### 文件 1：`include/DataTypes.h`
```cpp
#pragma once
#include <string>
#include <vector>

namespace tabgroove {

enum class InstrumentKind { AcousticGuitar, ElectricGuitar, ElectricBass, DrumKit };
enum class Articulation   { Normal, PalmMute, LetRing, Slide };
enum class DrumPiece      { Crash, ClosedHiHat, OpenHiHat, Ride, HighTom, Snare, FloorTom, Kick };
enum class VelocityLevel  { Ghost, Normal, Accent };
enum class EffectKind     { Overdrive, Delay, LowPass };

struct Result {
    bool ok = true;
    std::string message; // ok==false 时存放可直接弹窗展示的 UTF-8 中文错误说明
};

struct StringNoteData {
    int fret = -1;               // -1 表示该槽无音符；有效品位 0..24
    int durationSteps = 4;       // 持续槽数：1(十六分), 2(八分), 4(四分), 8(二分), 16(全)
    Articulation articulation = Articulation::Normal;
};

struct DrumHitData {
    DrumPiece piece = DrumPiece::Kick;
    VelocityLevel velocity = VelocityLevel::Normal;
};

struct StringMeasureData {
    // 维度固定为 notes[stringIdx][slotIdx]
    // stringIdx: 0 为最顶上第 1 弦(最高音), stringCount-1 为最底下最低音弦
    // slotIdx:   0 .. slotsPerBar-1 (4/4拍为16, 3/4拍为12)
    std::vector<std::vector<StringNoteData>> notes;
};

struct DrumMeasureData {
    // 维度固定为 slotHits[slotIdx]，存放该槽同时敲击的所有鼓件（同槽闭镲与开镲自动互斥）
    std::vector<std::vector<DrumHitData>> slotHits;
};

struct TrackSnapshot {
    std::string name;
    InstrumentKind kind = InstrumentKind::ElectricGuitar;
    int stringCount = 6;                 // 吉他=6, 贝斯=4, 爵士鼓=0
    std::vector<int> tuningMidi;         // 长度=stringCount，从 0(1弦) 到 stringCount-1
    float volume = 0.8f;                 // 0.0f .. 1.0f
    bool muted = false;
    bool soloed = false;
    bool overdriveEnabled = false;
    bool delayEnabled = false;
    bool lowPassEnabled = false;

    std::vector<StringMeasureData> stringMeasures; // kind != DrumKit 时有效，长度=measureCount
    std::vector<DrumMeasureData>   drumMeasures;   // kind == DrumKit 时有效，长度=measureCount
};

struct SongSnapshot {
    std::string title = "Untitled";
    int bpm = 120;                       // 40 .. 240
    int beatsPerBar = 4;                 // 4 或 3
    int slotsPerBar = 16;                // 固定 = beatsPerBar * 4
    int measureCount = 4;                // >= 1
    bool metronomeEnabled = false;
    std::vector<TrackSnapshot> tracks;   // >= 1
};

struct PlayheadState {
    bool isPlaying = false;
    int currentMeasure = 0;
    int currentSlot = 0;
    float slotProgress = 0.0f;           // 0.0f .. 1.0f，当前槽内部进度
};

// 鼓五线谱半线距纵坐标工具函数（五线谱5条黑线固定画在 step = 2, 4, 6, 8, 10）
inline int drumPieceStaffStep(DrumPiece p) {
    switch (p) {
        case DrumPiece::Crash:       return 0; // 上加一线
        case DrumPiece::ClosedHiHat: return 1; // 第5线上方
        case DrumPiece::OpenHiHat:   return 1; // 第5线上方(画带圈叉)
        case DrumPiece::Ride:        return 2; // 第5线
        case DrumPiece::HighTom:     return 3; // 第4间
        case DrumPiece::Snare:       return 5; // 第3间
        case DrumPiece::FloorTom:    return 7; // 第2间
        case DrumPiece::Kick:        return 9; // 第1间
    }
    return 9;
}

} // namespace tabgroove
```

#### 文件 2：`include/TabGrooveFacade.h`
```cpp
#pragma once
#include "DataTypes.h"
#include <functional>
#include <memory>

namespace tabgroove {

class TabGrooveFacade {
public:
    TabGrooveFacade();
    ~TabGrooveFacade();

    // 1. 只读快照与撤销状态（写时复制快照，UI 线程随时无锁安全读取）
    std::shared_ptr<const SongSnapshot> getSnapshot() const;
    bool canUndo() const;
    bool canRedo() const;

    // 2. 曲谱结构与音符编辑（自动加锁、入撤销栈、更新快照并在主线程触发 onSongChanged）
    void setTitle(const std::string& utf8Title);
    void setBpm(int bpm);
    void setTimeSignature(int beatsPerBar); // 仅接受 4 或 3

    int  addTrack(InstrumentKind kind, const std::string& utf8Name); // 返回新轨道索引
    void removeTrack(int trackIdx);         // 若只剩 1 条轨则安全忽略
    void addMeasure();
    void removeLastMeasure();               // 若只剩 1 小节则安全忽略

    void setStringNote(int trackIdx, int measureIdx, int slotIdx, int stringIdx,
                       int fret, int durationSteps, Articulation tech);
    void clearStringNote(int trackIdx, int measureIdx, int slotIdx, int stringIdx);

    void setDrumHit(int trackIdx, int measureIdx, int slotIdx, DrumPiece piece, VelocityLevel vel);
    void clearDrumHit(int trackIdx, int measureIdx, int slotIdx, DrumPiece piece);
    void clearDrumMeasure(int trackIdx, int measureIdx);

    // 混音参数（实时生效，不入撤销栈，避免拖动滑块污染撤销历史）
    void setTrackVolume(int trackIdx, float volume0To1);
    void setTrackMute(int trackIdx, bool muted);
    void setTrackSolo(int trackIdx, bool soloed);
    void setTrackEffect(int trackIdx, EffectKind effect, bool enabled);

    void undo();
    void redo();

    // 3. 播放控制与单音即时试听
    void play();
    void pause();
    void stop();
    void seek(int measureIdx, int slotIdx);
    void setMetronomeEnabled(bool enabled);
    PlayheadState getPlayhead() const;

    void previewStringNote(int trackIdx, int stringIdx, int fret, Articulation tech);
    void previewDrumHit(DrumPiece piece, VelocityLevel vel);

    // 4. 文件与预设（所有路径传 UTF-8 std::string，内部经 std::filesystem::u8path 处理）
    void   newProject();
    Result loadDemo(int demoIndex); // 0: Rock Riff, 1: Funk Groove
    Result loadProjectJson(const std::string& utf8Path);
    Result saveProjectJson(const std::string& utf8Path);
    Result exportWav(const std::string& utf8Path);
    Result exportMidi(const std::string& utf8Path);

    // 5. 主线程变更通知回调（仅在主线程同步编辑/加载结束时调用，绝不从音频线程回调）
    void setOnSongChanged(std::function<void()> callback);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_; // PImpl 隐藏所有内部模型/音频实现，UI 彻底免受引擎改动影响
};

} // namespace tabgroove
```

---

## 四、团队开发红线与子系统 B 交接验收标准（DoD Checklist）

### 1. 五条开发协作红线
1. **目录与契约锁死**：子系统 A 只改 `src/core/`、`src/audio/`、`src/io/`、`tests/`；子系统 B 只改 `src/ui/` 与 `src/app/main.cpp`。**未经双方微信同步，严禁私自修改 `include/` 下的两个契约头文件**。
2. **字符编码与跨平台路径规范**：所有源文件统一保存为 **UTF-8 无 BOM**；Qt 侧向 `TabGrooveFacade` 传递任何文件路径、曲名、轨道名时，**必须使用 `qstr.toUtf8().toStdString()`**（禁止使用 `toLocal8Bit()`）。
3. **纯 C++ 界面与多态结构要求**：不使用 `.ui` 拖拽文件，所有自定义窗口控件均采用 `.h + .cpp` 多文件编写；子系统 B 必须清晰实现 `ScoreCanvasWidget`（派生 `TabCanvasWidget`、`DrumStaffCanvasWidget`）与 `TrackToolBarWidget`（派生 `StringToolBarWidget`、`DrumToolBarWidget`）两套继承多态，以保障个人报告评分与代码量。
4. **单线程只读渲染准则**：UI 的 `paintEvent` 只从 `facade.getSnapshot()` 取数据只读绘制；播放红线与播放结束状态统一通过 UI 主线程 `30ms QTimer` 轮询 `facade.getPlayhead()` 刷新。
5. **Git 提交卫生**：开工前先 `git pull`；**必须本地编译零报错且运行不闪退**后再 `git commit & push`；严禁将 `build/`、`CMakeLists.txt.user` 等本地构建产物提交入库。

### 2. 子系统 B（GUI 层）10 项自测交接验收清单
> 刘翔宇在连着 Day 1 假数据 Stub（或完整引擎）自测时，以下 10 项全部打勾通过即视为达到合体交接标准：

- [ ] **1. 工程与导出弹窗闭环**：点击新建、打开 `.json`、保存 `.json`、加载两首内置 Demo、导出 `.wav`、导出 `.mid` 均能正常弹出文件选择框（含中文路径测试），当 `Result.ok == false` 时能弹出 `QMessageBox` 显示 `Result.message`。
- [ ] **2. 多态视图与工具栏联动**：点击左侧不同类型轨道卡片时，中央画布与中上部工具栏能无闪烁自动切换（吉他→6 线画布+弦乐工具栏；贝斯→4 线画布+弦乐工具栏；爵士鼓→5 线鼓谱画布+鼓工具栏）。
- [ ] **3. 轨道管理与混音控件**：支持新增四类轨道、删除轨道（剩 1 条轨时不可删或安全不崩）；拖动音量滑块、点击 `M`、`S`、`OD`、`DLY`、`LPF` 按钮能正确调用对应接口并同步高亮状态。
- [ ] **4. 弦乐画布渲染正确性**：`stringIdx = 0`（1 弦高音）固定画在最顶线；能清晰区分拍线与 16 槽细线，正确绘制品位数字（`0~24`）、持续步数横条以及 `PM` / `LR` / `/品位` 技巧标记。
- [ ] **5. 弦乐键盘与鼠标打谱体验**：支持鼠标点选格子与方向键 `↑↓←→` 移动高亮光标；支持 `0~24` 品位键盘输入（含 400ms 双位数如 `12` 品连输）及 `Delete/Backspace` 删除，输入时能调用 `previewStringNote` 试听。
- [ ] **6. 正统 5 线鼓谱渲染正确性**：按 `step = 2, 4, 6, 8, 10` 绘制 5 条谱线及最左侧鼓件提示名；按 `drumPieceStaffStep()` 在准确位置绘制镲片 `×` / 开镲 `⊗` 与鼓 `●`、同列简易竖直符干，以及重音 `>` / 轻音 `()` 标记。
- [ ] **7. 爵士鼓鼠标左右键交互**：左键点击对应线/间能准确增删对应 `DrumPiece`（踩镲行遵循工具栏当前闭镲/开镲模式）并调用 `previewDrumHit`；右键点击已有鼓点能在 `Normal / Accent / Ghost` 三档力度间循环切换。
- [ ] **8. 播放控制与红线自动滚屏**：空格键与播放/暂停/停止按钮正常响应；BPM（`40~240`）、拍号（`4/4`、`3/4`）、节拍器开关正常联动；播放时红色竖线随 `getPlayhead()` 平滑推进，超出可视区时 `QScrollArea` 自动横向跟滚。
- [ ] **9. 撤销/重做与小节增删**：`Ctrl/Cmd+Z` 与 `Ctrl/Cmd+Y` 快捷键及顶部按钮能触发 `undo()/redo()`，按钮启用/置灰状态与 `canUndo()/canRedo()` 实时一致；增删小节后画布总宽度自动刷新且不越界。
- [ ] **10. 本地界面配置持久化**：`UiPreferences` 能通过 C++ 文件流正常读写本地 `ui_config.cfg`，重启软件后能保留并快捷打开“最近打开的 `.json` 工程列表”。
