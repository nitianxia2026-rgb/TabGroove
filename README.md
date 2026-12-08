# TabGroove：轻量级吉他六线谱与爵士鼓多轨编创及练琴系统

> 南京信息工程大学《面向对象程序设计实践》课程综合实训项目（2026–2027 学年第 1 学期）  
> **团队成员**：
> - **倪天夏（队长 / `nitianxia2026-rgb`，macOS）**：负责 **子系统 A**（核心乐谱模型、撤销命令栈、Karplus-Strong 弦乐物理建模 + 真鼓 `.wav` 采样混合音频引擎、效果器链、`.json` 工程存取、`.wav` 与 `.mid` 导出）
> - **刘翔宇（队员 / `yyyyyy0617`，Windows）**：负责 **子系统 B**（`Qt6::Widgets` 主窗口、轨道混音卡片面板、多态属性工具栏、6/4 线 TAB 与正统 5 线鼓谱自绘画布及键鼠交互、`UiPreferences` 最近文件配置持久化）

---

## 一、仓库文档与代码阅读索引（刘翔宇先看这里！）

无需通读所有底层声学推导，按下面顺序 5 分钟即可直接上手：

1. **对齐分工与进度**：[TabGroove_选题与分工同步文档.md](TabGroove_选题与分工同步文档.md)
2. **窗口草图、交互规范与验收表**：[TabGroove_项目工程蓝图与接口规范.md](TabGroove_项目工程蓝图与接口规范.md)
   - *刘翔宇必读章节*：**第二章（窗口草图与打谱交互）**、**第三章第 3 节（弦序 `0=1弦` 与鼓五线谱 `step` 坐标）**、**第四章（5 条红线与 10 项自测验收表）**。（关于物理建模公式与 MIDI 二进制章节可直接跳过）
3. **你唯一需要 `#include` 调用的两个接口头文件**：
   - [`include/DataTypes.h`](include/DataTypes.h)（所有只读曲谱快照结构、枚举、`drumPieceStaffStep()` 工具函数）
   - [`include/TabGrooveFacade.h`](include/TabGrooveFacade.h)（增删改音符、播放控制、撤销重做、打开保存导出全部调这个类）
4. **已为你搭好的可运行 UI 起始骨架（`src/ui/`）**：
   - 仓库已内置可交互的 **Day 1 假数据引擎（`src/core/TabGrooveFacade.cpp`）** 和 **已可弹窗跑通的多态 UI 骨架（`src/ui/`）**！你克隆仓库点运行就能立刻看到 Demo 曲谱的 6 线吉他谱、5 线鼓谱和移动的红色播放头，完全不用等队长写完音频引擎即可独立开发完全部界面功能。

---

## 二、Windows 环境安装与首次运行指南（刘翔宇 4 步避坑版）

### 第 1 步：挂高校镜像飞速安装 Qt 6（避免官网 0KB/s 卡死与 40GB 爆盘）
1. 前往 Qt 官网下载在线安装器 `qt-online-installer-windows-x64-*.exe`（需免费注册一个个人开源 Qt 账号，登录时勾选底部的个人开源协议）。
2. **不要直接双击安装器**！在下载文件夹空白处右键打开终端（PowerShell / CMD），挂南大或清华镜像启动：
   ```powershell
   .\qt-online-installer-windows-x64-4.8.1.exe --mirror https://mirrors.nju.edu.cn/qt
   # 备选清华镜像: --mirror https://mirrors.tuna.tsinghua.edu.cn/qt
   ```
3. 安装路径**严禁包含中文或空格**（例如填 `D:\Qt` 或 `C:\Qt`），安装模式选 **Custom Installation（自定义安装）**。
4. **组件只勾选以下两处（总大小仅约 2GB）**：
   - 展开 `Qt` → `Qt 6.8.x`（或 `6.5.3 LTS`）：**仅勾选 `MinGW 64-bit` 一项**（不要勾 Android / MSVC / Sources / Debug Files）；
   - 展开 `Developer and Designer Tools`：确认默认勾有 **`Qt Creator`**、**`MinGW 64-bit` 编译器**、**`CMake`**、**`Ninja`**。

