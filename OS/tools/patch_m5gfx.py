# -*- coding: utf-8 -*-
# patch_m5gfx.py - 构建前修正 M5GFX 的 StopWatch 面板初始化
#
# M5GFX 0.3.0 的 Panel_StopWatch::getInitCommands() 重写了基类命令表，缺了：
#   1. 0xFE 0x00 —— CO5300 的 bank/page 选择。没有它，后面的 0x3A(COLMOD) 等
#      全部写错页，面板停在错误像素格式，表现就是整屏彩色色带（已实测）。
#   2. 0x3A 0x55 —— Interface Pixel Format = RGB565（基类 Panel_CO5300 有，被覆盖丢了）。
#   3. 0x63 0xFF —— 参考 xiaozhi-esp32 与 esp_lcd_co5300 这块板的工作序列。
#
# 做法：把整个 list0 正则替换成一份干净、正确的命令表（幂等：替换目标带唯一标记，
# 已替换就不再动）。这样不手改 libdeps，pio pkg update 后也会自动重打。
import os
import re

Import("env")  # noqa: F821  (PlatformIO 注入)

NEW_LIST = (
    "        static constexpr uint8_t list0[] = {\n"
    "          0xFE, 1, 0x00, // m5sw: bank select (0=page0)\n"
    "          0x11, 0+CMD_INIT_DELAY, 150, // Sleep out\n"
    "          0x3A, 1, 0x55, // m5sw: COLMOD 16bit RGB565\n"
    "          0xC4, 1, 0x80,\n"
    # TE 保持 M5GFX 的默认值（开）。上一次改成关闭后画面出问题，
    # 已回退到用户确认过"颜色正常"的那版配置。  m5sw patch v2
    "          0x35, 1, 0x80,\n"
    "          0x44, 2, 0x01, 0xD2, // Tear Effect Line = 0x1D2 == 466\n"
    "          0x53, 1, 0x20,\n"
    "          0x63, 1, 0xFF, // m5sw\n"
    "          0x20, 0,\n"
    "          0x36, 1, 0,\n"
    "          0x51, 1, 0xA0,\n"
    "          0x29, 0,\n"
    "          0xff, 0xff // end\n"
    "        };"
)

# 用唯一的收尾标记做锚点，匹配到整块 list0 定义（跨行、非贪婪到第一个结尾）
LIST_RE = re.compile(
    r"static constexpr uint8_t list0\[\] = \{.*?0xff, 0xff // end\s*\};",
    re.DOTALL,
)


def _patch() -> None:
    libdeps = env.subst("$PROJECT_LIBDEPS_DIR")  # noqa: F821
    env_name = env.subst("$PIOENV")  # noqa: F821
    path = os.path.join(libdeps, env_name, "M5GFX", "src", "M5GFX.cpp")
    if not os.path.isfile(path):
        print("[m5sw] patch_m5gfx: skip (not found) " + path)
        return

    with open(path, "r", encoding="utf-8", errors="replace") as f:
        text = f.read()

    # 用"最新一版内容"的标记做幂等判断：只认旧标记会导致新改动被跳过
    # 版本标记：内容变了就把标记一起改，避免"上一版标记还在 → 新改动被跳过"
    if "m5sw patch v2" in text:
        print("[m5sw] patch_m5gfx: already patched")
        return

    text, n = LIST_RE.subn(lambda _m: NEW_LIST, text, count=1)
    if n == 0:
        print("[m5sw] patch_m5gfx: list0 anchor not found, skipping")
        return

    with open(path, "w", encoding="utf-8") as f:
        f.write(text)
    print("[m5sw] patch_m5gfx: replaced Panel_StopWatch list0 with corrected init (0xFE + COLMOD + 0x63)")


def _add_arduino_lib_includes() -> None:
    fw_dir = env.PioPlatform().get_package_dir("framework-arduinoespressif32")  # noqa: F821
    if not fw_dir:
        return
    libs = ("FS", "LittleFS", "Network", "WiFi", "SPI", "Wire", "BLE", "WebServer", "ESPmDNS")
    paths = []
    for lib in libs:
        p = os.path.join(fw_dir, "libraries", lib, "src").replace("\\", "/")
        if os.path.isdir(p):
            paths.append(p)
    if paths:
        env.Append(CPPPATH=paths)  # noqa: F821

    # Strip local user home path from __FILE__ macros inside compiled firmware binaries
    home = os.path.expanduser("~")
    if home:
        home_fwd = home.replace("\\", "/")
        home_bwd = home.replace("/", "\\")
        flags = [
            f"-fmacro-prefix-map={home_fwd}=/build",
            f"-fmacro-prefix-map={home_bwd}=/build",
            f"-ffile-prefix-map={home_fwd}=/build",
            f"-ffile-prefix-map={home_bwd}=/build",
        ]
        env.Append(CCFLAGS=flags)  # noqa: F821


_patch()
_add_arduino_lib_includes()
