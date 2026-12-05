// MotoNav 板级适配：微雪 ESP32-S3-Touch-AMOLED-1.75（CO5300 466x466 / AXP2101 / CST92xx）
// 公共业务逻辑在 common/motonav.ino，板级接口见 common/board_ports.h。
// 这个文件是主 sketch：编译时排在拼接结果最前面，公共层可以使用这里定义的对象。
#include <Arduino.h>
#include "Arduino_GFX_Library.h"
#include "board_pins.h"
#include "board_ports.h"
#include <Wire.h>
#include <driver/spi_master.h>
#include "TouchDrvCSTXXX.hpp"

// ================= 面板与总线 =================
// v2.6 第 7 个参数 true = 总线可共享（快速刷屏要和它轮流使用数据线）
Arduino_DataBus *bus = new Arduino_ESP32QSPI(
  LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3, true);
Arduino_CO5300 *panel = new Arduino_CO5300(
  bus, LCD_RESET, 0, LCD_WIDTH, LCD_HEIGHT, 6, 0, 0, 0);
Arduino_G *boardPanel = panel;

bool boardDisplayPreInit() { return true; }        // 1.75 背光随面板供电，没有独立背光脚
void boardBrightness(uint8_t value) { panel->setBrightness(value); }

// ================= 快速刷屏 =================
// ---- v2.6 快速刷屏：自己往屏幕数据线上排队发送，两块缓冲轮流用（一块在传、一块在准备）----
#define FAST_PIX 4096                     // 每段像素数（8KB）
spi_device_handle_t fastDev = nullptr;
uint8_t *fastBuf[2] = {nullptr, nullptr};

bool fastFlushInit() {
  spi_device_interface_config_t dc;
  memset(&dc, 0, sizeof(dc));
  dc.command_bits = 8;
  dc.address_bits = 24;
  dc.mode = 0;
  dc.clock_source = SPI_CLK_SRC_DEFAULT;
  dc.clock_speed_hz = qspiMHz * 1000000;
  dc.spics_io_num = -1;                   // 片选自己控制（和屏幕库一样）
  dc.flags = SPI_DEVICE_HALFDUPLEX;
  dc.queue_size = 2;
  if (spi_bus_add_device(SPI2_HOST, &dc, &fastDev) != ESP_OK) { fastDev = nullptr; return false; }
  for (int i = 0; i < 2; i++) {
    fastBuf[i] = (uint8_t *)heap_caps_aligned_alloc(16, FAST_PIX * 2, MALLOC_CAP_DMA);
    if (!fastBuf[i]) { fastDev = nullptr; return false; }
  }
  return true;
}

// v7.7 RGB565 拆成 0x0GGRRBB 形式（绿、红、蓝之间留空），一次乘法就能三个颜色一起按权重混合
static inline uint32_t rgbSpread(uint16_t c) { return ((uint32_t)c | ((uint32_t)c << 16)) & 0x07E0F81Fu; }

