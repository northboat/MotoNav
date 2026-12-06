#!/usr/bin/env python3
"""从圆屏串口抓一帧，存成 PNG。

用法：
    python3 scripts/debug/shot.py /dev/cu.usbmodem1101 docs/assets/screenshots/xxx.png

固件侧对应 motonav.ino 里的 DBG_SHOT：串口发 "shot <块号>"，每条回 32KB，
脚本逐块取回拼成整帧（一次发完整 434KB 会把 USB CDC 写死，所以分块）。
打开串口会拉 DTR/RTS 让板子复位一次，因此打开后先等一会儿再发命令。
"""
import array
import struct
import sys
import time

import serial
from PIL import Image

BLOCK = 32768


def read_block(ser: serial.Serial, block: int, timeout: float = 20.0) -> tuple[bytes, int]:
    ser.write(f"shot {block}\n".encode())
    ser.flush()
    deadline = time.time() + timeout
    while True:
        b = ser.read(1)
        if not b:
            if time.time() > deadline:
                raise TimeoutError(f"块 {block} 没等到帧头")
            continue
        if b == b"\xa5" and ser.read(1) == b"\x5a":
            break
    hdr = ser.read(12)                       # block(2) n(4) total(4) + tail(2)
    _blk, n, total = struct.unpack("<HII", hdr[0:10])
    data = bytearray()
    while len(data) < n:
        if time.time() > deadline:
            raise TimeoutError(f"块 {block} 数据中断：{len(data)}/{n}")
        part = ser.read(min(8192, n - len(data)))
        if part:
            data += part
    return bytes(data), total


def grab(port: str, settle: float = 2.5) -> Image.Image:
    ser = serial.Serial(port, 115200, timeout=0.5)
    try:
        ser.dtr = True                        # DTR=False 时 USBCDC 认为主机断开，write 会丢数据
        ser.rts = False
        time.sleep(settle)
        ser.reset_input_buffer()
        raw = bytearray()
        total = None
        block = 0
        while total is None or len(raw) < total:
            data, total = read_block(ser, block)
            raw += data
            block += 1
    finally:
        ser.close()

    w, h = 466, 466
    vals = array.array("H")
    vals.frombytes(bytes(raw[: w * h * 2]))
    px = bytearray(w * h * 3)
    for i, v in enumerate(vals):
        px[i * 3] = (v >> 11 & 0x1F) * 255 // 31
        px[i * 3 + 1] = (v >> 5 & 0x3F) * 255 // 63
        px[i * 3 + 2] = (v & 0x1F) * 255 // 31
    return Image.frombytes("RGB", (w, h), bytes(px))


def main() -> None:
    args = sys.argv[1:]
    if len(args) < 2:
        print(__doc__)
        raise SystemExit(2)
    img = grab(args[0])
    img.save(args[1])
    print(f"saved {args[1]} {img.size[0]}x{img.size[1]}")


if __name__ == "__main__":
    main()
