# 怎么把 M5SW 烧进 M5Stack StopWatch

> **先读第 0 节。** 整个工程在开发机上**没有烧录验证过**（那台机器没有 ESP32 工具链），
> 所以第一次请务必先备份原厂固件；出问题能 5 分钟内恢复。

---

## 0. 先备份原厂固件（强烈建议，一次性）

> **这台手表的原厂固件已经备份好了**（2026-11-21 实测）：
>
> ```
> _backups\stopwatch-stock-20261121-081126.bin   16,777,216 bytes
> SHA256: BFB5EA51D783374353831CD01EB8EF23987133BEC06283409D6AD23652529C7C
> 回读校验: Verification successful (digest matched)
> ```
>
> 恢复命令在同目录的 `.txt` 里，或直接照抄：
>
> ```powershell
> OS\tools\bin\esptool\esptool.exe --chip esp32s3 -p <PORT> -b 921600 write-flash 0x0 _backups\stopwatch-stock-backup.bin
> ```
>
> 顺带读到的硬件实况：`ESP32-S3 (QFN56) rev v0.2 · Wi-Fi + BT5 LE · 240MHz · Embedded PSRAM 8MB`。
> 板载是八线 PSRAM，所以 `platformio.ini` 里的 `qio_opi` 是对的。
>
> 工程里**已经带了免安装的 esptool v5.6.0**（`OS\tools\bin\esptool\esptool.exe`，已用官方 release 的 SHA256 校验过），
> 所以不需要装 Python 也能备份/烧录。

**一条命令搞定**（脚本会自动找串口、读整片 flash、回读校验、并生成恢复说明）：

```powershell
cd "D:\M5 Stack StopWatch 开发项目\OS"
powershell -ExecutionPolicy Bypass -File .\tools\backup.ps1 -What Firmware
```

- 输出：`<工程根>\_backups\stopwatch-stock-<时间戳>.bin` + 同名 `.txt`（含 SHA256 与恢复命令）
- 认不出串口就显式指定：`-What Firmware -Port COM5`
- 想跳过回读校验（更快）：加 `-SkipVerify`
- 没有 esptool 时会打印安装方法再退出，不会乱写东西
- 同一脚本加 `-What Project` 可以打包工程源码（见第 8 节）

**手动做也可以**（脚本不可用时）：

```powershell
# 装 esptool（任选其一）
pip install esptool
# 或
pio pkg install -g -p platformio/tool-esptoolpy

# 找到串口后（见第 2 节），把整片 16MB flash 读出来
esptool.py --chip esp32s3 -p COM5 -b 921600 read_flash 0 0x1000000 stopwatch-stock-backup.bin
```

`stopwatch-stock-backup.bin` 请另存好（约 16MB，别放工程目录）。

恢复（第 7 节）：

```powershell
esptool.py --chip esp32s3 -p COM5 -b 921600 write_flash 0x0 stopwatch-stock-backup.bin
```

---

## 1. 装工具链

**方案 A：VS Code + PlatformIO（推荐，点按钮就行）**