### 第 2 步：克隆仓库并用 Qt Creator 一键运行
```powershell
git clone https://github.com/nitianxia2026-rgb/TabGroove.git
```
1. 打开 **Qt Creator** → 点击 **Open Project（打开项目）** → 选中仓库根目录下的 **`CMakeLists.txt`**。
2. 勾选 `Desktop Qt 6.x.x MinGW 64-bit` 套件 → 点击 **Configure Project**。
3. 点击左下角 **绿色三角形运行按钮**（构建目标选 `TabGroove`），弹出带有吉他六线谱与爵士鼓五线谱的窗口即代表环境 100% 配置成功！

### macOS 环境（队长倪天夏）
```bash
# 确保系统日期时间为自动网络时间后安装 CMake 与 Qt 6
brew install cmake qt

# 配置并编译（同时编译 engine_cli_test 与 TabGroove 桌面窗口）
cmake -B build
cmake --build build -j

# 运行核心契约命令行自测 / 启动桌面软件
./build/engine_cli_test
./build/TabGroove
```

---

## 三、【最高优先级】团队必须严守的 6 条 P0 开发死线

1. **【P0-1 契约头文件禁改令】严禁私自在本地修改 `include/DataTypes.h` 和 `include/TabGrooveFacade.h`！**
   - 一旦私改枚举名或函数参数，合体替换真引擎时必出严重编译冲突。确需增改接口必须先微信同步，由队长统一修改推送。
2. **【P0-2 评分与打包死线】严禁使用 `.ui` 拖拽设计器文件，必须用纯 C++ 保留并完善多态类结构！**
   - 课程考核要求人均有效 C++ 代码 ≥ 350 行（目标 800+ 行）、源码包仅打包 `.h/.hpp + .cpp`，且个人报告需重点写自己负责的派生类与多态。请沿着 `src/ui/` 中已立好的 `ScoreCanvasWidget`（派生 `TabCanvasWidget` / `DrumStaffCanvasWidget`）与 `TrackToolBarWidget`（派生 `StringToolBarWidget` / `DrumToolBarWidget`）两套多态 + `UiPreferences` 文件读写类继续完善（如拆分 `TransportBar`、`TrackSidebar` 等新 `.h/.cpp`，记得同步加进 `CMakeLists.txt` 的 `TABGROOVE_UI_SOURCES` 列表）。
3. **【P0-3 中文编码与路径死线】源码一律保存为 `UTF-8 无 BOM`，字符串跨边界一律走 UTF-8！**
   - Qt 向 `TabGrooveFacade` 传路径/名称**必须用 `qstr.toUtf8().toStdString()`**（严禁用 `toLocal8Bit()`，否则 Windows 中文路径必报错乱码）；显示 `std::string` 到界面**必须用 `QString::fromUtf8(str.c_str())`**。
4. **【P0-4 谱线坐标系死线】弦乐 `stringIdx = 0` 永远画在最顶上一根线（第 1 弦高音弦）！**
   - 5 线鼓谱纵坐标严格调用 `drumPieceStaffStep(piece)`，绝不另起一套编号。
5. **【P0-5 目录隔离与 Git 卫生死线】严格分目录开发，本地编译不报错再 push，绝不上传 `build/`！**
   - **队长（A）**只改 `src/core/`、`src/audio/`、`src/io/`、`tests/`；**队员（B）**只改 `src/ui/`、`src/app/`（以及在 `CMakeLists.txt` 的 `TABGROOVE_UI_SOURCES` 中登记自己新增的 UI `.h/.cpp`）。
6. **【P0-6 学术诚信与 AI 报告留痕死线】严禁抄袭现成项目（抄袭全组 0 分），随手记录 AI 辅助点！**
   - 每个人交的课程报告末尾**「附2：AI使用报告」为强制必填项**。平时用 AI 查了哪个 Qt API 或排了什么错，随手记两行“用于什么环节解决什么具体问题、哪些核心逻辑是自己独立编写的”，写报告时直接可用。

