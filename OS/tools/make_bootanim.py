"""把开机动画视频转成设备可直接播放的 RGB565 帧序列。

设备不能解码 MP4，所以在这里离线转好：
    每帧 233x233（显示时 2 倍放样铺满 466），RGB565 小端，行优先。
输出 data/boot/f000.565, f001.565 ...

用法： python tools/make_bootanim.py <video.mp4> [fps] [max_frames]
"""
import os
import subprocess
import sys
import tempfile

from PIL import Image

OUT_SIZE = 233          # 设备端按 2x 放大到 466
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "data", "boot")
DIM_PERCENT = 88        # 开机动画略压暗，避免全屏高亮刺眼
LOW_CUT = 10


def ffmpeg_exe() -> str:
    import imageio_ffmpeg
    return imageio_ffmpeg.get_ffmpeg_exe()


def main() -> int:
    if len(sys.argv) < 2:
        print("用法: python tools/make_bootanim.py <video> [fps] [max_frames]")
        return 1
    video = sys.argv[1]
    fps = int(sys.argv[2]) if len(sys.argv) > 2 else 12
    max_frames = int(sys.argv[3]) if len(sys.argv) > 3 else 48

    if not os.path.exists(video):
        print(f"找不到视频: {video}")
        return 1
    os.makedirs(OUT, exist_ok=True)
    for f in os.listdir(OUT):
        if f.endswith(".565"):
            os.remove(os.path.join(OUT, f))

    with tempfile.TemporaryDirectory() as td:
        pattern = os.path.join(td, "f%04d.png")
        cmd = [
            ffmpeg_exe(), "-y", "-i", video,
            # 铺满而不是留黑边：先按"放大到覆盖"缩放，再居中裁切到正方形
            "-vf", f"fps={fps},scale={OUT_SIZE}:{OUT_SIZE}:force_original_aspect_ratio=increase,"
                   f"crop={OUT_SIZE}:{OUT_SIZE}",
            "-frames:v", str(max_frames), pattern,
        ]
        r = subprocess.run(cmd, capture_output=True)
        if r.returncode != 0:
            print("ffmpeg 失败:", r.stderr.decode("utf-8", "replace")[-800:])
            return 1

        files = sorted(x for x in os.listdir(td) if x.endswith(".png"))
        total = 0
        dim = DIM_PERCENT / 100.0
        for i, name in enumerate(files):
            img = Image.open(os.path.join(td, name)).convert("RGB")
            px = img.load()
            buf = bytearray(OUT_SIZE * OUT_SIZE * 2)
            k = 0
            for y in range(OUT_SIZE):
                for x in range(OUT_SIZE):
                    rr, gg, bb = px[x, y]
                    rr = int(rr * dim)
                    gg = int(gg * dim)
                    bb = int(bb * dim)
                    if rr < LOW_CUT and gg < LOW_CUT and bb < LOW_CUT:
                        rr = gg = bb = 0
                    v = ((rr & 0xF8) << 8) | ((gg & 0xFC) << 3) | (bb >> 3)
                    buf[k] = v & 0xFF
                    buf[k + 1] = (v >> 8) & 0xFF
                    k += 2
            path = os.path.join(OUT, f"f{i:03d}.565")
            with open(path, "wb") as fh:
                fh.write(buf)
            total += len(buf)
        print(f"帧数 {len(files)}，每帧 {OUT_SIZE*OUT_SIZE*2} 字节，合计 {total/1024/1024:.2f} MB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
