"""把 assets/photos 里的图片转成设备图库可显示的照片（466x466 RGB565）。

用法：
    1. 把照片（jpg/png 都行）丢进 assets/photos/
    2. python tools/make_photos.py
    3. python -m platformio run -t uploadfs
之后图库里就会显示这些照片；没有照片时界面显示"无照片"。
"""
import os
import sys

from PIL import Image

SIZE = 466
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "assets", "photos")
OUT = os.path.join(ROOT, "data", "photos")
MAX_PHOTOS = 8  # 与固件 photo_count/photos[] 容量一致

DIM_PERCENT = 78   # 照片比图标亮一点，但仍压暗以省电、护眼
LOW_CUT = 12


def convert(path: str, out_path: str) -> int:
    img = Image.open(path).convert("RGB")
    w, h = img.size
    side = min(w, h)
    img = img.crop(((w - side) // 2, (h - side) // 2, (w - side) // 2 + side,
                    (h - side) // 2 + side))
    img = img.resize((SIZE, SIZE), Image.LANCZOS)
    px = img.load()
    buf = bytearray(SIZE * SIZE * 2)
    i = 0
    dim = DIM_PERCENT / 100.0
    for y in range(SIZE):
        for x in range(SIZE):
            r, g, b = px[x, y]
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
    if not os.path.isdir(SRC):
        print(f"没有目录 {SRC}，先建一个并把照片放进去")
        return 1
    os.makedirs(OUT, exist_ok=True)
    files = sorted(
        f for f in os.listdir(SRC) if f.lower().endswith((".jpg", ".jpeg", ".png", ".webp")))
    if not files:
        print("assets/photos 里没有图片")
        return 1
    if len(files) > MAX_PHOTOS:
        print(f"警告：{len(files)} 张超过固件容量 {MAX_PHOTOS}，只转前 {MAX_PHOTOS} 张")
        files = files[:MAX_PHOTOS]
    for n, name in enumerate(files, start=1):
        size = convert(os.path.join(SRC, name), os.path.join(OUT, f"photo{n}.565"))
        print(f"photo{n}.565 <- {name}  ({size} bytes)")
    print(f"共 {len(files)} 张。现在执行 uploadfs 写入设备。")
    return 0


if __name__ == "__main__":
    sys.exit(main())