void fastPush(const uint16_t *fb) {
  panel->startWrite();
  panel->writeAddrWindow(0, 0, LCD_WIDTH, LCD_HEIGHT);   // 设置写入区域（整屏）+ 写显存命令
  panel->endWrite();
  spi_device_acquire_bus(fastDev, portMAX_DELAY);
  digitalWrite(LCD_CS, LOW);
  static spi_transaction_ext_t tr[2];
  const uint32_t total = (uint32_t)LCD_WIDTH * LCD_HEIGHT;
  uint32_t sent = 0;
  int bi = 0, inflight = 0;
  bool first = true;
  while (sent < total) {
    uint32_t l = total - sent;
    if (l > FAST_PIX) l = FAST_PIX;
    if (inflight == 2) {                                  // 两块都在传：等最早那块传完再复用
      spi_transaction_t *r;
      spi_device_get_trans_result(fastDev, &r, portMAX_DELAY);
      inflight--;
    }
    // 拷贝并交换高低字节（屏幕要高字节在前）
    if (rotFree) {
      // v6.4 任意角度：屏幕上的点 (px,py) 取画布上转过去的点；圆外面涂黑
      uint16_t *d16 = (uint16_t *)fastBuf[bi];
      const int W = LCD_WIDTH, C = LCD_WIDTH / 2;
      int py = sent / W, px = sent - py * W;
      int32_t fx = 0, fy = 0;
      int xs = 0, xe = -1;
      bool rowInit = false;
      for (uint32_t i = 0; i < l; i++) {
        if (!rowInit) {
          int hw = rotSpan[py];
          xs = C - hw; xe = C + hw;
          // 以像素中心算（屏幕宽 466 是双数，正中心在 232.5）：dx2、dy2 是离中心距离的 2 倍
          int dx2 = 2 * px - (W - 1), dy2 = 2 * py - (W - 1);
          // 源点 = (dx·cos + dy·sin, −dx·sin + dy·cos) + 中心；+0.5 四舍五入
          fx = ((dx2 * rotCos + dy2 * rotSin) >> 1) + ((W - 1) << 15) + 32768;
          fy = ((-dx2 * rotSin + dy2 * rotCos) >> 1) + ((W - 1) << 15) + 32768;
          rowInit = true;
        }
        uint16_t v = 0;
        if (px >= xs && px <= xe) {
          // v7.7 双线性插值：取周围 4 个点按距离混合（以前只取最近的一个点，斜着转时字的笔画粗细不均、发糊）
          int32_t bx = fx - 32768, by = fy - 32768;          // 去掉“四舍五入”的 0.5，换成小数部分当权重
          int sx = bx >> 16, sy = by >> 16;
          if ((unsigned)sx < (unsigned)(W - 1) && (unsigned)sy < (unsigned)(W - 1)) {
            const uint16_t *r0 = fb + sy * W + sx, *r1 = r0 + W;
            uint32_t ax = (bx >> 11) & 31, ay = (by >> 11) & 31;   // 0~31 的权重
            uint32_t a = rgbSpread(r0[0]), b = rgbSpread(r0[1]), c = rgbSpread(r1[0]), d = rgbSpread(r1[1]);
            uint32_t top = ((a * (32 - ax) + b * ax) >> 5) & 0x07E0F81Fu;
            uint32_t bot = ((c * (32 - ax) + d * ax) >> 5) & 0x07E0F81Fu;
            uint32_t m = ((top * (32 - ay) + bot * ay) >> 5) & 0x07E0F81Fu;
            v = (uint16_t)(m | (m >> 16));
          } else {
            int nx = fx >> 16, ny = fy >> 16;                 // 画布最边上一圈：还按最近的点取
            if ((unsigned)nx < (unsigned)W && (unsigned)ny < (unsigned)W) v = fb[ny * W + nx];
          }
        }
        d16[i] = (uint16_t)((v >> 8) | (v << 8));
        fx += rotCos; fy -= rotSin;
        if (++px == W) { px = 0; py++; rowInit = false; }
      }
    } else if (screenRot == 0) {
      const uint32_t *src = (const uint32_t *)(fb + sent);
      uint32_t *dst = (uint32_t *)fastBuf[bi];
      for (uint32_t i = 0; i < l / 2; i++) {
        uint32_t v = src[i];
        dst[i] = ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);
      }
    } else {
      // v6.2 转向：屏幕上第 j 个像素取画布上转过去的那个位置
      uint16_t *d16 = (uint16_t *)fastBuf[bi];
      const uint32_t W = LCD_WIDTH, N = (uint32_t)LCD_WIDTH * LCD_HEIGHT;
      uint32_t py = sent / W, px = sent - py * W;
      for (uint32_t i = 0; i < l; i++) {
        uint32_t idx;
        if (screenRot == 2) idx = N - 1 - (sent + i);
        else if (screenRot == 1) idx = (W - 1 - px) * W + py;
        else idx = px * W + (W - 1 - py);
        uint16_t v = fb[idx];
        d16[i] = (uint16_t)((v >> 8) | (v << 8));
        if (++px == W) { px = 0; py++; }
      }
    }
    spi_transaction_ext_t &t = tr[bi];
    memset(&t, 0, sizeof(t));
    if (first) {
      t.base.flags = SPI_TRANS_MODE_QIO;
      t.base.cmd = 0x32;
      t.base.addr = 0x003C00;
      first = false;
    } else {
      t.base.flags = SPI_TRANS_MODE_QIO | SPI_TRANS_VARIABLE_CMD | SPI_TRANS_VARIABLE_ADDR | SPI_TRANS_VARIABLE_DUMMY;
    }
    t.base.tx_buffer = fastBuf[bi];
    t.base.length = l * 16;
    spi_device_queue_trans(fastDev, (spi_transaction_t *)&t, portMAX_DELAY);
    inflight++;
    bi ^= 1;
    sent += l;
  }
  while (inflight) {
    spi_transaction_t *r;
    spi_device_get_trans_result(fastDev, &r, portMAX_DELAY);
    inflight--;
  }
  digitalWrite(LCD_CS, HIGH);
  spi_device_release_bus(fastDev);
}