1. 装 [VS Code](https://code.visualstudio.com/)；
2. 扩展市场搜 **PlatformIO IDE** 安装；
3. 打开本 `OS/` 文件夹（`File → Open Folder`），等右下角把平台/库装完（第一次约 300–600MB）。

**方案 B：命令行**

```powershell
pip install platformio
pio --version
```

> 需要 Python 3.8+。装完第一次 `pio run` 会自动下载 espressif32 平台 + M5Unified，需要联网。

---

## 2. 接电脑、认串口

1. 用**能传数据的 USB-C 线**（很多线只能充电，这是"插上没反应"最常见原因）；
2. 插到电脑，等 2–3 秒；
3. 查串口：

```powershell
pio device list
```

期望看到类似：

```
COM5
Hardware ID: USB VID:PID=303A:1001 SER=...  LOCATION=...
Description: USB 串行设备 (COM5)
```

- 看到 `VID:PID=303A` → 是 ESP32-S3 原生 USB，最省事；
- 什么都没看到 → 设备管理器里看有没有带感叹号的设备；M5 部分批次用 CH9102 转串口芯片，
  需要装 [CH9102 驱动](https://www.wch.cn/downloads/CH343SER_EXE.html)，装完重插。

---

## 3. 编译

```powershell
cd "D:\M5 Stack StopWatch 开发项目\OS"
pio run
```

> **你这台机器上没有系统 Python**（`python.exe` 是 0 字节的商店占位符），所以 `pip install platformio` 走不通。
> 用 **VS Code + PlatformIO IDE 扩展**最省事：扩展会自己装一个 Python 环境到
> `%USERPROFILE%\.platformio\penv`，不需要你另外装。装好后 VS Code 底部状态栏有 ✓(编译)、→(上传)、🔌(串口监视)。

第一次会比较久（下平台 + 编 M5Unified/M5GFX，约 300–600MB，取决于网络）。

成功时结尾是：

```
RAM:   [===       ]  ... 
Flash: [====      ]  ...
========================= [SUCCESS] Took xx.xx seconds ========================
```

产物（烧录需要的是前三个）：

```
.pio\build\stopwatch\bootloader.bin      -> 烧到 0x0
.pio\build\stopwatch\partitions.bin      -> 烧到 0x8000
.pio\build\stopwatch\firmware.bin        -> 烧到 0x10000   ← 应用本体
```

---

## 4. 烧录

### 方式 A：PlatformIO 上传（推荐，偏移/参数它自己管）

```powershell
pio run -t upload
```

### 方式 B：用工程自带的 esptool 手动烧（不需要 Python）

工程里已经放好了校验过的 `tools\bin\esptool\esptool.exe`（v5.6.0），脚本会拼好命令、写前查镜像、
写后回读校验：

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\flash.ps1            # 交互确认后写入
powershell -ExecutionPolicy Bypass -File .\tools\flash.ps1 -DryRun    # 只打印命令，不碰设备
```

它等价于：

```powershell
OS\tools\bin\esptool\esptool.exe --chip esp32s3 -p <PORT> -b 921600 write-flash `
  0x0 .pio\build\stopwatch\bootloader.bin `
  0x8000 .pio\build\stopwatch\partitions.bin `
  0x10000 .pio\build\stopwatch\firmware.bin
```

**为什么手动烧必须写三个文件**：设备启动时先读 `0x0` 的二级 bootloader，再读 `0x8000` 的分区表，
按分区表去 `0x10000` 找应用。只写应用、而分区表和本工程 `partitions.csv` 不一致时，
设备会读到错的分区布局（典型现象：能烧进去但启动即复位）。

其它开关：

```powershell
.\tools\flash.ps1 -Bin merged.bin -Offset 0x0     # 烧合并镜像（esptool merge-bin 的产物）
.\tools\flash.ps1 -SkipVerify                     # 跳过回读校验（更快）
.\tools\flash.ps1 -Erase -Yes                     # 先擦整片再写；没有原厂备份会被拒绝
```

**如果报 `Failed to connect to ESP32-S3: No serial data received`**，说明没进下载模式：

1. 保持 USB 连接；
2. **按住设备侧边的电源/功能键**（StopWatch 只有一个 Power 键）；
3. 同时短按一下复位（或直接拔插一次 USB），**按住约 2 秒再松手**；
4. 重新执行 `pio run -t upload`。

**手动烧（上传一直失败时的兜底）**：

```powershell
esptool.py --chip esp32s3 -p COM5 -b 921600 write_flash -z 0x10000 .pio\build\stopwatch\firmware.bin
```

> 偏移 `0x10000` 对应 `partitions.csv` 里 `app0` 的起始地址。改过分区表就要跟着改这里。

---

## 5. 看运行日志

```powershell
pio device monitor -b 115200
```

正常会看到：

```
[m5sw] ready
```

屏幕上应该出现表盘（大号时间 + 星期日期 + 秒针环）。
点「秒表」或「应用」进对应界面，左上角箭头返回。

退出监视：`Ctrl + ]`

---

## 6. 想把文件放进 LittleFS（可选）

工程默认不带资源文件（壁纸/照片都是程序化生成的），所以这步**现在不是必需的**。
以后往 `data/` 里放了 mp3/照片再执行：

```powershell
pio run -t uploadfs
```

---

## 7. 出问题怎么办

| 现象 | 原因 / 处理 |
|---|---|
| `Failed to connect` | 没进下载模式（见第 4 节）；换线/换 USB 口；降低速率 `-b 115200` |
| 编译报 M5Unified 找不到 StopWatch 板 | M5Unified/M5GFX 版本太旧。`pio pkg update`，或在 `platformio.ini` 里把版本改成最新 |
| 串口日志显示 PSRAM 0MB | `board_build.arduino.memory_type` 不对：把它从 `qio_opi` 改成 `qio_qspi` 再编一次 |
| 能烧进去但黑屏 | ① 先确认屏幕亮度（设置里拉亮）；② 把 `main.cpp` 里 `g_canvas.begin()` 的返回值打出来看；③ 单独跑 M5Unified 的示例确认库能点亮这块 AMOLED |
| 卡在启动 / 反复重启 | 打开 `env:stopwatch-debug`（`pio run -e stopwatch-debug -t upload`）看串口堆栈；多半是 PSRAM 分配失败 |
| app 太大放不下 | `partitions.csv` 里 `app0` 是 4MB，还差就把 `littlefs` 缩小、`app0` 加到 5–6MB |

恢复原厂：

```powershell
esptool.py --chip esp32s3 -p COM5 -b 921600 write_flash 0x0 stopwatch-stock-backup.bin
```

---

## 8. 改完代码只重编重烧

```powershell
pio run -t upload
```

想先在图上看效果（不用插表）：

```powershell
.\tools\build_host.ps1
# 截图输出到 build_host\shots\*.png
```

顺手备份一份工程（改动有风险之前建议跑一次）：

```powershell
powershell -ExecutionPolicy Bypass -File .\tools\backup.ps1 -What Project
```
