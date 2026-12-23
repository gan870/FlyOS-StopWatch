# M5SW — Google 风格 OS for M5Stack StopWatch

给 **M5Stack StopWatch (C152)** 写的整套界面系统：Google Material You（Pixel 深色）纯色扁平风格、简中/繁中/EN 三语、
时钟与秒表、Wi-Fi、蓝牙、图库、音乐、浏览器。

- **屏幕**：1.75" 圆形 AMOLED，466×466，CO5300 (QSPI)
- **主控**：ESP32-S3，16MB flash / 8MB OPI PSRAM
- **触摸**：CST820B　**音频**：ES8311 + PA　**RTC**：RX8130CE　**电源/IO**：M5PM1 + M5IOE1

烧录步骤见 [FLASHING.md](FLASHING.md)。

---

## 1. 现在有什么

| 功能 | 状态 |
|---|---|
| 表盘：数字时间 + 星期/日期 + 秒针环 + 电量/网络状态胶囊 | 界面已验证 |
| 启动器：7 个应用绕圆环排列，点空白回表盘 | 界面+导航已验证 |
| 时钟：模拟表盘 + 数字时间 + **秒表**（开始/停止、计次、归零） | 界面已验证 |
| Wi-Fi：扫描列表（信号强度/加密/已保存）、连接、IP 显示 | 界面已验证；连接逻辑走 Arduino WiFi |
| 蓝牙：开关、扫描 BLE 设备、已配对列表 | 界面已验证；扫描走 BLEDevice |
| 图库：2×2 网格 + 全屏查看（程序化图形，可替换为真实照片） | 界面已验证 |
| 音乐：歌曲/进度/播放暂停/上一首下一首/音量 | 界面已验证；**解码需可选库**（见 §6） |
| 浏览器：地址栏 + 正文抽取渲染（HTML→文本行），刷新/主页 | 抽取器有单元测试；请求走 HTTPClient |
| 设置：语言切换（简/繁/EN）、亮度滑杆、壁纸、版本 | 界面+交互已验证 |
| 三语 | 全部文案一张表，缺一条测试就红 |

## 2. 目录

```
OS/
├─ platformio.ini          # esp32s3 / 16MB / OPI PSRAM / 分区表
├─ partitions.csv          # 4MB app + ~12MB LittleFS
├─ src/
│  ├─ main.cpp             # 固件入口：刷新快照 → 画离屏 → 推屏
│  ├─ core/                # 与平台无关，PC 上可编译可测
│  │  ├─ i18n.hpp/.cpp     # 三语表（X-Macro 单一数据源）+ 零分配格式化
│  │  ├─ glass.hpp/.cpp    # 圆屏几何 / 可分离盒式模糊 / 预乘 alpha
│  │  ├─ raster.hpp        # 形状光栅化（SDF 抗锯齿），设备与宿主共用
│  │  ├─ canvas.hpp        # 渲染抽象（Canvas / Color / Backdrop）
│  │  ├─ font.hpp/.cpp     # 位图字形排版
│  │  ├─ glyphs.hpp        # 生成物：4bpp 字形图集（简繁英共用一张）
│  │  └─ html_text.hpp/.cpp# HTML → 文本行（浏览器正文）
│  ├─ ui/                  # 界面（只认 Canvas，不认硬件）
│  │  ├─ theme.hpp         # 颜色/圆角/间距令牌
│  │  ├─ state.hpp         # Snapshot（数据）+ Action（指令）
│  │  ├─ widgets.hpp/.cpp  # 玻璃面板、图标、胶囊、滑杆、环
│  │  ├─ screens.hpp/.cpp  # 9 个屏幕
│  │  └─ shell.hpp/.cpp    # 屏幕栈与动作分发
│  └─ hal/                 # 设备侧
│     ├─ display.hpp/.cpp  # M5GFX 565 sprite 后端 + 模糊背板
│     └─ device.hpp/.cpp   # Wi-Fi / BLE / RTC / 音频 / 设置持久化
├─ host/                   # 只在 PC 上跑：渲染验收 + 单元测试
│  ├─ canvas_rgba.hpp/.cpp # 8888 内存位图后端（BMP 输出）
│  ├─ render_main.cpp      # 把 9 个屏幕渲成图
│  ├─ font_probe.cpp       # 字体样张
│  └─ tests.cpp            # 193 项断言
└─ tools/
   ├─ make_glyphs.cpp      # 字形图集生成器（Win32 GDI）
   ├─ build_host.ps1       # 一键编译宿主端（单测 + 截图）
   ├─ backup.ps1           # 备份：原厂固件（USB 整片 flash）/ 工程源码 zip
   └─ flash.ps1            # 烧录：调自带 esptool 写 bootloader/分区表/应用，带校验
```

