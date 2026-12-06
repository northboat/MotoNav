# 开发上手（给接手的开发者 / AI）

本文只讲**改哪里、怎么编、怎么烧、怎么覆盖安装**，以及这一轮迭代踩出来的坑。
从零搭环境（Arduino CLI、Android SDK、签名证书、高德/和风 Key）见 [build-and-release.md](build-and-release.md)。

当前版本：App **8.4.1**（versionCode 117）、固件 **7.8.11**（1.75）/ **7.8.11-185B**（1.85B）。

> 两个版本号互相独立：`FW_VERSION` 在 `firmware/boards/*/board_pins.h`，代表板子固件；`versionName` 在 `android/app/build.gradle.kts`，代表 App。改功能时**不要**顺手改 `FW_VERSION`。

## 1. 代码地图

```text
firmware/
  common/motonav.ino        两万行左右的单文件，业务全在这里（下一个 AI 主要改这个文件）
  common/board_ports.h      板级接口的 extern 声明（公共层要用的板级对象/全局）
  boards/moto-175/          1.75 寸板级：CO5300 面板、AXP2101、CST92xx 触摸 + FW_VERSION
  boards/moto-185b/         1.85B 板级：ST77916、BQ27220、CST816
  third_party/              Arduino 库，编译时 --libraries 指向这里
android/app/src/main/java/com/example/motonav/
  BleLink.kt        BLE 连接/配对/收发，所有"手机 → 圆屏"的指令最终从这里出
  NaviBridge.kt     高德导航监听，把转向/距离/车道/路况等组装成指令
  MapFeeder.kt      抓地图栅格与路线数据，走二进制大块通道
  MusicBridge.kt    媒体会话/通知监听，音乐页状态
  TextImage.kt      中文渲染成 4 位灰度图（圆屏没有中文字库）
  MainActivity.kt   设置界面、权限、APP_VERSION（= BuildConfig.VERSION_NAME）
  NavService.kt     前台服务，导航期间常驻
```

### 1.1 固件单文件分区

`common/motonav.ino` 是按功能从上到下堆的，按注释里的 `===== vX.Y 功能 =====` 分隔。常改的位置：

| 想改什么 | 搜什么 |
| --- | --- |
| 文本指令解析 | `void handleText(` |
| 图片/大块二进制 | `void handleBitmap(` / `void handleBulk(` |
| 页面分发（画哪一屏） | `void renderPage(` |
| 首页等待画面 / 骑手猫猫 | `void drawWaiting(` / `void animateCat(` / `drawRider` |
| 导航大箭头 / 小地图 | `void drawNavFrame(` / `void drawMapFrame(` |
| 天气页 / 音乐页 | `void drawWeather(` / `void drawMusic(` |
| 全屏表盘 | `void drawClockFace(` / `drawGlyphRot(` / `DIGIT_5x7` / `CLK_*` 宏 |
| 表盘刷新时机 | `void clockTick(`（跨分钟）/ `cacheClockFrame(` |
| 手势与换页 | `dragMove(` / `homeSlidePrepare(` / `slideCompose(` / `slideCommit(` / `slideCancel(` / `slideTick(` |
| 推屏与双缓冲 | `initDoubleBuffer(` / `flushAsync(` / `flushSync(` / `flushWait(` |
| 触摸读取 | `touchPoll(` / `touchVectorToCanvas(` |
| 主循环 | `void loop()`（消息队列 → 动画 → 重画 → 推屏） |

### 1.2 必须理解的状态机

任何"新页面"或"新覆盖层"都要同时考虑这几个标志，否则会出现画面互相覆盖：

- `page`：0 首页/导航，1 天气，2 音乐
- `homeSub`：首页子页，0 导航，1 全屏表盘（上下滑切换，`homeSubTarget` 是拖动中的目标）
- `sliding` / `dragging` / `animActive`：换页动画期间**禁止**其它地方重画或刷屏（`loop` 末尾 `if (needFlush && !sliding)`）
- `onWaitScreen`：首页等待画面是否激活，`animateCat()` 只看它和 `sliding`，所以弹回表盘时必须把它置 false
- 覆盖层：`callOn`（来电）、`pairOn`（配对）、`fxOn`（到达特效），它们结束后统一走 `restorePage()`

