# macOS 从源码构建、烧录、安装与发布

本文记录在 macOS 上把 MotoNav 从源码构建成 Android APK 和 ESP32-S3 固件、备份原厂系统、烧录、配对使用，以及整理 GitHub Release 资产的完整流程。

当前构建版本：

- App：8.3.19
- 固件：7.8.11
- 板型：Waveshare ESP32-S3-Touch-AMOLED-1.75，1.75 英寸 466×466
- 芯片：ESP32-S3，32MB Flash，8MB 内置 PSRAM
- 固件镜像仍使用仓库原有的 16MB 分区布局；32MB 芯片的高 16MB 暂时空置，不影响使用

本文档对应的 Release 资产在仓库根目录 `release/`。

## 1. 环境搭建

### 1.1 基础工具

需要 Homebrew、Python 3、JDK 17。JDK 17 也可以在构建时由脚本自动下载，但手动准备更省事。

```sh
xcode-select --install
brew install python@3.12 openjdk@17
```

确认 Java：

```sh
/usr/libexec/java_home -V
```

### 1.2 Arduino CLI 与 ESP32 Core

```sh
brew install arduino-cli
arduino-cli core update-index
arduino-cli core install esp32:esp32@3.3.10
arduino-cli core list
```

`core install` 会下载 Xtensa、RISC-V、GDB 等完整工具链，体积较大。网络慢时可以先把日志写到文件观察进度，不要只看末端输出：

```sh
arduino-cli core install esp32:esp32@3.3.10 2>&1 | tee /tmp/arduino-core-install.log
```

### 1.3 Android SDK

仓库根目录的 `build.bat` / `build.ps1` 是 Windows 脚本；在 macOS 上直接装 Android SDK 命令行工具并用 Gradle Wrapper 构建。

```sh
brew install --cask android-commandlinetools

export ANDROID_HOME="$HOME/Library/Android/sdk"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
mkdir -p "$ANDROID_HOME/cmdline-tools"
ln -sfn /opt/homebrew/share/android-commandlinetools/cmdline-tools/latest \
  "$ANDROID_HOME/cmdline-tools/latest"

yes | sdkmanager --sdk_root="$ANDROID_HOME" --licenses
sdkmanager --sdk_root="$ANDROID_HOME" \
  "platforms;android-35" \
  "build-tools;35.0.0" \
  "platform-tools"
```

AGP 8.7.3 在构建时还会自动安装 `build-tools;34.0.0`，这是正常的。

### 1.4 esptool

本机 ESP-IDF 环境里已经有 esptool：

```text
/Users/northboat/.espressif/python_env/idf5.4_py3.12_env/bin/esptool.py
```

也可以从 ESP-IDF 目录查找：

```sh
mdfind -name esptool.py
```

下文统一用：

```sh
ESPTOOL=/Users/northboat/.espressif/python_env/idf5.4_py3.12_env/bin/esptool.py
```

## 2. 备份原厂固件

把 ESP32 用**数据线**接到 Mac。屏幕点亮不代表数据线可用；必须能在 `/dev` 里看到串口。

```sh
ls -l /dev/cu.usbmodem* /dev/cu.usbserial*
ioreg -p IOUSB -l -w0 | grep -iE 'USB Product Name|USB Vendor Name'
```

本次设备是：

```text
/dev/cu.usbmodem1201
Espressif USB JTAG_serial debug unit
ESP32-S3 rev v0.2，MAC c4:9e:7e:0b:77:b4，Flash 32MB
```

读取芯片和 Flash 信息：

```sh
PORT=/dev/cu.usbmodem1201
"$ESPTOOL" -p "$PORT" -b 921600 chip_id
"$ESPTOOL" -p "$PORT" -b 921600 flash_id
```

完整备份 32MB Flash：

```sh
"$ESPTOOL" -p "$PORT" -b 921600 read_flash 0x0 0x2000000 \
  "$HOME/Workspace/ESP/factory-esp32s3-32mb-2026-12-03.bin"
```

本次备份 SHA-256：

```text
5bc97845960d4d9bec33942916d0cdb42d365fc00606ee8c7103fadab741ec6c
```

如果 esptool 进不了下载模式，按住板子上的 BOOT 键再执行命令。

## 3. 构建 ESP32 固件

Arduino 构建参数来自 `firmware/build.ps1` 和仓库原有的 16MB 分区方案。本机没有 PowerShell，因此用等价的 shell 命令构建。

```sh
cd /Users/northboat/Workspace/MotoNav/firmware

BUILD=.build/175
SKETCH=$BUILD/moto-175
OUTPUT=$BUILD/output

mkdir -p "$SKETCH" "$OUTPUT"
cp boards/moto-175/*.ino boards/moto-175/*.h "$SKETCH"/

arduino-cli compile \
  --jobs 4 \
  --libraries "$PWD/third_party" \
  --build-path "$PWD/$BUILD/build" \
  --fqbn 'esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CDCOnBoot=cdc' \
  --output-dir "$PWD/$OUTPUT" \
  "$PWD/$SKETCH" 2>&1 | tee /tmp/motonav-build.log
```

