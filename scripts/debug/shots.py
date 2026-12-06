#!/usr/bin/env python3
"""给 MotoNav 固件逐页抓展示截图（需要固件 DBG_SNAP=1）。

一次串口连接内完成：注入演示数据 -> 逐页切换 -> snap 存帧 -> esptool 读回 -> 转 PNG。

用法：
    # 已经烧了 DBG_SNAP=1 的固件
    python3 scripts/debug/shots.py /dev/cu.usbmodem1101 -o shots

    # 从源码一条命令走完：编译（自动带 -DDBG_SNAP=1）-> 烧录 -> 抓图
    python3 scripts/debug/shots.py /dev/cu.usbmodem1101 -o shots --flash

    python3 scripts/debug/shots.py /dev/cu.usbmodem1101 --only nav,weather

--flash 只影响这次生成的可执行文件，不会改动源码里的 DBG_SNAP 默认值；
之后正常编译/发布仍然是关闭状态。

输出：shots/<场景名>.png（466x466，RGB 直接从固件帧缓冲还原）
"""
import argparse
import pathlib
import subprocess
import sys
import time

import serial
from PIL import Image

WIDTH = HEIGHT = 466
FRAME_BYTES = WIDTH * HEIGHT * 2
SLOT_BYTES = (FRAME_BYTES + 4095) & ~4095
PART_START = 0x610000

FONT_CANDIDATES = [
    "/System/Library/Fonts/PingFang.ttc",
    "/System/Library/Fonts/Hiragino Sans GB.ttc",
    "/System/Library/Fonts/STHeiti Medium.ttc",
]


def font(size: int):
    from PIL import ImageFont
    for path in FONT_CANDIDATES:
        if pathlib.Path(path).exists():
            try:
                return ImageFont.truetype(path, size)
            except OSError:
                continue
    return ImageFont.load_default()


ROOT = pathlib.Path(__file__).resolve().parents[2]   # scripts/debug/ -> 仓库根
FQBN = ("esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,"
        "PSRAM=opi,CDCOnBoot=cdc")


def _cli(args: list, what: str) -> None:
    try:
        r = subprocess.run(args, capture_output=True, text=True)
    except FileNotFoundError:
        raise SystemExit("找不到 arduino-cli，先安装并加入 PATH")
    if r.returncode != 0:
        tail = "\n".join((r.stdout + r.stderr).strip().splitlines()[-12:])
        raise SystemExit(f"{what} 失败：\n{tail}")


def build_debug(port: str, board: str, sync: bool = True) -> None:
    """用 -DDBG_SNAP=1 编一份带抓图能力的固件并烧进去，源码保持默认关闭。"""
    fw = ROOT / "firmware"
    base = fw / ".build" / board
    sketch, build, output = base / f"moto-{board}", base / "build", base / "output"

    if sync:
        import shutil
        if sketch.exists():
            shutil.rmtree(sketch)
        sketch.mkdir(parents=True)
        # 公共层和板级目录摊平进同一个 sketch 目录，板级后拷、同名覆盖
        for d in (fw / "common", fw / "boards" / f"moto-{board}"):
            for src in sorted(d.iterdir()):
                if src.suffix in (".ino", ".h"):
                    shutil.copy2(src, sketch / src.name)
    output.mkdir(parents=True, exist_ok=True)

    print(f"build DBG_SNAP=1 ({board})")
    _cli(["arduino-cli", "compile", "--jobs", "4",
          "--libraries", str(fw / "third_party"),
          "--build-path", str(build),
          "--build-property", "compiler.cpp.extra_flags=-DDBG_SNAP=1",
          "--fqbn", FQBN,
          "--output-dir", str(output), str(sketch)], "编译")

    print(f"upload -> {port}")
    _cli(["arduino-cli", "upload", "-p", port, "--fqbn", FQBN,
          "--input-dir", str(output), str(sketch)], "烧录")


IMG_MAX = 8192   # 固件 TextImg 单张上限


