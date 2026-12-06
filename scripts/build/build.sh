#!/usr/bin/env bash
# MotoNav Android 一键打包（macOS）。
# 与 build.ps1 对应：Windows 用 build.ps1，Mac 用本脚本。
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
PROJECT="$ROOT/android"
TOOLS="$ROOT/.tools"
JAVA_PATH="${JAVA_PATH:-}"
SDK_PATH="${SDK_PATH:-}"
GRADLE_PATH="${GRADLE_PATH:-}"
OFFLINE=0
for arg in "$@"; do
  case "$arg" in
    --offline) OFFLINE=1 ;;
    *) echo "未知参数: $arg" >&2; exit 2 ;;
  esac
done

mkdir -p "$TOOLS"
export GRADLE_USER_HOME="${GRADLE_USER_HOME:-$TOOLS/gradle-cache}"

download() {
  local url="$1" out="$2"
  if [ ! -f "$out" ]; then
    echo "Downloading $url"
    curl -fL --retry 3 -o "$out.part" "$url"
    mv "$out.part" "$out"
  fi
}

if [ -z "$JAVA_PATH" ]; then
  JDK_DIR="$(find "$TOOLS/jdk" -maxdepth 3 -path '*/bin/java' -print -quit 2>/dev/null || true)"
  if [ -z "$JDK_DIR" ]; then
    case "$(uname -m)" in
      arm64|aarch64) JDK_ARCH=mac-aarch64 ;;
      *)             JDK_ARCH=mac-x64 ;;
    esac
    download "https://api.adoptium.net/v3/binary/latest/21/ga/$JDK_ARCH/jdk/hotspot/normal/eclipse" "$TOOLS/jdk.tar.gz"
    mkdir -p "$TOOLS/jdk"
    tar -xzf "$TOOLS/jdk.tar.gz" -C "$TOOLS/jdk"
    JDK_DIR="$(find "$TOOLS/jdk" -maxdepth 3 -path '*/bin/java' -print -quit || true)"
  fi
  [ -n "$JDK_DIR" ] || { echo "找不到 JDK，设置 JAVA_PATH 后重试" >&2; exit 1; }
  JAVA_PATH="$(cd "$(dirname "$JDK_DIR")/.." && pwd)"
fi
export JAVA_HOME="$JAVA_PATH"
export PATH="$JAVA_HOME/bin:$PATH"

if [ -z "$SDK_PATH" ]; then SDK_PATH="$TOOLS/android-sdk"; fi
export ANDROID_HOME="$SDK_PATH"
export ANDROID_SDK_ROOT="$SDK_PATH"

if [ ! -f "$SDK_PATH/platforms/android-35/android.jar" ] || [ ! -f "$SDK_PATH/build-tools/35.0.0/apksigner" ]; then
  MANAGER="$SDK_PATH/cmdline-tools/latest/bin/sdkmanager"
  if [ ! -f "$MANAGER" ]; then
    download "https://dl.google.com/android/repository/commandlinetools-mac-15859902_latest.zip" "$TOOLS/sdk-tools.zip"
    rm -rf "$TOOLS/sdk-unpacked"
    mkdir -p "$TOOLS/sdk-unpacked" "$SDK_PATH/cmdline-tools/latest"
    unzip -q -o "$TOOLS/sdk-tools.zip" -d "$TOOLS/sdk-unpacked"
    cp -R "$TOOLS/sdk-unpacked/cmdline-tools/." "$SDK_PATH/cmdline-tools/latest/"
  fi
  chmod +x "$MANAGER"
  echo "Review the Android SDK licenses; enter y only if you accept."
  "$MANAGER" "--sdk_root=$SDK_PATH" --licenses
  "$MANAGER" "--sdk_root=$SDK_PATH" 'platforms;android-35' 'build-tools;35.0.0' 'platform-tools'
fi

IDENTITY="$PROJECT/personal.properties"
SIGNING="$PROJECT/keystore/keystore.properties"
KEYFILE="$PROJECT/keystore/personal.jks"
if [ ! -f "$IDENTITY" ]; then
  if [ -f "$KEYFILE" ]; then
    echo "缺少 personal.properties，请先从备份恢复" >&2; exit 1
  fi
  APP_ID="com.motonav.u$(python3 -c 'import uuid; print(uuid.uuid4().hex)')"
  printf 'personalApplicationId=%s\n' "$APP_ID" > "$IDENTITY"