本次构建结果：程序空间 1,247,472 字节（39%），全局内存 87,068 字节（26%）。

生成烧录用镜像：

```sh
python3 - <<'PY'
from pathlib import Path
import hashlib

out = Path('.build/175/output')
app = (out / 'moto-175.ino.bin').read_bytes()
merged = (out / 'moto-175.ino.merged.bin').read_bytes()

seg = merged[0x10000:0x10000 + len(app)]
assert hashlib.sha256(seg).digest() == hashlib.sha256(app).digest(), 'app offset mismatch'

full = merged[:0x10000 + len(app)]
dest = Path('dist/moto-175/panel0')
dest.mkdir(parents=True, exist_ok=True)
name = 'MotoNav_1.75_v7.8.11-qweather_panel0'

(dest / f'{name}_app_0x10000.bin').write_bytes(app)
(dest / f'{name}_full_0x0.bin').write_bytes(full)
PY
```

产物：

```text
firmware/dist/moto-175/panel0/MotoNav_1.75_v7.8.11-qweather_panel0_app_0x10000.bin
firmware/dist/moto-175/panel0/MotoNav_1.75_v7.8.11-qweather_panel0_full_0x0.bin
```

`app_0x10000.bin` 用于相同分区布局下的应用升级；`full_0x0.bin` 用于首次安装，包含 bootloader、分区表和应用程序。

## 4. 烧录固件

确认串口后执行：

```sh
PORT=/dev/cu.usbmodem1201
FULL=/Users/northboat/Workspace/MotoNav/firmware/dist/moto-175/panel0/MotoNav_1.75_v7.8.11-qweather_panel0_full_0x0.bin

"$ESPTOOL" -p "$PORT" -b 921600 write_flash 0x0 "$FULL" 2>&1 | tee /tmp/motonav-flash.log
```

看到 `Hash of data verified` 即烧录成功。设备会自动重启。

恢复到出厂系统：

```sh
"$ESPTOOL" -p "$PORT" -b 921600 write_flash 0x0 \
  "$HOME/Workspace/ESP/factory-esp32s3-32mb-2026-12-03.bin"
```

## 5. 生成个人包名和签名

Android APK 必须用自己的包名和证书构建。首次构建前在 `android/` 下生成：

```sh
cd /Users/northboat/Workspace/MotoNav/android

APPID="com.motonav.u$(python3 -c 'import uuid; print(uuid.uuid4().hex)')"
PASSWORD="$(python3 -c 'import uuid; print(uuid.uuid4().hex + uuid.uuid4().hex)')"

mkdir -p keystore
printf 'personalApplicationId=%s\n' "$APPID" > personal.properties
printf 'sdk.dir=/Users/northboat/Library/Android/sdk\n' > local.properties
printf 'storeFile=personal.jks\nstorePassword=%s\nkeyAlias=motonav\nkeyPassword=%s\n' \
  "$PASSWORD" "$PASSWORD" > keystore/keystore.properties

export MOTONAV_SIGN_PASSWORD="$PASSWORD"
keytool -genkeypair -storetype JKS \
  -keystore keystore/personal.jks \
  -storepass:env MOTONAV_SIGN_PASSWORD \
  -keypass:env MOTONAV_SIGN_PASSWORD \
  -alias motonav -keyalg RSA -keysize 2048 -validity 10000 \
  -dname 'CN=MotoNav Personal,O=MotoNav,C=CN'
```

**必须备份**，否则更新 App 时无法沿用包名和签名，高德 Key 也会失效：

```text
android/personal.properties
android/keystore/
```

本次生成的身份：

```text
Package: com.motonav.u070faff9f9ff402ca96482fdcfb548da
SHA1:    E3:D7:77:29:E1:91:26:D8:08:22:7A:41:AA:31:9F:B9:D5:B7:EC:91
```

## 6. 构建 Android APK

```sh
cd /Users/northboat/Workspace/MotoNav/android
chmod +x gradlew

export JAVA_HOME=/opt/homebrew/opt/openjdk@17
export ANDROID_HOME=/Users/northboat/Library/Android/sdk
export ANDROID_SDK_ROOT="$ANDROID_HOME"

APPID=$(sed -n 's/^personalApplicationId=//p' personal.properties)

./gradlew --no-daemon --max-workers=1 \
  "-Dorg.gradle.jvmargs=-Xmx1536m -Dfile.encoding=UTF-8" \
  -Pkotlin.compiler.execution.strategy=in-process \
  -PpersonalApplicationId="$APPID" \
  assembleRelease 2>&1 | tee /tmp/motonav-android-build.log
```

产物：

```text
android/app/build/outputs/apk/release/app-release.apk
```

验证签名：

```sh
/Users/northboat/Library/Android/sdk/build-tools/35.0.0/apksigner \
  verify --verbose --print-certs \
  android/app/build/outputs/apk/release/app-release.apk
```

复制成品到统一输出目录：

```sh
cd /Users/northboat/Workspace/MotoNav
mkdir -p output
cp android/app/build/outputs/apk/release/app-release.apk output/MotoNav-personal.apk
```

## 7. 安装和使用

### 7.1 安装 APK