判断"这一屏归谁画"的顺序是：覆盖层 → `page` → `homeSub` → 是否导航中（`inNav`）。新增画面时把这个顺序补齐，比事后打补丁可靠。

### 1.3 显示与推屏

- 画面只能画到 `gfx` 的 framebuffer，**不要**直接写面板
- 双缓冲：`fbBuf[0]`/`fbBuf[1]`，核心 0 的 `flushTask` 负责推屏；`flushAsync()` 不等待、`flushSync()` 等待
- `needFlush` 由绘制函数自己置位，`loop()` 末尾统一刷；滑动帧则在 `slideCompose()` 内直接 `flushAsync()`
- 大面积缓冲（整屏 434KB）一律 `heap_caps_malloc(..., MALLOC_CAP_SPIRAM)`，并且**开机时预分配**（见坑 4）

## 2. 编译

### 2.1 固件（公共层 + 板级层必须一起摊平）

Arduino 要求 sketch 目录名与主 `.ino` 同名，`common/` 和 `boards/moto-XXX/` 要拷进**同一个**目录成一个编译单元。只拷板级会缺公共层，编译不过。

```sh
cd /Users/northboat/Workspace/MotoNav/firmware

BOARD=175              # 或 185b
BUILD=.build/$BOARD
SKETCH=$BUILD/moto-$BOARD
OUTPUT=$BUILD/output

rm -rf "$SKETCH"       # 必须重建：改名/删除的旧文件会被一起编译
mkdir -p "$SKETCH" "$OUTPUT"
cp common/*.ino boards/moto-$BOARD/*.h "$SKETCH"/
cp boards/moto-$BOARD/*.ino "$SKETCH"/

arduino-cli compile --jobs 4 --libraries "$PWD/third_party" \
  --build-path "$PWD/$BUILD/build" \
  --fqbn 'esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CDCOnBoot=cdc' \
  --output-dir "$PWD/$OUTPUT" "$PWD/$SKETCH"
```

日常小改用增量方式更快（不 `rm -rf`，只覆盖拷贝）：

```sh
cp common/*.ino boards/moto-175/*.h .build/175/moto-175/
```

参考体积（1.75）：`Sketch uses ~1.25 MB (39%)`、全局变量 `~87 KB (26%)`。体积跳变很大时先确认是不是旧文件没清。

### 2.2 App

```sh
cd /Users/northboat/Workspace/MotoNav/android
APPID=$(sed -n 's/^personalApplicationId=//p' personal.properties)

./gradlew :app:assembleRelease -PpersonalApplicationId="$APPID" --console=plain
```

产物：`android/app/build/outputs/apk/release/app-release.apk`。

`applicationId` 默认是 `com.example.motonav`，**必须**用 `-PpersonalApplicationId` 传真实包名，否则会装成另一个 App（见坑 7）。

只改 Kotlin 想快速查错时，可先跑 `./gradlew :app:compileDebugKotlin`。

### 2.3 联合验证顺序

改完固件 + App 都涉及协议时：先编固件烧录 → 再编 App 安装 → 用真机连一次。协议是纯文本、向后兼容（旧 App 的 `#T,HHMM` / 缺 `#dt` 都能跑），可以分开升级。

## 3. 烧录

### 3.1 日常（推荐）

```sh
cd /Users/northboat/Workspace/MotoNav/firmware
PORT=$(ls /dev/cu.usbmodem* | head -1)     # 常见 /dev/cu.usbmodem1101

arduino-cli upload -p "$PORT" \
  --fqbn 'esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CDCOnBoot=cdc' \
  --input-dir "$PWD/.build/175/output" "$PWD/.build/175/moto-175"
```

`--fqbn` 必须与编译时完全一致。看到 `Hash of data verified` + `Hard resetting via RTS pin` 即成功，板子自动重启。

### 3.2 确认跑起来了

`CDCOnBoot=cdc`，所以串口与波特率无关，直接 cat：

```sh
timeout 4 cat /dev/cu.usbmodem1101 | tr -d '\000' | head -c 300
# 正常输出：touch ok / MotoNav ready, firmware v7.8.11
```

`touch ok` 是触摸初始化成功；只有 `ready` 没有 `touch ok` 要查触摸 I2C。