fi
APP_ID="$(sed -n 's/^personalApplicationId=//p' "$IDENTITY" | tr -d '[:space:]')"
if ! [[ "$APP_ID" =~ ^com\.motonav\.u[a-f0-9]{32}$ ]]; then
  echo "personalApplicationId 格式不正确" >&2; exit 1
fi

if [ ! -f "$SIGNING" ]; then
  if [ -f "$KEYFILE" ]; then
    echo "签名配置缺失，请先从备份恢复" >&2; exit 1
  fi
  PASSWORD="$(python3 -c 'import uuid; print(uuid.uuid4().hex + uuid.uuid4().hex)')"
  export MOTONAV_SIGN_PASSWORD="$PASSWORD"
  mkdir -p "$(dirname "$KEYFILE")"
  "$JAVA_HOME/bin/keytool" -genkeypair -storetype JKS -keystore "$KEYFILE" \
    -storepass:env MOTONAV_SIGN_PASSWORD -keypass:env MOTONAV_SIGN_PASSWORD \
    -alias motonav -keyalg RSA -keysize 2048 -validity 10000 \
    -dname 'CN=MotoNav Personal,O=MotoNav,C=CN'
  printf 'storeFile=personal.jks\nstorePassword=%s\nkeyAlias=motonav\nkeyPassword=%s\n' "$PASSWORD" "$PASSWORD" > "$SIGNING"
fi
if [ ! -f "$KEYFILE" ]; then
  echo "签名证书缺失，请先从备份恢复，不要重新生成" >&2; exit 1
fi
STORE_PASSWORD="$(sed -n 's/^storePassword=//p' "$SIGNING" | tr -d '[:space:]')"
export MOTONAV_SIGN_PASSWORD="$STORE_PASSWORD"

OUT="$ROOT/release"
mkdir -p "$OUT"
VERSION="$(sed -n 's/.*versionName[[:space:]]*=[[:space:]]*"\([^"]*\)".*/\1/p' "$PROJECT/app/build.gradle.kts" | head -1)"
CERT="$TMPDIR/motonav-cert.der"
"$JAVA_HOME/bin/keytool" -exportcert -keystore "$KEYFILE" \
  -storepass:env MOTONAV_SIGN_PASSWORD -alias motonav -file "$CERT"
FINGERPRINT="$(shasum -a 1 "$CERT" | awk '{print $1}' | sed 's/../&:/g;s/:$//')"
printf 'Package: %s\nSHA1: %s\n' "$APP_ID" "$FINGERPRINT" > "$OUT/Application-info.txt"
printf 'sdk.dir=%s\n' "$SDK_PATH" > "$PROJECT/local.properties"

if [ -z "$GRADLE_PATH" ]; then
  GRADLE_PATH="$PROJECT/gradlew"
  chmod +x "$GRADLE_PATH"
fi
ARGS=(--no-daemon --max-workers=1 '-Dorg.gradle.jvmargs=-Xmx1536m -Dfile.encoding=UTF-8'
      '-Pkotlin.compiler.execution.strategy=in-process' "-PpersonalApplicationId=$APP_ID" assembleRelease)
if [ "$OFFLINE" -eq 1 ]; then ARGS=(--offline "${ARGS[@]}"); fi
(
  cd "$PROJECT"
  "$GRADLE_PATH" "${ARGS[@]}"
)

APK="$PROJECT/app/build/outputs/apk/release/app-release.apk"
"$SDK_PATH/build-tools/35.0.0/apksigner" verify --verbose --print-certs "$APK"
cp "$APK" "$OUT/motonav-$VERSION-android.apk"
unset MOTONAV_SIGN_PASSWORD
echo "Done: $OUT"
echo "Package: $APP_ID"
echo "SHA1: $FINGERPRINT"
echo 'Back up android/personal.properties and the entire android/keystore folder. Never share them.'
