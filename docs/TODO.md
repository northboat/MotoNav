# 待办

## 发版

- [ ] 上传 `release/motonav-8.4.1-ESP32S3-7.8.11-175-full.bin` 到 GitHub Release
- [ ] 同步上传/覆盖 `release/SHA256SUMS`
- [ ] APK 与 `Application-info.txt` 沿用现有文件；`factory-esp32s3-32mb-2026-12-03.bin` 是历史出厂备份，不重新生成

## 真机回归

- [ ] 天气页子页 1/2 向左滑向首页再弹回，不再带出导航页的摩托与猫猫
- [ ] 全屏表盘指针覆盖周几、日期和数字时钟，不被文字切开
- [ ] 导航页首次上下滑到表盘不再卡顿

## 板型

- [ ] 1.85B 实机验证（编译已通过；面板批次用 `-Board 185b -PanelVariant 0/1/2` 选择）
