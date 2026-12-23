"""把 assets/icons/src 里的全屏图标转成设备可直接推屏的 RGB565 原始数据。

用法：python tools/make_icons.py
输出：data/icons/<name>.565   （466x466，小端 RGB565，行优先）
"""
import os
import sys

from PIL import Image

SIZE = 466  # 与 UI 画布一致（glass::kScreenSize）
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "assets", "icons", "src")
OUT = os.path.join(ROOT, "data", "icons")

# 逐图缩放：源图构图差异极大（黑底小 logo / 铺满整幅 / 白底 / 棋格），
# 用一张表把每个图标的内容统一到"约占画布 72%"的视觉大小。
ICON_SCALE = {
    "clock": 1.62,
    "timer": 1.00,
    "wifi": 1.06,
    "bluetooth": 1.02,
    "gallery": 1.00,
    "music": 1.22,
    "browser": 1.16,
    "settings": 1.10,
}
# 只对这两张做"去背景"：白底（秒表）与棋格底（相册）。
# 采用"从边缘泛洪"的算法，只清除与画面边缘连通的背景，图标内部的高光白不会被吃掉。
ICON_BG = {
    "timer": "white",
    "gallery": "checker",
}
NAMES = ["clock", "timer", "wifi", "bluetooth", "gallery", "music", "browser", "settings"]

# AMOLED 上整屏高亮图太刺眼、也更耗电，统一压暗。
# DIM=62% 保留质感但明显降低发光量；LOW_CUT 把极暗像素归零，让黑是真黑（像素关闭）。
DIM_PERCENT = 62
LOW_CUT = 24


def convert(path: str, out_path: str) -> int:
    # 转换方式（保持最简、最可靠）：
    #   居中裁成正方形 -> 铺满 466 画布 -> 压暗
    # 不做"去背景/裁边/统一缩放"：那套处理对"白底/棋格底/整幅艺术图"三种来源都会翻车
    # （曾经把银色秒表吃成碎片、把棋格图放大成局部）。
    img = Image.open(path).convert("RGB")
    w, h = img.size
    side = min(w, h)
    img = img.crop(((w - side) // 2, (h - side) // 2, (w - side) // 2 + side,
                    (h - side) // 2 + side))
    # 仅这两张需要去背景（白底 / 棋格底）；只清除与边缘连通的背景，保留图标内部
    img = img.convert("RGBA")
    name_key = os.path.splitext(os.path.basename(path))[0]
    bg_mode = ICON_BG.get(name_key)
    if bg_mode:
        from collections import deque
        W, H = img.size
        pxa = img.load()

        def is_bg(x, y):
            r, g, b, _ = pxa[x, y]
            if bg_mode == "white":
                return r > 232 and g > 232 and b > 232
            mx, mn = max(r, g, b), min(r, g, b)
            return (mx - mn) <= 16 and mx > 170

        seen = bytearray(W * H)
        dq = deque()
        for x in range(W):
            for y in (0, H - 1):
                if is_bg(x, y) and not seen[y * W + x]:
                    seen[y * W + x] = 1
                    dq.append((x, y))
        for y in range(H):
            for x in (0, W - 1):
                if is_bg(x, y) and not seen[y * W + x]:
                    seen[y * W + x] = 1
                    dq.append((x, y))
        while dq:
            x, y = dq.popleft()
            pxa[x, y] = (0, 0, 0, 0)
            for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if 0 <= nx < W and 0 <= ny < H and not seen[ny * W + nx] and is_bg(nx, ny):
                    seen[ny * W + nx] = 1
                    dq.append((nx, ny))
        flat = Image.new("RGB", (W, H), (0, 0, 0))
        flat.paste(img, (0, 0), img)
        img = flat
    img = img.resize((SIZE, SIZE), Image.LANCZOS)
    # 按逐图系数缩放（以中心为基准），让所有图标的视觉大小一致
    k = ICON_SCALE.get(os.path.splitext(os.path.basename(path))[0], 1.0)
    if abs(k - 1.0) > 0.01:
        side2 = int(SIZE * k)
        scaled = img.resize((side2, side2), Image.LANCZOS)
        canvas = Image.new("RGB", (SIZE, SIZE), (0, 0, 0))
        off = (side2 - SIZE) // 2
        canvas.paste(scaled.crop((off, off, off + SIZE, off + SIZE)), (0, 0))
        img = canvas
    # 自动统一"内容占比"：先量出图标内容的边界框，再缩放到画布的 72% 并居中。
    # 这样不管源图里 logo 是大是小，最终视觉大小都一致（手工系数表靠不住）。
    gray = img.convert("L")
    box = gray.point(lambda v: 255 if v > 24 else 0).getbbox()
    if box:
        bw = box[2] - box[0]
        bh = box[3] - box[1]
        content = max(bw, bh)
        if content > 8:
            target = int(SIZE * 0.72)
            k = target / float(content)
            side2 = max(1, int(round(SIZE * k)))
            scaled = img.resize((side2, side2), Image.LANCZOS)
            # 内容中心对齐画布中心
            ccx = int((box[0] + box[2]) / 2 * k)
            ccy = int((box[1] + box[3]) / 2 * k)
            canvas = Image.new("RGB", (SIZE, SIZE), (0, 0, 0))
            canvas.paste(scaled, (SIZE // 2 - ccx, SIZE // 2 - ccy))
            img = canvas
    px = img.load()
    buf = bytearray(SIZE * SIZE * 2)
    i = 0
    dim = DIM_PERCENT / 100.0
    for y in range(SIZE):
        for x in range(SIZE):
            r, g, b = px[x, y][:3]
            r = int(r * dim)
            g = int(g * dim)
            b = int(b * dim)
            if r < LOW_CUT and g < LOW_CUT and b < LOW_CUT:
                r = g = b = 0
            v = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
            buf[i] = v & 0xFF
            buf[i + 1] = (v >> 8) & 0xFF
            i += 2
    with open(out_path, "wb") as f:
        f.write(buf)
    return len(buf)


def main() -> int:
    os.makedirs(OUT, exist_ok=True)
    total = 0
    for name in NAMES:
        src = os.path.join(SRC, name + ".jpg")
        if not os.path.exists(src):
            src = os.path.join(SRC, name + ".png")
        if not os.path.exists(src):
            print(f"skip {name}: no source")
            continue
        n = convert(src, os.path.join(OUT, name + ".565"))
        total += n
        print(f"{name:10s} -> {n} bytes")
    print(f"total {total} bytes ({total/1024/1024:.2f} MB)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
