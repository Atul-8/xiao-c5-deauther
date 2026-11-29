"""把 test/host/out 下的 PPM 批量转成 PNG（Pillow）。

用法： python esp32-c5/test/host/ppm2png.py <out_dir>
没有安装 Pillow 时以退出码 1 结束，调用脚本会保留 PPM。
"""
import glob
import os
import sys


def main():
    if len(sys.argv) < 2:
        print("usage: ppm2png.py <dir>")
        return 2
    out = sys.argv[1]
    try:
        from PIL import Image
    except Exception:
        return 1
    n = 0
    for ppm in sorted(glob.glob(os.path.join(out, "*.ppm"))):
        png = os.path.splitext(ppm)[0] + ".png"
        Image.open(ppm).save(png)
        n += 1
    print("  converted %d ppm -> png" % n)
    return 0


if __name__ == "__main__":
    sys.exit(main())