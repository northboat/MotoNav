# MotoNav

## 出处

本仓库源自原作者阿鬼公开的项目，从 8.3.19 版本分岔。已保留原作者信息和收款码（见根目录 `index.html` 展示页）；**收款码属于原作者，不属于本项目维护者**。仅供个人非商业使用与学习交流。

Android 手机配合 ESP32-S3 圆屏的导航项目。当前 App 8.4.1，微雪圆屏固件 7.8.11。

**原项目借助 AI 辅助开发，实际上是 Claude 辅助，由个人进行需求设计、设备验证和迭代。仅供个人非商业使用与学习交流，禁止未经许可的商业使用及转售。**

<p align="center"><img src="docs/assets/screens/round/nav.png" width="320" alt="MotoNav 圆屏导航界面"></p>

**上图为真实导航中的圆屏截图**，从 466×466 帧缓冲导出后统一裁成圆形。手机负责定位、路线与数据处理，圆屏展示导航、天气和音乐控制信息。

## 装到车上是什么样

> 车把安装实拍待补充。

手机支架可参考下面的通用方案：手机背贴 + 车把底座，旋转取放。仅为安装方式示意，不代表推荐特定品牌；具体支架、供电和安装方式由使用者按车辆情况安排。

<img src="docs/assets/photos/phone-mount-reference.jpg" width="360" alt="手机支架套装参考：手机背贴与车把底座">

## 界面

以下截图由固件自身渲染，从 466×466 帧缓冲导出后统一裁成圆形并按视觉占比轻微缩放。导航与巡航两页来自手机连接后的真实导航数据；其余页面的天气、曲目等为演示注入的示例值。

| 导航 | 天气主页 | 降水与空气 |
| :---: | :---: | :---: |
| <img src="docs/assets/screens/round/nav.png" width="240" alt="导航界面"> | <img src="docs/assets/screens/round/weather.png" width="240" alt="天气主页"> | <img src="docs/assets/screens/round/rainair.png" width="240" alt="降水与空气"> |
| 真实导航：转向箭头、剩余距离、路线、车速与行程环 | 实况、未来五小时预报与天气图标 | 短时降水柱状图与空气质量指数 |

| 音乐控制 | 天气预警 | 启动就绪 |
| :---: | :---: | :---: |
| <img src="docs/assets/screens/round/music.png" width="240" alt="音乐控制"> | <img src="docs/assets/screens/round/alerts.png" width="240" alt="天气预警"> | <img src="docs/assets/screens/round/ready.png" width="240" alt="启动就绪"> |
| 曲目、歌手，上一首、播放/暂停、下一首 | 预警标题、级别与简要说明 | 像素风骑手、时间与连接状态 |

| 全屏表盘 | 巡航 |
| :---: | :---: |
| <img src="docs/assets/screens/round/clock.png" width="240" alt="全屏表盘"> | <img src="docs/assets/screens/round/cruise.png" width="240" alt="巡航页"> |
| 首页上滑切换，刻度、指针、星期与日期 | 真实巡航：车速、方向与巡航状态 |

三个主页面横向滑动切换，首页与天气页支持上下滑动切换子页。截图只反映界面静态布局，动画与滑动手感需要在设备上体验。

## 地图风格

同一段真实导航，切换地图配色后分别从帧缓冲导出并裁成圆形。底图只提供色块与网格，没有街道细节；这些图用来看配色与路线辨识度，不代表完整地图渲染。

| 原版 | 罪恶都市 | GTA5 |
| :---: | :---: | :---: |
| <img src="docs/assets/screens/round/map-classic.png" width="240" alt="原版地图风格"> | <img src="docs/assets/screens/round/map-vice.png" width="240" alt="罪恶都市地图风格"> | <img src="docs/assets/screens/round/map-gta.png" width="240" alt="GTA5 地图风格"> |

| 赛博霓虹 | 极简黑白 | 龙珠雷达 |
| :---: | :---: | :---: |
| <img src="docs/assets/screens/round/map-neon.png" width="240" alt="赛博霓虹地图风格"> | <img src="docs/assets/screens/round/map-mono.png" width="240" alt="极简黑白地图风格"> | <img src="docs/assets/screens/round/map-dragon.png" width="240" alt="龙珠雷达地图风格"> |

[查看完整素材说明](docs/assets-sources.md) · [打开离线展示页](index.html)

## 支持的硬件

- **Waveshare ESP32-S3-Touch-AMOLED-1.75**，466×466 AMOLED。本页截图来自这块板。
- **Waveshare ESP32-S3-Touch-LCD-1.85B**，圆形 360×360，逻辑画布仍是 466×466（ST77916 面板 / BQ27220 电量计 / CST816 触摸）。面板有批次差异，构建时用 `-PanelVariant 0/1/2` 选择初始化序列。

两块板共用 `firmware/common/` 公共层，板级代码分别在 `firmware/boards/moto-175/` 与 `firmware/boards/moto-185b/`，固件版本同为 7.8.11。M5Stack StopWatch 不包含在本仓库。

## 功能

地图、路线、转向提醒、车速、行程环、巡航、音乐控制和品牌开机动画；保留摩托车、驾车、自行车的路线分享处理。高德网页无法还原原路线时，按界面提示处理，不保证所有分享链接都能还原。

天气改用和风天气：实况、未来五小时预报、短时降水、空气质量和官方预警。圆屏天气页轻点循环显示主页、降水/空气、预警摘要；手机可查看完整详情及来源。仍按查看天气触发查询，并使用缓存，不在导航后台持续轮询天气。

## 从源码构建

