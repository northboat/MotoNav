# 开发代理约定

给自动化代理和新接手开发看的快速约定。细节以 `README.md`、`docs/development.md`、`docs/build-and-release.md` 为准。

## 当前基线

- App：`8.4.1`（versionCode 117）
- 固件：1.75 为 `v7.8.11`，1.85B 为 `v7.8.11-185B`
- 发布版默认 `DBG_SNAP=0`；抓图调试版用 `-DDBG_SNAP=1`，不要改源码里的默认值
- 展示素材只在 `docs/assets/`，截图只用 `docs/assets/screens/round/`；不要再建 `docs/media/`
- `release/` 与 `firmware/dist/` 被 `.gitignore` 忽略，GitHub Release 资产需要手动上传

## 目录职责

- `android/`：Android App；打包入口在 `scripts/build/`
- `firmware/common/`：两块板共用的固件逻辑
- `firmware/boards/moto-175/`、`firmware/boards/moto-185b/`：板级差异
- `scripts/build/`：构建脚本（App 与固件）
- `scripts/debug/`：调试抓图与串口命令工具
- `docs/`：说明文档、待办与素材来源；不放大体积二进制素材

## 常用命令

```sh
# macOS 打包 Android App
./scripts/build/build.sh

# Windows 打包 Android App
.\scripts\build\build.ps1

# Windows 构建固件
pwsh ./scripts/build/firmware-build.ps1 -Board 175
pwsh ./scripts/build/firmware-build.ps1 -Board 185b -PanelVariant 0

# 调试抓图（自动用 DBG_SNAP=1 编译并烧录）
python3 scripts/debug/shots.py /dev/cu.usbmodem1101 -o shots --flash
python3 scripts/debug/snap.py /dev/cu.usbmodem1101 snapinfo
```

## 发版命名

- APK：`motonav-<App 版本>-android.apk`
- 固件整片包：`motonav-<App 版本>-ESP32S3-<固件版本号>-<板型>-full.bin`，固件版本号不带板型后缀（两块板都用 `7.8.11`），板型写 `175` / `185b`；例如 `motonav-8.4.1-ESP32S3-7.8.11-175-full.bin`
- `SHA256SUMS` 必须和 Release 资产在同一次发版中更新
- `factory-esp32s3-32mb-2026-12-03.bin` 是历史出厂备份，不是项目构建产物，不要重新生成

## 文档同步清单

改动版本号、板型、脚本路径或 Release 文件名时，至少检查并同步：

- `README.md`
- `docs/development.md`
- `docs/build-and-release.md`
- `docs/TODO.md`
- `docs/agents.md`
- `release/SHA256SUMS`

## 提交风格

沿用历史单行格式：`--story=...`、`--bug=...`、`--other=...`。一个提交只做一类事；不要顺手改版本号，除非用户明确要求。

## 不要动的东西

- 不要删除 `LICENSE.md`：项目自有非商业使用条款
- 不要删除 `NOTICE-THIRD-PARTY`：仓库包含 Gradle Wrapper，需要保留第三方声明
- 不要恢复 `docs/media/`、旧展示页 `docs/showcase.html` 或 `export-manifest.json`
- 不要把调试版固件当发布版上传；发布版必须 `DBG_SNAP=0`