### 3.3 整片镜像（首次安装 / 恢复）

```sh
ESPTOOL=/Users/northboat/.espressif/python_env/idf5.4_py3.12_env/bin/esptool.py
"$ESPTOOL" -p /dev/cu.usbmodem1101 -b 921600 write_flash 0x0 \
  /Users/northboat/Workspace/MotoNav/release/motonav-8.4.1-ESP32S3-7.8.11-175-full.bin
```

`motonav-8.4.1-ESP32S3-7.8.11-175-full.bin` 来自 `firmware/dist/moto-175/panel0/..._full_0x0.bin`，含 bootloader + 分区表 + app，直接写到 `0x0`。

## 4. 覆盖安装 APK

手机上只能有**一个**包名的 MotoNav，覆盖安装靠"同包名 + 同签名 + `-r`"。

```sh
ADB=/Users/northboat/Library/Android/sdk/platform-tools/adb     # 不在 PATH 里，用全路径
PKG=com.motonav.u070faff9f9ff402ca96482fdcfb548da

"$ADB" devices -l
"$ADB" install -r /Users/northboat/Workspace/MotoNav/release/motonav-8.4.1-android.apk
"$ADB" shell dumpsys package "$PKG" | grep -E "versionName|firstInstallTime|lastUpdateTime"
```

判定是否真的覆盖：

- `firstInstallTime` **不变**、`lastUpdateTime` 变成刚才的时间 → 覆盖成功，数据保留
- 出现第二条记录、`firstInstallTime` 是现在 → 装成了新包，包名传错了

`install` 报 `INSTALL_FAILED_UPDATE_INCOMPATIBLE` 是签名不一致：必须用 `android/keystore/` 里同一套证书构建，不要用 debug 签名。

启动：

```sh
"$ADB" shell monkey -p "$PKG" -c android.intent.category.LAUNCHER 1
```

## 5. 脚本目录

仓库里的脚本按用途分成两组，不要混放：

```
scripts/
├── build/                       构建与打包（产出 App / 固件）
│   ├── build.bat                Windows 双击入口，转调 build.ps1
│   ├── build.ps1                Windows 一键打包 Android App
│   ├── build.sh                 macOS 一键打包 Android App
│   └── firmware-build.ps1       编译并烧录 ESP32 固件
└── debug/                       固件调试与截图（只在抓图时需要）
    ├── shots.py                 逐页抓图的主入口：注入数据 -> 切页 -> snap -> 读回 -> PNG
    ├── snap.py                  单条串口命令工具
    ├── fetch_snaps.py           只把 flash 里已有的帧读回并转 PNG
    └── shot.py                  早期单页抓图脚本，保留备查
```

`build/` 里的脚本负责产出安装包和烧录固件；`debug/` 里的 Python 脚本只跟串口和 flash 数据打交道，需要额外安装 Python 依赖。

调试脚本依赖：

```sh
python3 -m pip install pyserial pillow esptool
```

`shots.py` 的 `--flash` 还需要 `arduino-cli` 在 PATH 里；只用 `snap` / `fetch_snaps` 时不需要。

## 6. 发布版固件与调试版固件

区别只有一个编译宏 `DBG_SNAP`。源码里写的是：

```cpp
#ifndef DBG_SNAP
#define DBG_SNAP 0
#endif
```

- **发布版（平时用、发布用）**：`DBG_SNAP=0`。`#if DBG_SNAP` 整段——快照写入、`snap` / `snapinfo` / `state` / `page` / `sub` / `text` / `img` 等串口调试命令——在预处理阶段就不参与编译。不占 flash、不占 RAM，运行时也不响应任何调试命令。**不需要改源码，也不需要注释代码。**
- **调试版（只为抓图）**：编译命令加 `-DDBG_SNAP=1`，源码一个字不动。编译产物里多出上述命令，`snap` 才能把当前帧写进 flash 分区。

体积差（175 板，2026-12 实测）：

| 构建 | flash | 静态 RAM |
| --- | --- | --- |
| 发布版（`DBG_SNAP=0`） | 1256011 B | 87276 B |
| 调试版（`DBG_SNAP=1`） | 1258795 B | 91396 B |

约 2.7 KB flash、4.1 KB RAM，且只存在于带 `-D` 的那次构建。

