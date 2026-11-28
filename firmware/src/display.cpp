#include "display.h"

#include <Arduino.h>
#include <Wire.h>

#include "config.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_spd2010.h"

static esp_lcd_panel_handle_t panel;
static SemaphoreHandle_t sendDone;

static void ioExpanderWrite(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(IO_EXPANDER_ADDR);
  Wire.write(reg);
  Wire.write(value);
  Wire.endTransmission();
}

static bool IRAM_ATTR onSendDone(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *, void *) {
  BaseType_t woken = pdFALSE;
  xSemaphoreGiveFromISR(sendDone, &woken);
  return woken == pdTRUE;
}

bool displayInit() {
  sendDone = xSemaphoreCreateBinary();

  // Pulse the LCD and touch reset lines (expander pins 1 and 2).
  ioExpanderWrite(0x03, 0x00);  // all pins are outputs
  ioExpanderWrite(0x01, 0x00);
  delay(50);
  ioExpanderWrite(0x01, 0x03);
  delay(120);

  spi_bus_config_t bus = {};
  bus.sclk_io_num = pins::LCD_SCK;
  bus.data0_io_num = pins::LCD_D0;
  bus.data1_io_num = pins::LCD_D1;
  bus.data2_io_num = pins::LCD_D2;
  bus.data3_io_num = pins::LCD_D3;
  bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
  bus.max_transfer_sz = SCREEN * STRIP_ROWS * 2 + 64;
  bus.flags = SPICOMMON_BUSFLAG_MASTER;
  if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;

  esp_lcd_panel_io_spi_config_t io = {};
  io.cs_gpio_num = pins::LCD_CS;
  io.dc_gpio_num = -1;
  io.spi_mode = 3;
  io.pclk_hz = 40 * 1000 * 1000;
  io.trans_queue_depth = 10;
  io.on_color_trans_done = onSendDone;
  io.lcd_cmd_bits = 32;
  io.lcd_param_bits = 8;
  io.flags.quad_mode = 1;
  esp_lcd_panel_io_handle_t ioHandle;
  if (esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io, &ioHandle) != ESP_OK) return false;

  spd2010_vendor_config_t vendor = {};
  vendor.flags.use_qspi_interface = 1;
  esp_lcd_panel_dev_config_t dev = {};
  dev.reset_gpio_num = -1;
  dev.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB;
  dev.data_endian = LCD_RGB_DATA_ENDIAN_BIG;
  dev.bits_per_pixel = 16;
  dev.vendor_config = &vendor;
  if (esp_lcd_new_panel_spd2010(ioHandle, &dev, &panel) != ESP_OK) return false;

  esp_lcd_panel_reset(panel);
  esp_lcd_panel_init(panel);
  esp_lcd_panel_disp_on_off(panel, true);
  return true;
}

void displaySend(int x0, int y0, int x1, int y1, const uint16_t *pixels) {
  esp_lcd_panel_draw_bitmap(panel, x0, y0, x1, y1, pixels);
}

void displayWait() { xSemaphoreTake(sendDone, pdMS_TO_TICKS(200)); }
