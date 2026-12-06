#!/usr/bin/env python3
"""把固件存在 flash 里的调试图截取回主机并转成 PNG。

前置：先用 scripts/debug/snap.py 发若干次 snap（固件 DBG_SNAP=1），再运行本脚本。

用法：
    python3 scripts/debug/fetch_snaps.py /dev/cu.usbmodem1101
    python3 scripts/debug/fetch_snaps.py /dev/cu.usbmodem1101 -n 3 -o shots
    python3 scripts/debug/fetch_snaps.py /dev/cu.usbmodem1101 --keep-raw

布局（与 firmware/common/motonav.ino 的 snapSave 对应）：
    分区起始 0x610000，每帧占 438272 字节（4KB 对齐槽位），
    槽内前 466*466*2 = 434312 字节有效，RGB565 小端。
依赖 esptool：pip install esptool
"""
import argparse
import pathlib
import subprocess
import sys

from PIL import Image

PART_START = 0x610000
WIDTH = 466
HEIGHT = 466
FRAME_BYTES = WIDTH * HEIGHT * 2
SLOT_BYTES = (FRAME_BYTES + 4095) & ~4095


def read_flash(port: str, addr: int, size: int, baud: int) -> bytes:
    out = pathlib.Path("/tmp/.snapread.bin")
    cmd = [sys.executable, "-m", "esptool", "--port", port, "--baud", str(baud),
           "read_flash", hex(addr), str(size), str(out)]
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    data = out.read_bytes()
    out.unlink(missing_ok=True)
    return data


def to_png(raw: bytes, path: pathlib.Path) -> None:
    img = Image.new("RGB", (WIDTH, HEIGHT))
    px = []
    for i in range(0, FRAME_BYTES, 2):
        v = (raw[i + 1] << 8) | raw[i]          # 帧缓冲是 16 位小端
        px.append((((v >> 11) & 0x1F) * 255 // 31,
                   ((v >> 5) & 0x3F) * 255 // 63,
                   (v & 0x1F) * 255 // 31))
    img.putdata(px)
    img.save(path)


def main() -> None:
    ap = argparse.ArgumentParser(description="读回 flash 中的调试截图并转 PNG")
    ap.add_argument("port")
    ap.add_argument("-n", "--count", type=int, default=1, help="帧数，默认 1")
    ap.add_argument("-o", "--outdir", default="shots")
    ap.add_argument("--baud", type=int, default=921600)
    ap.add_argument("--keep-raw", action="store_true", help="额外保留原始 .bin")
    args = ap.parse_args()

    outdir = pathlib.Path(args.outdir)
    outdir.mkdir(parents=True, exist_ok=True)

    total = args.count * SLOT_BYTES
    print(f"read 0x{PART_START:x} {total} bytes ({args.count} x {SLOT_BYTES})")
    data = read_flash(args.port, PART_START, total, args.baud)

    for i in range(args.count):
        raw = data[i * SLOT_BYTES: i * SLOT_BYTES + FRAME_BYTES]
        png = outdir / f"snap{i}.png"
        to_png(raw, png)
        if args.keep_raw:
            (outdir / f"snap{i}.bin").write_bytes(raw)
        print(png)


if __name__ == "__main__":
    main()