### 怎么构建

发布版——正常走构建脚本，不带任何调试参数：

```sh
# Android App
./scripts/build/build.sh                       # macOS
# Windows 双击 scripts/build/build.bat

# 固件（Windows 有 PowerShell 时）
pwsh ./scripts/build/firmware-build.ps1 -Board 175
# 等价的 arduino-cli 命令不要加 --build-property ... DBG_SNAP
```

调试版——用 `shots.py --flash`，它会自动带 `-DDBG_SNAP=1` 编译、烧录，然后接着抓图：

```sh
python3 scripts/debug/shots.py /dev/cu.usbmodem1101 -o shots --flash
```

抓完再跑一次普通的固件编译烧录，设备就回到发布态。因为源码里的 `DBG_SNAP` 从来没被打开过，所以不存在"忘了改回去"的情况。判断设备当前是不是发布态：串口发 `snapinfo`，发布版不会有任何回应。

## 7. 调试脚本怎么用

### `shots.py` —— 逐页抓图

```sh
# 一条命令：编译调试版固件 -> 烧录 -> 注入演示数据 -> 逐页抓图
python3 scripts/debug/shots.py /dev/cu.usbmodem1101 -o shots --flash

# 设备上已经是调试版，只补抓某几页
python3 scripts/debug/shots.py /dev/cu.usbmodem1101 -o shots --only nav,weather

# 已有调试版且只想读回，不重新编译烧录
python3 scripts/debug/shots.py /dev/cu.usbmodem1101 -o shots --no-sync
```

常用参数：`-o` 输出目录、`--only` 指定场景（逗号分隔）、`--flash` 先编译烧录、`--board 175|185b`、`--baud` 串口波特率（默认 921600）、`--no-sync` 跳过源码拷贝。

场景包括 `ready`、`clock`、`nav`、`weather`、`rainair`、`alerts`、`music`、`cruise`。每次抓图前脚本会注入演示数据（文字位图、`#W` / `#WX` 报文、连接状态），**重复运行的结果一致**；但真实导航页不要用它注入，直接接手机导航后用下面的 `snap.py` 抓当前帧。

### `snap.py` —— 单条串口命令

```sh
python3 scripts/debug/snap.py /dev/cu.usbmodem1101 state      # 看连接/导航/地图状态
python3 scripts/debug/snap.py /dev/cu.usbmodem1101 snapreset  # 帧序号归零
python3 scripts/debug/snap.py /dev/cu.usbmodem1101 snap       # 存当前帧
python3 scripts/debug/snap.py /dev/cu.usbmodem1101 snapinfo   # 看分区与槽位
```

可用命令：`state`、`snap`、`snapreset`、`snapinfo`、`page 0/1/2`、`sub 0/1`、`wx 0/1/2`、`link 0/1`、`nav`、`wait`、`cruise 0/1`、`text <原始 BLE 文本>`、`img <slot> <w> <h> <len>`。其中 `text` 直接喂手机协议原文（如 `#T,1440,0`、`#x,0`），`img` 后跟原始字节，用来灌字体位图。

### `fetch_snaps.py` —— 只读回

```sh
python3 scripts/debug/fetch_snaps.py /dev/cu.usbmodem1101 -n 3 -o shots
python3 scripts/debug/fetch_snaps.py /dev/cu.usbmodem1101 -n 1 --keep-raw
```

适合"已经发过几次 `snap`，只想把 flash 里的帧倒出来"的场景。`--keep-raw` 额外保留原始 `.bin`。

### 抓图的数据格式

单帧位置在 ffat 分区 `0x610000`，每帧占 438272 字节（4KB 对齐槽位，槽内前 434312 字节有效，最多 23 帧），RGB565 **小端**。分区擦除要求 offset 和 length 都按 4KB 对齐，所以槽位比实际帧大。

文字栏（路名、歌名、地名等）是手机侧渲染的 4 位灰度位图，`shots.py` 用 `img <slot> <w> <h> <len>` + 原始字节直接灌进固件，单张上限 8192 字节。抓图时如果某页出现不该有的提示条（例如导航页左上角橙色 `GPS` 斜杠），说明对应状态位被固件自己置位了；在场景里补一条 `text #x,0` 这类报文显式清掉，别用改固件的方式绕过。

