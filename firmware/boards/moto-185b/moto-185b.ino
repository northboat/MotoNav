// MotoNav 板级适配：微雪 ESP32-S3-Touch-LCD-1.85B Rev1.1（ST77916 物理 360x360 / BQ27220 / CST816）
// 逻辑画布仍是 466x466，推屏时由 PortScale 统一缩放到 360 并顺带处理旋转。
// 公共业务逻辑在 common/motonav.ino，板级接口见 common/board_ports.h。
#include <Arduino.h>
#include "Arduino_GFX_Library.h"
#include "board_pins.h"
#include "board_ports.h"
#include <Wire.h>
#include <driver/spi_master.h>
#include "TouchDrv.hpp"
#include "GaugeDrv.hpp"
#include "panel_scale.h"
#include "panel.h"

// ================= 面板与总线 =================
Arduino_DataBus *bus = new Arduino_ESP32QSPI(
  LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3, true);
Board185BPanel *panel = new Board185BPanel(bus);
Arduino_G *boardPanel = panel;
PortScale portScale;
static bool backlightPWM = false;

// 背光在面板初始化前必须熄掉，避免上电闪白；建立 PWM 失败就退回开关控制
bool boardDisplayPreInit() {
  pinMode(LCD_BL, OUTPUT);
  digitalWrite(LCD_BL, LOW);
  backlightPWM = ledcAttach(LCD_BL, 20000, 8);
  return true;
}
void boardBrightness(uint8_t value) {
  if (backlightPWM) ledcWrite(LCD_BL, value);
  else digitalWrite(LCD_BL, value > 0 ? HIGH : LOW);
}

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

// 1.85B 以物理分辨率传输；整套原界面统一缩放，圆屏方向也在同一步转换。
void fastPush(const uint16_t *fb) {
  panel->startWrite();panel->writeAddrWindow(0,0,PANEL_WIDTH,PANEL_HEIGHT);panel->endWrite();
  spi_device_acquire_bus(fastDev,portMAX_DELAY);digitalWrite(LCD_CS,LOW);
  static spi_transaction_ext_t tr[2];
  uint32_t sent=0,total=PANEL_WIDTH*PANEL_HEIGHT;int bi=0,inflight=0;bool first=true;
  while(sent<total) {
    uint32_t count=min((uint32_t)FAST_PIX,total-sent);
    if(inflight==2){spi_transaction_t* result;spi_device_get_trans_result(fastDev,&result,portMAX_DELAY);inflight--;}
    uint16_t* out=(uint16_t*)fastBuf[bi];
    int y=sent/PANEL_WIDTH,x=sent%PANEL_WIDTH;
    for(uint32_t i=0;i<count;i++) {
      uint16_t pixel=portScale.pixel(fb,x,y,screenRot,rotFree,rotCos,rotSin);
      out[i]=(uint16_t)((pixel>>8)|(pixel<<8));
      if(++x==PANEL_WIDTH){x=0;y++;}
    }
    spi_transaction_ext_t& t=tr[bi];memset(&t,0,sizeof(t));
    if(first){t.base.flags=SPI_TRANS_MODE_QIO;t.base.cmd=0x32;t.base.addr=0x002C00;first=false;}
    else t.base.flags=SPI_TRANS_MODE_QIO|SPI_TRANS_VARIABLE_CMD|SPI_TRANS_VARIABLE_ADDR|SPI_TRANS_VARIABLE_DUMMY;
    t.base.tx_buffer=fastBuf[bi];t.base.length=count*16;
    spi_device_queue_trans(fastDev,(spi_transaction_t*)&t,portMAX_DELAY);
    inflight++;bi^=1;sent+=count;
  }
  while(inflight){spi_transaction_t* result;spi_device_get_trans_result(fastDev,&result,portMAX_DELAY);inflight--;}
  digitalWrite(LCD_CS,HIGH);spi_device_release_bus(fastDev);
}

bool boardFlushInit() { return fastFlushInit(); }
bool boardFastFlush() { return fastDev != nullptr; }

// 1.85B 以物理分辨率传输；没有 DMA 通道时也要缩放，不能把 466 直接写到 360 面板
void boardPushFrame(const uint16_t *fb) {
  if (!fb) return;
  if (fastDev) { fastPush(fb); return; }
  static uint16_t *physical = nullptr;
  if (!physical) physical = (uint16_t *)ps_malloc(PANEL_WIDTH * PANEL_HEIGHT * 2);
  if (physical) {
    for (int y = 0; y < PANEL_HEIGHT; y++)
      for (int x = 0; x < PANEL_WIDTH; x++)
        physical[y * PANEL_WIDTH + x] = portScale.pixel(fb, x, y, screenRot, rotFree, rotCos, rotSin);
    panel->draw16bitRGBBitmap(0, 0, physical, PANEL_WIDTH, PANEL_HEIGHT);
  } else {
    uint16_t row[PANEL_WIDTH];
    for (int y = 0; y < PANEL_HEIGHT; y++) {
      for (int x = 0; x < PANEL_WIDTH; x++) row[x] = portScale.pixel(fb, x, y, screenRot, rotFree, rotCos, rotSin);
      panel->draw16bitRGBBitmap(0, y, row, PANEL_WIDTH, 1);
    }
  }
}

// ================= 电源：BQ27220 电量计（只读取，不改写充电或电池参数）=================
GaugeBQ27220 batteryGauge;
bool boardPowerBegin() {
  bool ok = batteryGauge.begin(Wire, IIC_SDA, IIC_SCL);
  Serial.println(ok ? "BQ27220 ok" : "BQ27220 not found (navigation continues)");
  return ok;
}

bool boardPowerRefresh(BoardBattery &out) {
  if (!batteryGauge.refresh()) return false;
  int voltage = batteryGauge.getVoltage();
  out.present = batteryGauge.getBatteryStatus().isBatteryPresent() && voltage >= 2000 && voltage <= 5000;
  int pct = out.present ? (int)batteryGauge.getStateOfCharge() : -1;
  if (pct > 100) pct = -1;
  out.percent = pct;
  out.millivolts = out.present ? voltage : 0;
  out.charging = out.present && batteryGauge.isCharging();
  out.usb = out.charging;   // BQ27220 没有独立 VBUS 状态，只能在确认充电时报告外部供电
  return true;
}

// ================= 触摸：CST816 =================
TouchDrvCST816 touch;
bool boardTouchBegin() {
  touch.setPins(TP_RESET, TP_INT);
  bool ok = touch.begin(Wire, CST816_SLAVE_ADDRESS, IIC_SDA, IIC_SCL);
  if (ok) touch.disableAutoSleep();
  return ok;
}

// 物理坐标 360 反算回逻辑画布 466
uint8_t boardTouchRead(int16_t *x, int16_t *y, uint8_t n) {
  uint8_t got = touch.getPoint(x, y, n);
  if (got > 0) { x[0] = PortScale::touch(x[0]); y[0] = PortScale::touch(y[0]); }
  return got;
}