脚本按用途放在两个目录：`scripts/build/` 负责打包 App 和编译固件，`scripts/debug/` 是抓图用的调试工具（正常使用不需要）。

### 前置准备

- 把仓库 ZIP **完整解压到较短的本地路径**；Windows 上路径过长会让 Gradle 失败。
- 不需要 Android Studio。首次打包会自动下载 JDK 21、Android SDK 命令行工具、Gradle 和依赖。
- 首次运行需要联网，SDK 许可由官方工具提示，阅读后自行决定是否接受。
- 仓库不含个人签名与地图/天气凭据，这些由你自己生成和申请。国内网络访问部分官方下载站点可能需要额外配置。

### 1. 打包 Android App

| 系统 | 操作 |
| --- | --- |
| Windows | 双击 `scripts/build/build.bat` |
| macOS | 在仓库根目录执行 `./scripts/build/build.sh` |

产物在 `release/`：

- `motonav-<版本>-android.apk` — 安装包
- `Application-info.txt` — 本次生成的包名和签名 SHA1，配置高德 Key 时要用到

脚本首次运行会生成专属 applicationId 和签名。源码里的 `com.example.motonav` 只是命名空间，和最终安装包的 applicationId 不同。

已有 Java / SDK 时可以指定路径，避免重复下载：

```powershell
# Windows
.\scripts\build\build.ps1 -JavaPath 'D:\Tools\jdk-21' -SdkPath 'D:\Tools\android-sdk' -GradlePath 'D:\Tools\gradle\bin\gradle.bat'
```

```sh
# macOS
JAVA_PATH=/path/to/jdk-21 SDK_PATH=/path/to/android-sdk ./scripts/build/build.sh
```

依赖已缓存时追加 `-Offline`（Windows）或 `--offline`（macOS）。

**更新前必须备份 `android/personal.properties` 和整个 `android/keystore/` 文件夹。新版解压后先复制回这两项再打包，才能沿用包名、证书和地图绑定信息。不要把生成后的个人工程或证书公开上传。**

### 2. 配置地图与天气

安装 App 后，在首页进入对应配置页：

| 服务 | 填什么 | 用途 |
| --- | --- | --- |
| 高德 | Android 平台 SDK Key，绑定**实际安装包的包名和签名 SHA1** | 地图、搜索、算路、导航；必须用 `Application-info.txt` 里的值 |
| 天地图 | 按所用 HTTP 地图服务申请对应 Key | 仅在选用天地图底图或卫星风格时需要 |
| 和风 | 自己账号的 API Host + API Key | 实况、预报、分钟降水、空气质量、天气预警 |

凭据不内置。换包名或重新签名后要重新绑定高德 Key。服务权限、使用范围、请求额度、署名及计费以各服务商现行规则为准；天气与预警可能延迟，不替代官方最新发布。

### 3. 构建与烧录固件

`firmware/boards/moto-175/` 与 `firmware/boards/moto-185b/` 是两块板的板级工程，`firmware/third_party/` 是所需 Arduino 库。前置条件：Arduino CLI + Espressif ESP32 Arduino Core 3.3.10。Windows 一键构建传 `-Board 175` 或 `-Board 185b`（1.85B 再加 `-PanelVariant 0/1/2`）。

Windows 一键构建：

```powershell
pwsh ./scripts/build/firmware-build.ps1 -Board 175
```

macOS / Linux 的等价命令（以及原厂固件备份、烧录、配对）见 [构建、安装与发布文档](docs/build-and-release.md)。

产物在 `firmware/dist/moto-175/panel0/`：

- `*_app_0x10000.bin` — 已有相同板型与分区方案时的升级镜像
- `*_full_0x0.bin` — 首次安装的完整镜像，会覆盖原程序和设置，先备份

脚本可用 `-CliPath` / `-ConfigFile` 指定自己的 Arduino CLI 与配置。

### 4. 完整流程

从环境搭建到 APK/固件构建、原厂固件备份、烧录、配对使用和 Release 资产整理，见 [构建、安装与发布文档](docs/build-and-release.md)。

接手开发（代码改在哪、怎么编、怎么烧、怎么覆盖安装 APK、已知的坑）见 [开发上手文档](docs/development.md)；自动化代理约定见 [docs/agents.md](docs/agents.md)。

## 检查与验证范围

android/tests/run-tests.ps1 可运行巡航计时、地图风格与区县格式检查。天气解析测试见 android/tests/QWeatherClientTest.java，需要完成 App 编译、Kotlin 运行库及 org.json 测试运行库。

App 与 1.75 / 1.85B 固件均已完成编译验证，接口示例数据解析检查通过；公开命名空间导出已构建验证。上方界面截图由固件在实机（Waveshare ESP32-S3-Touch-AMOLED-1.75）上渲染并导出，其中导航、巡航与地图风格图为真实导航中的数据，其余页面通过调试串口注入演示数据。软件检查与展示素材不代表独立路测或全场景验证通过。


## 依赖与许可

第三方许可集中在 `LICENSE-APACHE-2.0`（Apache 2.0 全文）和 `NOTICE-THIRD-PARTY`（Gradle 及随附组件的版权与许可声明），`firmware/third_party` 内各库另带自己的许可证。高德 SDK 通过构建依赖获取，地图/天气数据按服务商规则使用。品牌标识属于各自权利人。

项目自有代码及原创素材按 [非商业使用条款](LICENSE.md) 提供，不采用 MIT/Apache 等允许商业使用的许可。禁止未经许可倒卖源码、固件、安装包，或以付费代刷、打包销售、硬件捆绑销售等方式获利。第三方组件、地图和天气服务仍适用各自的许可及规则。
