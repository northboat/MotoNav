#!/usr/bin/env python3
"""给圆屏发调试截图命令（固件 DBG_SNAP）。

用法：
    python3 scripts/debug/snap.py /dev/cu.usbmodem1101 snapreset
    python3 scripts/debug/snap.py /dev/cu.usbmodem1101 snap
    python3 scripts/debug/snap.py /dev/cu.usbmodem1101 snapinfo

抓到的帧存在 flash 的 ffat 分区（0x610000 起，每帧占 438272 字节的
4KB 对齐槽位，槽内前 434312 字节有效，最多 23 帧）。
收集完用 scripts/debug/fetch_snaps.py 一次读回并转 PNG：
    python3 scripts/debug/fetch_snaps.py /dev/cu.usbmodem1101 -n 3 -o shots
"""
import sys
import time

import serial


def send(port: str, cmd: str, wait: float = 2.5) -> str:
    with serial.Serial(port, 115200, timeout=0.3) as ser:
        ser.dtr = True
        ser.rts = False
        time.sleep(1.5)
        ser.reset_input_buffer()
        ser.write((cmd + "\n").encode())
        ser.flush()
        deadline = time.time() + wait
        out = ""
        while time.time() < deadline:
            chunk = ser.read(256)
            if chunk:
                out += chunk.decode("utf-8", "replace")
                if "snap" in out and ("ok" in out or "reset" in out or "n=" in out or "fail" in out or "part" in out):
                    time.sleep(0.2)
                    out += ser.read(256).decode("utf-8", "replace")
                    break
        return out


def main() -> None:
    if len(sys.argv) < 3:
        print(__doc__)
        raise SystemExit(2)
    print(send(sys.argv[1], sys.argv[2]).strip())


if __name__ == "__main__":
    main()