连续快速发 `snap` 会撞上双缓冲推送，抓到撕裂帧（上半白、下半旧画面）；每次抓图之间留 1.5 秒以上。

## 8. 本次迭代踩过的坑（都是真机验证过的）

1. **滑动合成越界**：旧页偏移 `sy = y ± q`、`o[x ± q]` 会走出缓冲，读到 PSRAM 里别的对象 → 随机花屏/横条。越界部分必须填黑。
2. **跨分钟重画和合成长抢画布**：`clockTick()` 只看 `homeSub` 就整屏重画，滑动中会把合成帧打花。现在滑动/来电/配对/特效期间一律跳过，交给 `slideCommit()` / `restorePage()` 补画。
3. **弹回表盘放出首页动画**：`slideCancel()` 无条件 `onWaitScreen = true`，`animateCat()` 直接把骑手和猫猫画到表盘上。只有 `homeSub == 0` 才能激活首页动画。
4. **首次滑动卡 160ms**：滑动画布和表盘缓存共 ~1.3MB 原来在起手时 `malloc`，手指抬起来才响应，表现为"滑不动、弹回去"。改成 `initSlideBuffers()` 开机预分配。
5. **表盘帧缓存要配合落地重画**：滑动用缓存帧才不卡手，但最后一帧合成可能残留旧页，`slideCommit()` 落地时 `drawClockFace()` 重画一次最稳（约 20ms，不可感知）。
6. **固件断连会清导航状态**：BLE 一断就 `resetNavState()`（`inNav = false`），此时首页回到等待画面是**正确行为**，不是渲染 bug；判断这类问题先看 `DBG_SLIDE` 打出的 `inNav`。
7. **装错包名**：直接 `assembleDebug` 会得到 `com.example.motonav`，在手机上成为第二个 App。认准 `personal.properties` 里的包名 + release 签名。
8. **固件版本号不是功能版本号**：`FW_VERSION` 由板级给出，适配固件时不要改它。
9. **天气子页弹回放出首页动画**：和第 3 条同源。`drawWeather()` 把 `onWaitScreen = false` 写在 `drawWeatherExtra()` 之后，天气第 2/3 子页从那个分支提前 return，标志没清；从天气往首页滑一半再弹回时，`slidePrepare()` 里的 `drawWaiting()` 已经把它打开，`animateCat()` 就把骑手/猫猫画进天气帧。现在 `drawWeather()` 一进来就关动画，`slideCancel()` 弹回天气/音乐页时也强制关一次。

判断这类"滑一半弹回冒出猫猫"的问题，先查 `onWaitScreen` 在**所有**页面绘制路径上是否都被正确关闭，尤其是那些有提前 `return` 的分支（`drawWeatherExtra()`、`drawMusic()` 等），而不是只看 `slideCancel()`。

## 9. 提交与发布

提交信息统一单行、按类型挑一个前缀（无 TAPD 单号，所以不带单号）：

```text
--story=导航页上下滑切换全屏表盘时钟
--bug=从表盘滑到一半弹回时，首页骑手/猫猫动画会盖到表盘上
--other=新增开发上手文档
```

一个提交只做一类事；确实混合了就拆成多个提交，不要把三条压进一个提交的多行里。

发布资产放 `release/`（`*.apk`、`*.bin` 已被 `.gitignore` 忽略，不会进仓库）：

```sh
cp firmware/dist/moto-175/panel0/MotoNav_1.75_v7.8.11-qweather_panel0_full_0x0.bin \
   release/motonav-8.4.1-ESP32S3-7.8.11-175-full.bin
cp android/app/build/outputs/apk/release/app-release.apk \
   release/motonav-8.4.1-android.apk

cd release
shasum -a 256 motonav-8.4.1-android.apk \
  motonav-8.4.1-ESP32S3-7.8.11-175-full.bin \
  factory-esp32s3-32mb-2026-12-03.bin Application-info.txt > SHA256SUMS
```

改名规则：APK 用 `motonav-<App 版本>-android.apk`；固件整片包用 `motonav-<App 版本>-ESP32S3-<固件版本号>-<板型>-full.bin`，固件版本号不带板型后缀，板型写 `175` / `185b`，与 `release/` 里现有文件保持一致。