bool boardFlushInit() { return fastFlushInit(); }
bool boardFastFlush() { return fastDev != nullptr; }
void boardPushFrame(const uint16_t *fb) {
  if (!fb) return;
  if (fastDev) fastPush(fb);
  else panel->draw16bitRGBBitmap(0, 0, fb, LCD_WIDTH, LCD_HEIGHT);
}

// ================= 电源：AXP2101（和触摸屏共用 I2C，地址 0x34）=================
#define PMU_ADDR 0x34
int pmuRead(uint8_t reg) {
  Wire.beginTransmission(PMU_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom((uint8_t)PMU_ADDR, (uint8_t)1) != 1) return -1;
  return Wire.read();
}
void pmuSetBit(uint8_t reg, uint8_t bit) {
  int v = pmuRead(reg);
  if (v < 0 || (v & (1 << bit))) return;
  Wire.beginTransmission(PMU_ADDR);
  Wire.write(reg);
  Wire.write((uint8_t)(v | (1 << bit)));
  Wire.endTransmission();
}

// 开机时调一次：只打开电量计、电池检测、电池电压测量，不动任何供电设置
bool boardPowerBegin() {
  if (pmuRead(0x00) < 0) return false;
  pmuSetBit(0x18, 3);                  // 电量计
  pmuSetBit(0x68, 0);                  // 电池检测
  pmuSetBit(0x30, 0);                  // 电池电压测量
  return true;
}

bool boardPowerRefresh(BoardBattery &out) {
  int s1 = pmuRead(0x00), s2 = pmuRead(0x01);
  if (s1 < 0 || s2 < 0) return false;
  out.present = (s1 >> 3) & 1;
  out.percent = -1;
  out.millivolts = 0;
  if (out.present) {
    int v = pmuRead(0xA4);
    if (v >= 0 && v <= 100) out.percent = v;
    int h = pmuRead(0x34), l = pmuRead(0x35);
    if (h >= 0 && l >= 0) out.millivolts = ((h & 0x1F) << 8) | l;
  }
  out.charging = out.present && ((s2 >> 5) & 3) == 1;
  out.usb = ((s1 >> 5) & 1) && !((s2 >> 3) & 1);
  return true;
}

// ================= 触摸：CST92xx =================
TouchDrvCST92xx touch;
bool boardTouchBegin() {
  touch.setPins(TP_RESET, TP_INT);
  return touch.begin(Wire, 0x5A, IIC_SDA, IIC_SCL);
}
uint8_t boardTouchRead(int16_t *x, int16_t *y, uint8_t n) { return touch.getPoint(x, y, n); }
