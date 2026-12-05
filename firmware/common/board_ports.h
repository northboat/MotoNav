#pragma once
// 板级 <-> 公共层 的唯一接口。
// 公共层（motonav.ino）只依赖这里声明的符号；实现在 boards/moto-*/moto-*.ino。
// 编译时板级 .ino 是主 sketch（先拼接），公共层在后，因此板级可以用到公共层的全局状态，
// 反向只能走这个头文件。
#include <stdint.h>
#include "Arduino_GFX_Library.h"

// ---------------- 显示 ----------------
extern Arduino_G *boardPanel;              // 面板对象（画布输出目标），板级创建
bool boardDisplayPreInit();                // 面板初始化之前的板级动作（背光先拉低、PWM 等）
bool boardFlushInit();                     // 建立快速刷屏通道；false = 退回普通刷屏
bool boardFastFlush();                     // 快速通道是否可用（状态上报用）
void boardPushFrame(const uint16_t *fb);   // 整帧推屏（板级自行处理缩放 / 旋转 / DMA 兜底）
void boardBrightness(uint8_t value);       // 背光 0~255

// ---------------- 电源 ----------------
struct BoardBattery {
  bool present;
  int percent;        // -1 = 未知
  int millivolts;
  bool charging;
  bool usb;           // 有外部供电
};
bool boardPowerBegin();
bool boardPowerRefresh(BoardBattery &out);

// ---------------- 触摸 ----------------
bool boardTouchBegin();
uint8_t boardTouchRead(int16_t *x, int16_t *y, uint8_t n);

// ---------------- 编译期辅助 ----------------
// Arduino 会把所有 .ino 的函数原型插到拼接文件开头，而文字图片类型定义在公共层靠后，
// 所以这里先给个前向声明（板级文件最早包含本头文件）。
struct TextImg;

// ---------------- 公共层提供给板级的状态（定义在 motonav.ino）----------------
extern int qspiMHz;                        // 屏幕数据线速度（快速刷屏通道用）
extern int screenRot;                      // 0/1/2/3 = 0°/90°/180°/270°
extern bool rotFree;                       // 非 90° 整数倍
extern int32_t rotCos, rotSin;              // ×65536
extern int16_t rotSpan[];                   // 每行圆内半宽