---

## 四、Qt 核心 API 极简速查（写完整个 UI 只需这 7 个类）

- **窗口与布局**：`QMainWindow`、`QWidget`、`QHBoxLayout / QVBoxLayout`、`QScrollArea`、`QStackedWidget`
- **常用控件**：`QPushButton`、`QSlider`、`QSpinBox`、`QComboBox`、`QLabel`
- **自绘画谱**：重写 `paintEvent`，使用 `QPainter` 的 `drawLine`、`drawRect`、`drawEllipse`、`drawText`
- **键鼠事件**：重写 `mousePressEvent`（区分 `Qt::LeftButton / Qt::RightButton`）与 `keyPressEvent`（注意：任何需要收键盘事件的自定义控件必须在构造函数调 `setFocusPolicy(Qt::StrongFocus);`）
- **定时器**：`QTimer`（① 30ms 轮询 `facade.getPlayhead()` 刷红线；② 400ms 判定 `10~24` 双位数品位连输）
- **系统对话框**：`QFileDialog`、`QMessageBox`

---

## 五、日常 4 步极简 Git 协作流程

```bash
# 1. 每天写代码前，先把远端最新代码拉下来
git pull

# 2. 在自己的目录 (src/ui/) 下写代码，并在 Qt Creator 点运行确认【编译通过且不闪退】

# 3. 查看改动并提交（用 git status 确认没有把 build/ 目录加进去）
git status
git add src/ui/ src/app/ CMakeLists.txt
git commit -m "ui: 完善轨道混音卡片与双位数品位键盘输入"

# 4. 推送到 GitHub
git push
```

---

## 六、子系统 B（刘翔宇）交接前 10 项自测打勾清单

完整开发细节见 [TabGroove_项目工程蓝图与接口规范.md](TabGroove_项目工程蓝图与接口规范.md) 第四章，交接前逐条自测通过即可无缝合体：

1. [ ] 新建、打开/保存 `.json`、加载两首 Demo、导出 `.wav`/`.mid` 弹窗（含中文路径）与错误提示正常
2. [ ] 左侧切换吉他(6弦)/贝斯(4弦)/爵士鼓(5线谱)时，中央画布与顶部专属工具栏自动多态切换
3. [ ] 左侧轨道卡片支持增删轨道（剩 1 轨防呆）、**音量滑块、`M` 静音、`S` 独奏、`OD / DLY / LPF` 三个效果器开关按钮**及状态高亮
4. [ ] 弦乐画布顶线固定为 1 弦（`stringIdx=0`），正确渲染品位数字、持续格横条、`PM / LR / /滑音` 标记与拍线
5. [ ] 弦乐画布支持鼠标选格、`↑↓←→` 移动光标、**`0~24` 品位输入（含 400ms 双位数如 `12` 品连输）**、`Del/Backspace` 删除与单音试听触发
6. [ ] 5 线鼓谱画布正确绘制 5 条谱线、左侧鼓件引导名、`● / × / ⊗` 符头、同列符干及重音 `>` / 轻音 `()` 标记
7. [ ] 5 线鼓谱支持左键按吸附行增删鼓点（联动踩镲开/闭模式与单音试听）、右键循环切换三档力度
8. [ ] 顶部支持空格播放/暂停、停止、BPM（40–240）、**拍号（4/4 与 3/4）切换**、**节拍器开关**，播放红线平滑推进且自动横向滚屏
9. [ ] `Ctrl/Cmd+Z` 与 `Ctrl/Cmd+Y` 撤销/重做及按钮置灰状态同步，增删小节后画布总宽度实时刷新不越界
10. [ ] `UiPreferences` 正常读写 `ui_config.cfg`，菜单/界面可展示并一键打开“最近打开的 `.json` 工程”