## 3. 交互与风格（当前实现）

界面从"液态玻璃"改成了 **Material You 纯色扁平**：不透明 surface + tonal 卡片 + 大圆角 +
Google 蓝强调色，没有模糊/渐变/高光。同时省掉了 1.3MB 的 PSRAM 模糊缓冲。

| 操作 | 行为 |
|---|---|
| 主界面 | 只有一个超大时间（Hero 104px） |
| 左右滑动 | 在 Home → 时钟 → Wi-Fi → 蓝牙 → 图库 → 音乐 → 浏览器 → 设置 之间循环切换 |
| 从顶部下拉 | 拉出控制中心：Wi-Fi / 蓝牙开关、语言切换、亮度、同步时间 |
| 向上滑动 | 收起控制中心 |

**防烧屏（AMOLED 必须有）三层**：
1. **像素漂移**：整帧在面板上每 60 秒换一个位置（x 只取偶数，QSPI 按 2 像素写），静态大时钟不会烧死固定像素；
2. **闲置变暗**：20 秒无触摸降到 35% 亮度；
3. **自动熄屏**：60 秒无触摸亮度归零（AMOLED 全黑 = 完全不发光），任何触摸立刻唤醒。

**联网对时**：Wi-Fi 连上即请求 NTP（阿里云 → pool.ntp.org → Cloudflare），此后每 10 分钟校一次，
并每 60 秒把时间写回 RX8130CE，断电后时间不丢。

## 4. 三个关键设计取舍

**① 不引 LVGL。** 这台机器只有圆屏 + 9 个屏幕，引一个通用控件库要付出：字号/主题两套语言、
CJK 字库、内存与构建时间。这里自绘一层 `Canvas`（约 120 行抽象），
换来的是**同一份界面代码能在 PC 上渲染成 PNG**——界面能不能看，不靠嘴说。

**② 中文用"按需字形图集"，不装 12MB 字体。** `tools/make_glyphs.cpp` 从 `i18n.hpp`
里抽出用到的全部字符（282 个码位），用 GDI 的 `GetGlyphOutline(GGO_GRAY8_BITMAP)`
抓 0–64 级灰度抗锯齿位图 + 字形度量，压成 4bpp 图集塞进 `.rodata`（642KB 源码、约 147KB 数据）。
零 RAM、零解码、零文件依赖，开机就有字。

**③ 渲染后端是按"数据类型"交代像素格式的，这点很坑。** `pushImage(x,y,w,h,const T*)`
会用**类型**决定源格式：传 `uint16_t*` 会被当成 `rgb565_2Byte`（位序与原生 uint16 不同），
传 `lgfx::rgb565_t*` 才是原生 565。之前整屏彩色色带就是类型没交代清楚。
另外这块板的 CO5300 初始化表被库覆盖时丢了 `0x3A`(COLMOD)，所以 `tools/patch_m5gfx.py`
会在构建前幂等地补上 bank-select + COLMOD + 0x63。

## 4. 本地验收（已验证）

需要任意 C++17 编译器（g++ / clang++ / zig 都行）：