def text_bitmap(text: str, size: int = 34, width: int = 360, pad: int = 8) -> tuple[int, int, bytes]:
    """把一行文字渲染成固件要的 4 位灰度图（每字节两个像素，高位=左像素）。"""
    h = size * 2
    while ((width + 1) // 2) * h > IMG_MAX:      # 超限就缩字号，固件会拒绝整张图
        size = max(10, size - 2)
        h = size * 2
    f = font(size)
    tmp = Image.new("L", (width, size * 2), 0)
    from PIL import ImageDraw
    d = ImageDraw.Draw(tmp)
    box = d.textbbox((0, 0), text, font=f)
    tw, th = box[2] - box[0], box[3] - box[1]
    if tw > width - 2 * pad:
        scale = (width - 2 * pad) / tw
        size = max(12, int(size * scale))
        f = font(size)
        tmp = Image.new("L", (width, size * 2), 0)
        d = ImageDraw.Draw(tmp)
        box = d.textbbox((0, 0), text, font=f)
        tw, th = box[2] - box[0], box[3] - box[1]
    x = (width - tw) // 2 - box[0]
    y = (size * 2 - th) // 2 - box[1]
    d.text((x, y), text, font=f, fill=255)

    h = size * 2
    px = tmp.load()
    out = bytearray(((width + 1) // 2) * h)
    for y in range(h):
        for x in range(width):
            a = px[x, y] >> 4              # 0~15
            i = y * ((width + 1) // 2) + (x >> 1)
            if x & 1:
                out[i] = (out[i] & 0xF0) | a
            else:
                out[i] = (out[i] & 0x0F) | (a << 4)
    return width, h, bytes(out)


class Dev:
    def __init__(self, port: str):
        self.ser = serial.Serial(port, 115200, timeout=0.2)
        self.ser.dtr = True
        self.ser.rts = False
        time.sleep(2.0)
        self.ser.reset_input_buffer()

    def write(self, s: str) -> None:
        self.ser.write((s + "\n").encode())
        self.ser.flush()

    def cmd(self, s: str, wait: float = 0.35, expect: str | None = None) -> str:
        self.ser.reset_input_buffer()
        self.write(s)
        out = ""
        deadline = time.time() + wait
        while time.time() < deadline:
            chunk = self.ser.read(256)
            if chunk:
                out += chunk.decode("utf-8", "replace")
                if expect and expect in out:
                    time.sleep(0.1)
                    out += self.ser.read(256).decode("utf-8", "replace")
                    break
        return out.strip()

    def img(self, slot: int, w: int, h: int, data: bytes) -> str:
        self.ser.reset_input_buffer()
        self.write(f"img {slot} {w} {h} {len(data)}")
        # 等固件确认已进入接收状态，否则前面的数据会被当成命令解析
        deadline = time.time() + 4
        while time.time() < deadline:
            if b"img hdr" in self.ser.read(128):
                break
        for i in range(0, len(data), 64):
            self.ser.write(data[i:i + 64])
            self.ser.flush()
            time.sleep(0.004)
        deadline = time.time() + 6
        out = ""
        while time.time() < deadline:
            chunk = self.ser.read(128)
            if chunk:
                out += chunk.decode("utf-8", "replace")
                if "img ok" in out or "img bad" in out or "img timeout" in out:
                    break
        return out.strip()

    def snap(self) -> None:
        self.cmd("snap", wait=3.5, expect="snap ok")
        time.sleep(0.2)


def read_flash(port: str, count: int, baud: int) -> bytes:
    out = pathlib.Path("/tmp/.shots.bin")
    total = count * SLOT_BYTES
    subprocess.run([sys.executable, "-m", "esptool", "--port", port, "--baud", str(baud),
                    "read_flash", hex(PART_START), str(total), str(out)],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    data = out.read_bytes()
    out.unlink(missing_ok=True)
    return data


def frame_to_image(raw: bytes) -> Image.Image:
    img = Image.new("RGB", (WIDTH, HEIGHT))
    px = []
    for i in range(0, FRAME_BYTES, 2):
        v = (raw[i + 1] << 8) | raw[i]          # 帧缓冲是 16 位小端
        px.append((((v >> 11) & 0x1F) * 255 // 31,
                   ((v >> 5) & 0x3F) * 255 // 63,
                   (v & 0x1F) * 255 // 31))
    img.putdata(px)
    return img


# imgs 槽位：0 路名 1 底部信息 2 来电名 3 天气地名 4 风湿度 5 歌名 6 歌手 7 降水标题 8 空气 9-11 预警
TEXTS = {
    0: ("南京东路", 26, 300),
    1: ("沿主路直行 300 米", 22, 300),
    3: ("上海 · 静安区", 24, 300),
    4: ("东南风 3 级 · 湿度 62%", 22, 300),
    5: ("夜空中最亮的星", 26, 300),
    6: ("逃跑计划", 24, 300),
    7: ("未来两小时降水", 22, 300),
    8: ("空气质量 · 优", 22, 300),
    9: ("暴雨橙色预警", 26, 300),
    10: ("预计未来 3 小时降水量 50 毫米以上", 20, 300),
    11: ("请注意防范 减少户外活动", 20, 300),
}

WEATHER = "#W,1,26,09:30,H,6,14,3,26,10,15,4,25,20,16,1,27,5,17,2,28,0,18,1,26,0,19,3,24,0"
WEATHER_EXTRA = "#WX,42,0,0,8,0,30,60,120,80,40,20,10,5"
WEATHER_EXTRA_ALERT = "#WX,42,1,3,8,0,30,60,120,80,40,20,10,5"


def scenarios(dev: Dev, only: set[str] | None) -> list[str]:
    """按顺序布置各页并抓帧，返回本次抓到的场景名顺序。"""
    done: list[str] = []

    def want(name: str) -> bool:
        return only is None or name in only

    dev.cmd("snapinfo", expect="snapinfo")   # 握手：确认固件已启动、命令循环在跑
    dev.cmd("snapreset", expect="reset")
    dev.cmd("link 1", expect="link")
    dev.cmd("text #T,1440,0")
    dev.cmd("text #dt,0,6")

    # 文字位图是各页共用的素材，无论抓哪几页都先灌一遍
    for slot, (text, size, width) in TEXTS.items():
        w, h, data = text_bitmap(text, size, width)
        print(f"  slot{slot}: {text} -> {w}x{h}")
        print("   ", dev.img(slot, w, h, data))

    order = [
        ("ready", lambda: (dev.cmd("wait"), dev.cmd("sub 0"))),
        ("clock", lambda: dev.cmd("sub 1")),
        ("nav", lambda: (dev.cmd("sub 0"), dev.cmd("nav"), dev.cmd("text #m,0"),
                         dev.cmd("text " + "R,300,15"),
                         dev.cmd("text #v,42"), dev.cmd("text #x,0"),
                         dev.cmd("text #e,5200,1430,6"))),
        ("weather", lambda: (dev.cmd("text " + WEATHER), dev.cmd("wx 0"))),
        ("rainair", lambda: (dev.cmd("text " + WEATHER_EXTRA), dev.cmd("wx 1"))),
        ("alerts", lambda: (dev.cmd("text " + WEATHER_EXTRA_ALERT), dev.cmd("wx 2"))),
        ("music", lambda: (dev.cmd("text #Z,1,1,7"), dev.cmd("page 2"))),
        ("cruise", lambda: (dev.cmd("page 0"), dev.cmd("sub 0"), dev.cmd("cruise 1"),
                            dev.cmd("text #v,58"))),
    ]
    for name, setup in order:
        if not want(name):
            continue
        setup()
        time.sleep(0.6)
        dev.snap()
        done.append(name)
        print(f"[{len(done):02d}] {name}")
    return done


def main() -> None:
    ap = argparse.ArgumentParser(description="逐页抓 MotoNav 展示截图")
    ap.add_argument("port")
    ap.add_argument("-o", "--outdir", default="shots")
    ap.add_argument("--only", default="", help="只抓这些场景，逗号分隔（可含 text）")
    ap.add_argument("--baud", type=int, default=921600)
    ap.add_argument("--flash", action="store_true",
                    help="先按 DBG_SNAP=1 编译并烧录（不改任何源码）")
    ap.add_argument("--board", default="175", choices=("175", "185b"))
    ap.add_argument("--no-sync", action="store_true", help="跳过源码到构建目录的拷贝")
    args = ap.parse_args()

    only = {s.strip() for s in args.only.split(",") if s.strip()} or None
    outdir = pathlib.Path(args.outdir)
    outdir.mkdir(parents=True, exist_ok=True)

    if args.flash:
        build_debug(args.port, args.board, sync=not args.no_sync)
        time.sleep(6)      # 等 USB CDC 重新枚举并跑完 setup

    dev = Dev(args.port)
    try:
        names = scenarios(dev, only)
    finally:
        dev.ser.close()

    if not names:
        raise SystemExit("没有抓到任何帧")

    print(f"read back {len(names)} frames")
    data = read_flash(args.port, len(names), args.baud)
    for i, name in enumerate(names):
        raw = data[i * SLOT_BYTES: i * SLOT_BYTES + FRAME_BYTES]
        img = frame_to_image(raw)
        path = outdir / f"{name}.png"
        img.save(path)
        print(path)


if __name__ == "__main__":
    main()