手机开启开发者选项和 USB 调试，数据线连到 Mac。首次连接要在手机上允许调试并勾选「始终允许使用这台计算机进行调试」。

```sh
ADB=/Users/northboat/Library/Android/sdk/platform-tools/adb
"$ADB" devices -l
"$ADB" install -r /Users/northboat/Workspace/MotoNav/output/MotoNav-personal.apk
"$ADB" shell monkey -p com.motonav.u070faff9f9ff402ca96482fdcfb548da \
  -c android.intent.category.LAUNCHER 1
```

### 7.2 申请地图 Key

- 高德开放平台应用管理：<https://console.amap.com/dev/key/app>
- 天地图开发中心应用管理：<https://cloudcenter.tianditu.gov.cn/center/development/myApp>

高德 Key 必须选择 **Android 平台**，填写：

```text
包名：com.motonav.u070faff9f9ff402ca96482fdcfb548da
发布版 SHA1：E3:D7:77:29:E1:91:26:D8:08:22:7A:41:AA:31:9F:B9:D5:B7:EC:91
```

高德 Key 用于地图、搜索、算路和导航，必填。天地图 Key 只有选择天地图底图或卫星风格时才需要。

天气由 Android App 向和风天气请求，再把结果通过 BLE 推给圆屏；固件本身不直接访问天气 API。

- 和风天气开发者控制台：<https://console.qweather.com/>
- 数据来源说明：<https://developer.qweather.com/attribution.html>

申请步骤：

1. 注册/登录控制台，创建项目（应用类型选 Web API）。
2. 在项目里创建凭据，拿到 **API Key**。
3. 在控制台「设置」里找到该账号/项目的 **API Host**，格式是 `xxxx.qweatherapi.com`。
4. 按需要开通服务：天气预报、分钟降水、空气质量、天气预警。免费档没有的服务，对应板块会显示不可用，不影响主天气。

App 内填写路径：**设置 → 地图 Key → 和风天气 → 配置**。Host 只填域名，不要带 `https://` 或末尾斜杠；Key 填 API Key。App 会在查看天气时请求，默认缓存 10 分钟。

### 7.3 通知使用权

音乐遥控和导航播报需要读取第三方的通知。App 内部会检查 `Settings.Secure.enabled_notification_listeners`。如果系统设置页拒绝授权，可以通过 ADB 直接把监听服务加入白名单：

```sh
ADB=/Users/northboat/Library/Android/sdk/platform-tools/adb
PKG=com.motonav.u070faff9f9ff402ca96482fdcfb548da
COMP="$PKG/com.example.motonav.AmapNotifyListener"

"$ADB" shell cmd notification allow_listener "$COMP"
"$ADB" shell settings get secure enabled_notification_listeners
"$ADB" shell am force-stop "$PKG"
"$ADB" shell monkey -p "$PKG" -c android.intent.category.LAUNCHER 1
```

确认已连接：

```sh
"$ADB" shell dumpsys notification --noredact | grep -A20 'Live notification listeners'
```

列表中应出现 `com.motonav.../com.example.motonav.AmapNotifyListener`。这条命令只会追加 MotoNav，不会移除 Niagara 等其他桌面已经获得的通知使用权。

### 7.4 配对和导航

1. 首次打开 App 会弹出 Key 填写页；填完后授予定位、附近设备/蓝牙、通知、前台服务和电池优化白名单权限。
2. 首页顶部状态卡显示圆屏连接状态。点「重新连接圆屏」发起 BLE 连接。
3. 第一次连接时，圆屏显示 6 位配对码，在 App 中输入；之后会自动连接并加密通信。
4. 状态卡显示「已验证」后，在 App 搜目的地、选路线并开始导航；圆屏会显示转向、距离、速度、行程环等信息。
5. 圆屏设置里可以「忘掉其他手机」；如果旧配对对不上，状态卡可以点开系统蓝牙设置重新处理。

## 8. GitHub Release 资产

发布目录：

```text
/Users/northboat/Workspace/MotoNav/release/
```

包含：

| 文件 | 说明 |
| --- | --- |
| `motonav-8.3.19-android.apk` | 已签名的个人版 Android APK |
| `motonav-7.8.11-esp32s3-moto-175-full.bin` | 1.75 寸 ESP32-S3 固件完整镜像，烧录到 `0x0` |
| `factory-esp32s3-32mb-2026-12-03.bin` | 本机 ESP32-S3 出厂系统完整备份，32MB |
| `Application-info.txt` | APK 包名和签名 SHA1 |
| `SHA256SUMS` | 上述文件的 SHA-256 校验和 |

出厂备份原件仍保留在：

```text
/Users/northboat/Workspace/ESP/factory-esp32s3-32mb-2026-12-03.bin
```

上传 GitHub Release 时把前三个二进制文件、`Application-info.txt` 和 `SHA256SUMS` 作为 Assets 上传即可。用户下载后可用 `shasum -a 256 -c SHA256SUMS` 校验。

APK 的签名绑定了上述包名和 SHA1；如果你重新生成签名，高德 Key 必须用新的包名和 SHA1 重新申请。