```powershell
cd OS
powershell -ExecutionPolicy Bypass -File .\tools\build_host.ps1
# 编译并运行单测 + 渲染 10 张截图到 build_host/shots
```

> Windows 默认执行策略可能是 `Restricted`，直接 `.\tools\build_host.ps1` 会被拦；
> 用上面的 `-ExecutionPolicy Bypass`，或先 `Set-ExecutionPolicy -Scope Process RemoteSigned`。
> 脚本会自动找 g++/clang++/zig（也认 `-Compiler <路径>`）。

已验证内容：

- `dotnet`/系统无依赖，`zig c++ -std=c++17 -Wall -Wextra` **零警告**编译通过；
- **193 项断言全绿**：三语表完整性、UTF-8 字节长度、BCP-47 判定（`zh-TW`→繁体）、
  格式化与截断、圆屏弦宽/内接判定、模糊与暴力 2D 平均逐通道偏差 ≤2、
  预乘合成数值、HTML 取文（`<script>/<style>/<title>` 不外漏、实体解码、截断）、
  以及**导航**：点启动器第 i 个图标必须进对第 i 个屏、返回栈、按钮→Action。
- 9 个屏幕 + 1 个全屏态渲染成 466×466 PNG，逐张肉眼验收（贴图在 `build_host/shots/`）。

## 5. 尚未验证的部分（说清楚）

这台开发机**没有 PlatformIO / ESP-IDF 工具链**，所以 `src/hal/` 与 `main.cpp`
只经过代码审查，**没有编译过、更没有上过真机**。具体风险点：

已确认的硬件事实（由 esptool 与真机通信读出，不是猜的）：

```
Chip type:  ESP32-S3 (QFN56) (revision v0.2)
Features:   Wi-Fi, BT 5 (LE), Dual Core + LP Core, 240MHz, Embedded PSRAM 8MB (AP_3v3)
USB mode:   USB-Serial/JTAG
MAC:        XX:XX:XX:XX:XX:XX
原厂固件 SHA256: BFB5EA51D783374353831CD01EB8EF23987133BEC06283409D6AD23652529C7C
```

→ 板载八线 PSRAM，`platformio.ini` 的 `qio_opi` 与此一致；`VID_303A` 走的是原生 USB-Serial/JTAG。

- `platformio.ini` 的板级定义（`board = esp32s3box`，决定 flash 大小/分区/f_cpu）是否完全匹配；
  内存模式已确认（见上），flash 16MB 也已确认（整片可读 16777216 字节）；
- RX8130CE 的寄存器解释（0x10–0x16、24h 模式）——读不出合理值时会**自动回退到系统时间**，
  所以最坏情况是"RTC 不工作但时间正确"；
- ES8311 走 M5Unified 的 Speaker 接口，音乐目前是"界面 + 进度"，真正出声需要 §6；
- BLE 配对是简化实现（只记录，不建 GATT 连接）。

编译或烧录报错把日志发我，按日志改。

## 6. 让音乐真的出声（可选）

默认不带解码库，音乐屏是"界面 + 进度 + 提示音"。要放 MP3：

1. 在 `platformio.ini` 里取消注释 `schreibfaul1/ESP32-audioI2S`；
2. 把 mp3 放进 `data/music/`，执行 `pio run -t uploadfs`；
3. 在 `Device::perform` 的 `MusicToggle` 分支里接 `Audio::connecttoFS()`。

（`data/` 目录现在是空的，所以 `uploadfs` 不是必需步骤。）

## 7. 已知限制

- 图库是**程序化图形**（设备没相机、没 SD 卡）。要真实照片：放进 `data/photos/*.jpg`，
  用 `JPEGDEC`/`TJpg_Decoder` 解码后替换 `draw_photo`。
- 浏览器只做"取文本"，不做排版；只发 `http://`（`https` 用 `setInsecure()`，不校验证书）。
- 秒表精度取决于主循环刷新率（表盘 5fps、应用 25fps）；计时本身用 `millis()` 累加，不丢精度。
