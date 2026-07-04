#include <Arduino.h>
#include <math.h>
#include <string.h>
#include <time.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <FS.h>
#include <LittleFS.h>
#include <Arduino_GFX_Library.h>
#define U8G2_USE_LARGE_FONTS
#include <font/u8g2_font_cubic11_h_cjk.h>

#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_panel_ops.h"
#include "esp_heap_caps.h"

#define LCD_HOST SPI3_HOST

#define I2C_SDA 1
#define I2C_SCL 2
#define PCA9557_ADDR 0x19

#define LCD_MOSI 40
#define LCD_SCLK 41
#define LCD_DC 39
#define LCD_CS -1
#define LCD_RST -1
#define LCD_BL 42

#define BOOT_BUTTON 0

#define LCD_W 320
#define LCD_H 240
#define IMAGE_W 128
#define IMAGE_H 240
#define IMAGE_BYTES (IMAGE_W * IMAGE_H * 2)
#define IMAGE_PATH "/left_image.rgb565"
#define STOP_SLOTS 4
#define LABEL_W 132
#define LABEL_H 22
#define LABEL_BYTES (LABEL_W * LABEL_H * 2)
#define LABEL_BASELINE 17

#define SETUP_AP_SSID "ESP32-Bus-Setup"
#define SETUP_AP_PASS "12345678"
#define DNS_PORT 53

#define ETA_REFRESH_MS 30000UL
#define WIFI_CONNECT_TIMEOUT_MS 30000UL
#define BOOT_RUNTIME_HOLD_MS 1500UL

struct AppConfig {
  String wifiSsid;
  String wifiPass;
};

struct StopConfig {
  String route;
  String direction;
  String serviceType;
  String stopId;
  String stopName;
};

struct EtaSlot {
  String timeText;
  int minutes;
  time_t epoch;
  bool ready;
  bool error;
};

Preferences prefs;
WebServer server(80);
DNSServer dnsServer;
AppConfig cfg;
StopConfig stopCfg[STOP_SLOTS];
EtaSlot etaSlots[STOP_SLOTS];

esp_lcd_panel_io_handle_t lcdIo = NULL;
esp_lcd_panel_handle_t lcdPanel = NULL;
uint16_t *linebuf = NULL;
Arduino_Canvas *labelCanvas = NULL;

bool setupMode = false;
bool wifiReady = false;
bool etaReady = false;
String statusLine = "Booting";
String errorLine = "";
unsigned long lastEtaMs = 0;
unsigned long bootDownMs = 0;
File imageUploadFile;
size_t imageUploadBytes = 0;
bool imageUploadOk = false;
bool slotConfigured(int slot);
bool anyStopConfigured();
String asciiOnly(String text);
void drawUtf8Label(int x, int y, String text, uint16_t fg, uint16_t bg);

static const uint8_t FONT_5X7[][5] = {
  {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
  {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
  {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x14,0x08,0x3E,0x08,0x14},{0x08,0x08,0x3E,0x08,0x08},
  {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
  {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
  {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
  {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
  {0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},
  {0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
  {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x49,0x49,0x7A},
  {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
  {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
  {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
  {0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},
  {0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},{0x00,0x7F,0x41,0x41,0x00},
  {0x02,0x04,0x08,0x10,0x20},{0x00,0x41,0x41,0x7F,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40},
  {0x00,0x01,0x02,0x04,0x00},{0x20,0x54,0x54,0x54,0x78},{0x7F,0x48,0x44,0x44,0x38},{0x38,0x44,0x44,0x44,0x20},
  {0x38,0x44,0x44,0x48,0x7F},{0x38,0x54,0x54,0x54,0x18},{0x08,0x7E,0x09,0x01,0x02},{0x0C,0x52,0x52,0x52,0x3E},
  {0x7F,0x08,0x04,0x04,0x78},{0x00,0x44,0x7D,0x40,0x00},{0x20,0x40,0x44,0x3D,0x00},{0x7F,0x10,0x28,0x44,0x00},
  {0x00,0x41,0x7F,0x40,0x00},{0x7C,0x04,0x18,0x04,0x78},{0x7C,0x08,0x04,0x04,0x78},{0x38,0x44,0x44,0x44,0x38},
  {0x7C,0x14,0x14,0x14,0x08},{0x08,0x14,0x14,0x18,0x7C},{0x7C,0x08,0x04,0x04,0x08},{0x48,0x54,0x54,0x54,0x20},
  {0x04,0x3F,0x44,0x40,0x20},{0x3C,0x40,0x40,0x20,0x7C},{0x1C,0x20,0x40,0x20,0x1C},{0x3C,0x40,0x30,0x40,0x3C},
  {0x44,0x28,0x10,0x28,0x44},{0x0C,0x50,0x50,0x50,0x3C},{0x44,0x64,0x54,0x4C,0x44},{0x00,0x08,0x36,0x41,0x00},
  {0x00,0x00,0x7F,0x00,0x00},{0x00,0x41,0x36,0x08,0x00},{0x10,0x08,0x08,0x10,0x08}
};

uint16_t swap565(uint16_t value) {
  return (value << 8) | (value >> 8);
}

uint16_t color565(uint8_t r, uint8_t g, uint8_t b) {
  uint16_t value = ((b & 0xF8) << 8) | ((g & 0xFC) << 3) | (r >> 3);
  return swap565(value);
}

const uint16_t C_BLACK = 0x0000;
const uint16_t C_WHITE = 0xFFFF;
const uint16_t C_YELLOW = 0xFF07;
const uint16_t C_RED = 0x1F00;
const uint16_t C_GREEN = 0xE007;
const uint16_t C_BLUE = 0x00F8;
const uint16_t C_GRAY = 0x1084;
const uint16_t C_DARK = 0xE318;

void pca9557Write(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(PCA9557_ADDR);
  Wire.write(reg);
  Wire.write(value);
  Wire.endTransmission();
}

uint8_t pca9557Read(uint8_t reg) {
  Wire.beginTransmission(PCA9557_ADDR);
  Wire.write(reg);
  Wire.endTransmission(false);
  Wire.requestFrom(PCA9557_ADDR, 1);
  return Wire.available() ? Wire.read() : 0xFF;
}

void pca9557SetOutput(uint8_t bit, uint8_t level) {
  uint8_t data = pca9557Read(0x01);
  data = (data & ~(1 << bit)) | (level << bit);
  pca9557Write(0x01, data);
}

void lcdRect(int x, int y, int w, int h, uint16_t color) {
  if (!lcdPanel || !linebuf || w <= 0 || h <= 0) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > LCD_W) w = LCD_W - x;
  if (y + h > LCD_H) h = LCD_H - y;
  if (w <= 0 || h <= 0) return;

  for (int i = 0; i < w; i++) linebuf[i] = color;
  for (int row = y; row < y + h; row++) {
    esp_lcd_panel_draw_bitmap(lcdPanel, x, row, x + w, row + 1, linebuf);
  }
}

void lcdClear(uint16_t color = C_BLACK) {
  lcdRect(0, 0, LCD_W, LCD_H, color);
}

void drawChar(int x, int y, char c, uint16_t fg, uint16_t bg, int scale) {
  if (c < 32 || c > 126) c = '?';
  const uint8_t *bitmap = FONT_5X7[c - 32];

  if (bg != fg) {
    lcdRect(x, y, 6 * scale, 8 * scale, bg);
  }
  for (int col = 0; col < 5; col++) {
    uint8_t bits = bitmap[col];
    for (int row = 0; row < 7; row++) {
      if (bits & (1 << row)) {
        lcdRect(x + col * scale, y + row * scale, scale, scale, fg);
      }
    }
  }
}

void drawText(int x, int y, String text, uint16_t fg, uint16_t bg, int scale) {
  text.replace("’", "'");
  text.replace("–", "-");
  text.replace("—", "-");
  int cursor = x;
  int step = 6 * scale;
  for (size_t i = 0; i < text.length(); i++) {
    if (cursor > LCD_W - step) break;
    drawChar(cursor, y, text[i], fg, bg, scale);
    cursor += step;
  }
}

String asciiOnly(String value) {
  String out;
  for (size_t i = 0; i < value.length(); i++) {
    char c = value[i];
    if (c >= 32 && c <= 126) out += c;
  }
  if (out.length() == 0) out = "Bus Stop";
  return out;
}

void lcdRectRaw(int x, int y, int w, int h, uint16_t rawColor) {
  if (!lcdPanel || !linebuf || w <= 0 || h <= 0) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > LCD_W) w = LCD_W - x;
  if (y + h > LCD_H) h = LCD_H - y;
  if (w <= 0 || h <= 0) return;
  for (int i = 0; i < w; i++) linebuf[i] = rawColor;
  for (int row = y; row < y + h; row++) {
    esp_lcd_panel_draw_bitmap(lcdPanel, x, row, x + w, row + 1, linebuf);
  }
}

void drawImagePlaceholder() {
  for (int y = 0; y < IMAGE_H; y++) {
    uint8_t g = map(y, 0, IMAGE_H - 1, 235, 150);
    for (int x = 0; x < IMAGE_W; x++) {
      uint8_t b = map(x, 0, IMAGE_W - 1, 255, 180);
      uint8_t r = (x < IMAGE_W / 2) ? 210 : 245;
      linebuf[x] = color565(r, g, b);
    }
    esp_lcd_panel_draw_bitmap(lcdPanel, 0, y, IMAGE_W, y + 1, linebuf);
  }
  lcdRect(8, 10, 52, 6, C_WHITE);
  lcdRect(8, 20, 88, 4, C_WHITE);
  drawText(10, 42, "YOUR", C_WHITE, color565(70, 150, 210), 2);
  drawText(10, 66, "IMAGE", C_WHITE, color565(70, 150, 210), 2);
  drawText(10, 210, "SETUP / IMAGE", C_WHITE, color565(80, 130, 180), 1);
}

void drawLeftImage() {
  if (!LittleFS.exists(IMAGE_PATH)) {
    drawImagePlaceholder();
    return;
  }

  File f = LittleFS.open(IMAGE_PATH, "r");
  if (!f || f.size() != IMAGE_BYTES) {
    if (f) f.close();
    drawImagePlaceholder();
    return;
  }

  for (int y = 0; y < IMAGE_H; y++) {
    int want = IMAGE_W * 2;
    int got = f.read((uint8_t *)linebuf, want);
    if (got != want) break;
    esp_lcd_panel_draw_bitmap(lcdPanel, 0, y, IMAGE_W, y + 1, linebuf);
  }
  f.close();
}

String etaMinutesText(int minutes) {
  if (minutes <= 0) return "0";
  if (minutes >= 999) return "--";
  return String(minutes);
}

void drawUtf8Label(int x, int y, String text, uint16_t fg, uint16_t bg) {
  if (!labelCanvas) {
    drawText(x, y + 3, asciiOnly(text), fg, bg, 1);
    return;
  }

  if (text.length() == 0) text = "Bus Stop";
  labelCanvas->fillScreen(bg);
  labelCanvas->setFont(u8g2_font_cubic11_h_cjk);
  labelCanvas->setUTF8Print(true);
  labelCanvas->setTextSize(1);
  labelCanvas->setTextColor(fg, bg);
  labelCanvas->setCursor(0, LABEL_BASELINE);
  labelCanvas->print(text);

  uint16_t *fb = labelCanvas->getFramebuffer();
  if (!fb) {
    drawText(x, y + 3, asciiOnly(text), fg, bg, 1);
    return;
  }

  for (int row = 0; row < LABEL_H; row++) {
    memcpy(linebuf, fb + row * LABEL_W, LABEL_W * 2);
    esp_lcd_panel_draw_bitmap(lcdPanel, x, y + row, x + LABEL_W, y + row + 1, linebuf);
  }
}

int textPixelWidth(String text, int scale) {
  return text.length() * 6 * scale;
}

void drawRightAlignedText(int rightX, int y, String text, uint16_t fg, uint16_t bg, int scale) {
  int x = rightX - textPixelWidth(text, scale);
  if (x < IMAGE_W + 92) x = IMAGE_W + 92;
  drawText(x, y, text, fg, bg, scale);
}

void drawEtaRow(int row, int slot) {
  const int x0 = IMAGE_W;
  const int rowH = 50;
  int y = 15 + row * 52;
  uint16_t blue = color565(20, 80, 190);
  uint16_t pale = color565(246, 250, 255);
  uint16_t line = color565(205, 215, 225);

  lcdRect(x0 + 3, y, LCD_W - x0 - 3, rowH, pale);
  if (!slotConfigured(slot)) {
    lcdRect(x0 + 10, y + 26, LCD_W - x0 - 20, 2, line);
    return;
  }

  String route = stopCfg[slot].route;
  route.toUpperCase();
  String mins = etaSlots[slot].error || !etaSlots[slot].ready ? "--" : etaMinutesText(etaSlots[slot].minutes);

  drawText(x0 + 9, y + 1, route, C_BLACK, pale, 3);
  drawUtf8Label(x0 + 10, y + 27, stopCfg[slot].stopName, C_BLACK, pale);
  drawRightAlignedText(LCD_W - 7, y + 1, mins, blue, pale, 3);
  lcdRect(x0 + 5, y + rowH - 1, LCD_W - x0 - 10, 1, line);
}

void drawLandscapeEtaScreen() {
  uint16_t blue = color565(20, 80, 190);
  uint16_t red = color565(220, 20, 40);

  lcdClear(C_WHITE);
  drawLeftImage();
  lcdRect(IMAGE_W, 0, LCD_W - IMAGE_W, LCD_H, C_WHITE);
  lcdRect(IMAGE_W, 0, 3, LCD_H, blue);
  lcdRect(IMAGE_W + 3, 0, LCD_W - IMAGE_W - 3, 12, red);
  drawText(LCD_W - 43, 2, "min(s)", C_WHITE, red, 1);

  if (errorLine.length() > 0 && !anyStopConfigured()) {
    drawText(IMAGE_W + 12, 96, errorLine, C_RED, C_WHITE, 2);
  } else {
    for (int i = 0; i < STOP_SLOTS; i++) {
      drawEtaRow(i, i);
    }
  }

  lcdRect(IMAGE_W + 3, 224, LCD_W - IMAGE_W - 3, 16, color565(232, 238, 246));
  drawText(IMAGE_W + 8, 228, statusLine, C_GRAY, color565(232, 238, 246), 1);
}
void drawStatusScreen(String title, String line1, String line2, uint16_t color) {
  lcdClear();
  drawText(10, 20, title, color, C_BLACK, 2);
  drawText(10, 64, line1, C_WHITE, C_BLACK, 1);
  drawText(10, 84, line2, C_GRAY, C_BLACK, 1);
}

void drawEtaScreen() {
  drawLandscapeEtaScreen();
}
bool lcdBegin() {
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(400000);
  pca9557Write(0x01, 0x03);
  pca9557Write(0x03, 0xF8);

  ledcAttach(LCD_BL, 25000, 8);
  ledcWrite(LCD_BL, 0);

  linebuf = (uint16_t *)heap_caps_malloc(LCD_W * sizeof(uint16_t), MALLOC_CAP_DMA);
  if (!linebuf) return false;

  labelCanvas = new Arduino_Canvas(LABEL_W, LABEL_H, NULL);
  if (labelCanvas && labelCanvas->begin(GFX_SKIP_OUTPUT_BEGIN)) {
    labelCanvas->setFont(u8g2_font_cubic11_h_cjk);
    labelCanvas->setUTF8Print(true);
  } else {
    labelCanvas = NULL;
    Serial.println("Label canvas unavailable, ASCII fallback only");
  }

  spi_bus_config_t buscfg = {};
  buscfg.mosi_io_num = LCD_MOSI;
  buscfg.miso_io_num = -1;
  buscfg.sclk_io_num = LCD_SCLK;
  buscfg.quadwp_io_num = -1;
  buscfg.quadhd_io_num = -1;
  buscfg.max_transfer_sz = LCD_W * LCD_H * 2;
  esp_err_t ret = spi_bus_initialize(LCD_HOST, &buscfg, SPI_DMA_CH_AUTO);
  Serial.printf("spi_bus_initialize: 0x%x\n", ret);

  esp_lcd_panel_io_spi_config_t ioConfig = {};
  ioConfig.cs_gpio_num = LCD_CS;
  ioConfig.dc_gpio_num = LCD_DC;
  ioConfig.spi_mode = 0;
  ioConfig.pclk_hz = 80000000;
  ioConfig.trans_queue_depth = 10;
  ioConfig.lcd_cmd_bits = 8;
  ioConfig.lcd_param_bits = 8;
  ret = esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST, &ioConfig, &lcdIo);
  Serial.printf("new_panel_io: 0x%x\n", ret);

  esp_lcd_panel_dev_config_t panelConfig = {};
  panelConfig.reset_gpio_num = LCD_RST;
  panelConfig.rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR;
  panelConfig.bits_per_pixel = 16;
  ret = esp_lcd_new_panel_st7789(lcdIo, &panelConfig, &lcdPanel);
  Serial.printf("new_panel_st7789: 0x%x\n", ret);

  Serial.printf("panel_reset: 0x%x\n", esp_lcd_panel_reset(lcdPanel));
  pca9557SetOutput(0, 0);
  delay(120);
  Serial.printf("panel_init: 0x%x\n", esp_lcd_panel_init(lcdPanel));
  Serial.printf("swap_xy: 0x%x\n", esp_lcd_panel_swap_xy(lcdPanel, true));
  Serial.printf("mirror: 0x%x\n", esp_lcd_panel_mirror(lcdPanel, true, false));
  Serial.printf("invert: 0x%x\n", esp_lcd_panel_invert_color(lcdPanel, true));
  Serial.printf("display_on: 0x%x\n", esp_lcd_panel_disp_on_off(lcdPanel, true));
  return true;
}

String htmlEscape(String s) {
  s.replace("&", "&amp;");
  s.replace("<", "&lt;");
  s.replace(">", "&gt;");
  s.replace("\"", "&quot;");
  return s;
}

String jsonEscape(String s) {
  s.replace("\\", "\\\\");
  s.replace("\"", "\\\"");
  s.replace("\n", "\\n");
  s.replace("\r", "\\r");
  s.replace("\t", "\\t");
  return s;
}

String getFormValue(const String &name) {
  return server.hasArg(name) ? server.arg(name) : "";
}

String wifiStatusText() {
  if (WiFi.status() == WL_CONNECTED) {
    return "WiFi OK: " + WiFi.localIP().toString();
  }
  if (cfg.wifiSsid.length()) {
    return "未連接: " + cfg.wifiSsid;
  }
  return "未設定 WiFi";
}


bool slotConfigured(int slot) {
  return slot >= 0 && slot < STOP_SLOTS && stopCfg[slot].route.length() > 0 && stopCfg[slot].stopId.length() > 0;
}

bool anyStopConfigured() {
  for (int i = 0; i < STOP_SLOTS; i++) {
    if (slotConfigured(i)) return true;
  }
  return false;
}

bool loadConfig() {
  prefs.begin("buseta", true);
  cfg.wifiSsid = prefs.getString("ssid", "");
  cfg.wifiPass = prefs.getString("pass", "");

  for (int i = 0; i < STOP_SLOTS; i++) {
    String n = String(i);
    stopCfg[i].route = prefs.getString(("route" + n).c_str(), "");
    stopCfg[i].direction = prefs.getString(("dir" + n).c_str(), "outbound");
    stopCfg[i].serviceType = prefs.getString(("svc" + n).c_str(), "1");
    stopCfg[i].stopId = prefs.getString(("stop" + n).c_str(), "");
    stopCfg[i].stopName = prefs.getString(("name" + n).c_str(), "");
    etaSlots[i].ready = false;
    etaSlots[i].error = false;
    etaSlots[i].minutes = 999;
    etaSlots[i].timeText = "--";
  }

  if (!anyStopConfigured()) {
    stopCfg[0].route = prefs.getString("route", "");
    stopCfg[0].direction = prefs.getString("dir", "outbound");
    stopCfg[0].serviceType = prefs.getString("svc", "1");
    stopCfg[0].stopId = prefs.getString("stop", "");
    stopCfg[0].stopName = prefs.getString("name", "Home Stop");
  }

  prefs.end();
  return cfg.wifiSsid.length() > 0 && anyStopConfigured();
}

void saveConfig() {
  prefs.begin("buseta", false);
  prefs.putString("ssid", cfg.wifiSsid);
  prefs.putString("pass", cfg.wifiPass);
  for (int i = 0; i < STOP_SLOTS; i++) {
    String n = String(i);
    prefs.putString(("route" + n).c_str(), stopCfg[i].route);
    prefs.putString(("dir" + n).c_str(), stopCfg[i].direction.length() ? stopCfg[i].direction : "outbound");
    prefs.putString(("svc" + n).c_str(), stopCfg[i].serviceType.length() ? stopCfg[i].serviceType : "1");
    prefs.putString(("stop" + n).c_str(), stopCfg[i].stopId);
    prefs.putString(("name" + n).c_str(), stopCfg[i].stopName);
  }
  prefs.end();
}
String pageHeader(String title) {
  String page = R"HTML(
<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
)HTML";
  page += "<title>" + htmlEscape(title) + "</title>";
  page += R"HTML(
<style>
body{font-family:Arial,"Microsoft JhengHei",sans-serif;margin:0;background:#101820;color:#f6f7f9}
main{max-width:520px;margin:0 auto;padding:24px}
label{display:block;margin:14px 0 6px;color:#b9c2cf}
input,select,button{box-sizing:border-box;width:100%;font-size:16px;padding:12px;border-radius:8px;border:1px solid #334155}
input,select{background:#0b1220;color:#fff}
button,.button{display:block;text-align:center;text-decoration:none;background:#facc15;color:#111827;border:0;font-weight:700;margin-top:14px;border-radius:8px;padding:12px}
.secondary{background:#334155;color:#f8fafc}.danger{background:#ef4444;color:white}
.card{background:#172233;border:1px solid #27364a;border-radius:12px;padding:18px;margin-top:14px}
.msg{color:#86efac;margin-bottom:12px}.err{color:#fca5a5}.hint{color:#94a3b8;font-size:14px;line-height:1.5}
a{color:#93c5fd}.row{display:grid;grid-template-columns:1fr 1fr;gap:10px}.small{font-size:13px}
</style></head><body><main>
)HTML";
  page += "<h1>" + htmlEscape(title) + "</h1>";
  return page;
}

String pageFooter() {
  return "</main></body></html>";
}

String homePage(String message = "") {
  String page = pageHeader("巴士到站顯示器設定");
  page += "<div class='card'>";
  if (message.length()) page += "<div class='msg'>" + htmlEscape(message) + "</div>";
  page += "<p class='hint'>目前狀態：" + htmlEscape(wifiStatusText()) + "</p>";
  page += "<a class='button' href='/wifi'>Wi-Fi 設定</a>";
  page += "<a class='button secondary' href='/route'>巴士路線設定</a>";
  page += "<a class='button secondary' href='/image'>圖片設定</a>";
  page += "<form method='post' action='/clear'><button class='danger' type='submit'>清除所有設定</button></form>";
  page += "<p class='hint'>手機連接熱點 <b>ESP32-Bus-Setup</b> 後，打開 <a href='http://192.168.4.1'>http://192.168.4.1</a>。</p>";
  page += "</div>";
  page += pageFooter();
  return page;
}

String wifiPage(String message = "", bool isError = false) {
  String page = pageHeader("Wi-Fi 設定");
  page += "<div class='card'>";
  if (message.length()) page += String("<div class='") + (isError ? "err" : "msg") + "'>" + htmlEscape(message) + "</div>";
  page += "<p class='hint'>目前狀態：" + htmlEscape(wifiStatusText()) + "</p>";
  page += "<form method='post' action='/savewifi'>";
  page += "<label>家中 Wi-Fi 名稱 SSID</label><input name='ssid' value='" + htmlEscape(cfg.wifiSsid) + "' required>";
  page += "<label>Wi-Fi 密碼</label><input name='pass' type='password' value='" + htmlEscape(cfg.wifiPass) + "'>";
  page += "<button type='submit'>儲存並連接 Wi-Fi</button></form>";
  page += "<a class='button secondary' href='/'>返回主選單</a>";
  page += "</div>";
  page += pageFooter();
  return page;
}

String routePage(String message = "", bool isError = false) {
  String page = pageHeader("巴士路線設定");
  page += R"HTML(
<style>
.slotCard{border:1px solid #334155;border-radius:10px;padding:14px;margin:12px 0;background:#111827}
.slotTitle{font-weight:700;color:#facc15;margin-bottom:8px}
</style>
)HTML";
  page += "<div class='card'>";
  if (message.length()) page += String("<div class='") + (isError ? "err" : "msg") + "'>" + htmlEscape(message) + "</div>";
  page += "<p class='hint'>目前 Wi-Fi：" + htmlEscape(wifiStatusText()) + "</p>";
  if (WiFi.status() != WL_CONNECTED) {
    page += "<p class='err'>請先完成 Wi-Fi 設定，否則不能自動載入站位。</p>";
  }
  page += "<form id='routeForm' method='post' action='/saveroute'>";

  for (int i = 0; i < STOP_SLOTS; i++) {
    String n = String(i);
    String dirOutbound = stopCfg[i].direction != "inbound" ? "selected" : "";
    String dirInbound = stopCfg[i].direction == "inbound" ? "selected" : "";
    page += "<div class='slotCard'><div class='slotTitle'>第 " + String(i + 1) + " 組</div>";
    page += "<label>九巴路線 Route</label><input id='route" + n + "' name='route" + n + "' value='" + htmlEscape(stopCfg[i].route) + "' placeholder='例如 270A'>";
    page += "<div class='row'><div><label>方向 Direction</label><select id='dir" + n + "' name='dir" + n + "'><option value='outbound' " + dirOutbound + ">outbound / 去程</option><option value='inbound' " + dirInbound + ">inbound / 回程</option></select></div>";
    page += "<div><label>Service Type</label><input id='svc" + n + "' name='svc" + n + "' value='" + htmlEscape(stopCfg[i].serviceType.length() ? stopCfg[i].serviceType : "1") + "'></div></div>";
    page += "<button type='button' onclick='loadStops(" + n + ")'>載入第 " + String(i + 1) + " 組站位</button>";
    page += "<label>站位清單</label><select id='stopSelect" + n + "' onchange='pickStop(" + n + ")'><option value=''>先輸入路線再載入</option></select>";
    page += "<label>Stop ID（可手動輸入）</label><input id='stop" + n + "' name='stop" + n + "' value='" + htmlEscape(stopCfg[i].stopId) + "' placeholder='KMB stop id'>";
    page += "<label>站名 Stop Name</label><input id='name" + n + "' name='name" + n + "' value='" + htmlEscape(stopCfg[i].stopName) + "' placeholder='中文或英文站名'>";

    page += "<p id='status" + n + "' class='hint'></p></div>";
  }

  page += "<button type='submit'>儲存 4 組路線並重啟</button></form>";
  page += "<a class='button secondary' href='/'>返回主選單</a>";
  page += R"HTML(
<script>
function q(id){return document.getElementById(id);}
function pickStop(i){
  const opt=q('stopSelect'+i).selectedOptions[0];
  if(!opt||!opt.value)return;
  q('stop'+i).value=opt.value;
  if(opt.dataset.name)q('name'+i).value=opt.dataset.name;
}
async function loadStops(i){
  const route=q('route'+i).value.trim().toUpperCase();
  const dir=q('dir'+i).value;
  const svc=q('svc'+i).value.trim()||'1';
  const sel=q('stopSelect'+i);
  q('status'+i).textContent='正在載入站位...';
  sel.innerHTML='<option value="">載入中...</option>';
  try{
    const res=await fetch('/stops?route='+encodeURIComponent(route)+'&dir='+encodeURIComponent(dir)+'&svc='+encodeURIComponent(svc));
    const data=await res.json();
    if(!data.ok)throw new Error(data.error||'載入失敗');
    sel.innerHTML='';
    data.stops.forEach((s)=>{const opt=document.createElement('option');opt.value=s.stop;opt.dataset.seq=s.seq;opt.textContent=s.seq+' - '+s.stop;sel.appendChild(opt);});
    q('status'+i).textContent='已載入 '+data.stops.length+' 個站，正在補回站名...';
    pickStop(i);
    for(const opt of Array.from(sel.options)){
      try{const r=await fetch('/stop-name?stop='+encodeURIComponent(opt.value));const d=await r.json();if(d.ok&&d.name){opt.dataset.name=d.name;opt.textContent=opt.dataset.seq+' - '+d.name+' ('+opt.value+')';if(opt.selected)pickStop(i);}}
      catch(e){}
    }
    q('status'+i).textContent='站位載入完成。';
  }catch(e){sel.innerHTML='<option value="">載入不到，請手動輸入 Stop ID</option>';q('status'+i).textContent=e.message;}
}

</script>
)HTML";
  page += "</div>";
  page += pageFooter();
  return page;
}String imagePage(String message = "", bool isError = false) {
  String page = pageHeader("圖片設定");
  page += R"HTML(
<style>
.canvasWrap{display:grid;grid-template-columns:1fr;gap:12px}.previewRow{display:grid;grid-template-columns:128px 1fr;gap:12px;align-items:start}
canvas{max-width:100%;background:#111827;border:1px solid #334155;border-radius:8px;touch-action:none}.mini{width:128px;height:240px}.wide{width:320px;height:240px}
.range{width:100%}.ok{color:#86efac}.bad{color:#fca5a5}
</style>
<div class="card">
)HTML";
  if (message.length()) page += String("<div class='") + (isError ? "err" : "msg") + "'>" + htmlEscape(message) + "</div>";
  page += R"HTML(
<p class="hint">選一張圖片，在下面拖拉位置、用滑桿縮放。儲存後會顯示在屏幕左邊。</p>
<input id="file" type="file" accept="image/*">
<label>縮放 Zoom</label><input id="zoom" class="range" type="range" min="1" max="4" value="1" step="0.01">
<div class="canvasWrap">
  <div>
    <label>裁剪預覽 128x240</label>
    <canvas id="crop" class="mini" width="128" height="240"></canvas>
  </div>
  <div>
    <label>屏幕預覽 320x240</label>
    <canvas id="screen" class="wide" width="320" height="240"></canvas>
  </div>
</div>
<button type="button" onclick="uploadImage()">儲存圖片到 ESP32</button>
<p id="imgStatus" class="hint"></p>
<a class="button secondary" href="/">返回主選單</a>
</div>
<script>
const W=128,H=240;
const fileEl=document.getElementById('file');
const zoomEl=document.getElementById('zoom');
const crop=document.getElementById('crop');
const ctx=crop.getContext('2d',{willReadFrequently:true});
const screen=document.getElementById('screen');
const sctx=screen.getContext('2d');
const statusEl=document.getElementById('imgStatus');
let img=null,base=1,zoom=1,ox=0,oy=0,drag=false,lx=0,ly=0;
function fitImage(){
  if(!img)return;
  base=Math.max(W/img.width,H/img.height);
  zoom=Number(zoomEl.value)||1;
  const sw=img.width*base*zoom, sh=img.height*base*zoom;
  ox=(W-sw)/2; oy=(H-sh)/2; drawAll();
}
function clamp(){
  if(!img)return;
  const sw=img.width*base*zoom, sh=img.height*base*zoom;
  if(sw<=W) ox=(W-sw)/2; else ox=Math.min(0,Math.max(W-sw,ox));
  if(sh<=H) oy=(H-sh)/2; else oy=Math.min(0,Math.max(H-sh,oy));
}
function drawCrop(){
  ctx.fillStyle='#e8f4ff'; ctx.fillRect(0,0,W,H);
  if(img){ clamp(); ctx.drawImage(img,ox,oy,img.width*base*zoom,img.height*base*zoom); }
  else { ctx.fillStyle='#73b7e8'; ctx.fillRect(0,0,W,H); ctx.fillStyle='white'; ctx.font='16px Arial'; ctx.fillText('YOUR',10,70); ctx.fillText('IMAGE',10,95); }
}
function drawScreen(){
  sctx.fillStyle='white'; sctx.fillRect(0,0,320,240);
  sctx.drawImage(crop,0,0,128,240);
  sctx.fillStyle='#1450be'; sctx.fillRect(128,0,3,240);
  sctx.fillStyle='#dc1430'; sctx.fillRect(131,0,189,12); sctx.fillStyle='white'; sctx.font='10px Arial'; sctx.fillText('min(s)',277,10);
  const rows=[['270A','1','往 尖沙咀東(麼地道)'],['270B','15','往 奧運站'],['273A','1','往 彩園(循環線)'],['273','2','往 粉嶺站(新運路)']];
  rows.forEach((r,i)=>{const y=15+i*52; sctx.fillStyle='#f6faff'; sctx.fillRect(131,y,189,50); sctx.fillStyle='black'; sctx.font='bold 31px Arial'; sctx.fillText(r[0],140,y+25); sctx.font='13px "Microsoft JhengHei",Arial'; sctx.fillText(r[2],140,y+44); sctx.fillStyle='#1450be'; sctx.font='bold 31px Arial'; const w=sctx.measureText(r[1]).width; sctx.fillText(r[1],313-w,y+25); sctx.fillStyle='#cdd7e1'; sctx.fillRect(134,y+49,180,1);});
}
function drawAll(){drawCrop();drawScreen();}
fileEl.addEventListener('change',()=>{
  const f=fileEl.files[0]; if(!f)return;
  const url=URL.createObjectURL(f); const im=new Image();
  im.onload=()=>{img=im; zoomEl.value='1'; fitImage(); URL.revokeObjectURL(url);}; im.src=url;
});
zoomEl.addEventListener('input',()=>{zoom=Number(zoomEl.value)||1; drawAll();});
crop.addEventListener('pointerdown',e=>{drag=true; crop.setPointerCapture(e.pointerId); lx=e.clientX; ly=e.clientY;});
crop.addEventListener('pointermove',e=>{if(!drag)return; ox+=e.clientX-lx; oy+=e.clientY-ly; lx=e.clientX; ly=e.clientY; drawAll();});
crop.addEventListener('pointerup',e=>{drag=false; crop.releasePointerCapture(e.pointerId);});
function rgb565Blob(){
  drawCrop(); const data=ctx.getImageData(0,0,W,H).data; const out=new Uint8Array(W*H*2); let p=0;
  for(let i=0;i<data.length;i+=4){ const v=((data[i+2]&248)<<8)|((data[i+1]&252)<<3)|(data[i]>>3); out[p++]=v>>8; out[p++]=v&255; }
  return new Blob([out],{type:'application/octet-stream'});
}
async function uploadImage(){
  statusEl.textContent='正在儲存圖片...';
  const fd=new FormData(); fd.append('image',rgb565Blob(),'left_image.rgb565');
  try{ const res=await fetch('/upload-image',{method:'POST',body:fd}); const data=await res.json(); if(!data.ok)throw new Error(data.error||'儲存失敗'); statusEl.textContent='已儲存。重啟後仍會保留。'; }
  catch(e){ statusEl.textContent=e.message; }
}
async function loadSaved(){
  try{ const res=await fetch('/image-preview?ts='+Date.now()); if(!res.ok){drawAll();return;} const buf=new Uint8Array(await res.arrayBuffer()); if(buf.length!==W*H*2){drawAll();return;} const imgData=ctx.createImageData(W,H); let p=0; for(let i=0;i<buf.length;i+=2){ const v=(buf[i]<<8)|buf[i+1]; imgData.data[p++]=(v&31)*255/31; imgData.data[p++]=((v>>5)&63)*255/63; imgData.data[p++]=((v>>11)&31)*255/31; imgData.data[p++]=255; } ctx.putImageData(imgData,0,0); drawScreen(); }
  catch(e){drawAll();}
}
loadSaved();
</script>
)HTML";
  page += pageFooter();
  return page;
}
bool connectSetupWiFi(unsigned long timeoutMs) {
  if (cfg.wifiSsid.length() == 0) return false;
  if (WiFi.getMode() != WIFI_AP_STA) WiFi.mode(WIFI_AP_STA);
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("Setup STA already connected: %s, RSSI %d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
    return true;
  }

  Serial.printf("Setup STA connecting SSID: %s\n", cfg.wifiSsid.c_str());
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) {
    delay(250);
    Serial.print(".");
  }
  Serial.println();

  wifiReady = WiFi.status() == WL_CONNECTED;
  if (wifiReady) {
    configTime(8 * 3600, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
    Serial.printf("Setup STA connected: %s\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("Setup STA connect failed");
  }
  return wifiReady;
}

bool ensureSetupInternet() {
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("Setup STA already connected: %s, RSSI %d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
    return true;
  }
  return connectSetupWiFi(10000);
}

String httpGetString(const String &url, int &code, uint16_t timeoutMs = 12000) {
  code = -1;
  HTTPClient http;
  http.setTimeout(timeoutMs);

  bool ok;
  if (url.startsWith("https://")) {
    WiFiClientSecure *client = new WiFiClientSecure;
    if (!client) {
      code = -3;
      return "";
    }
    client->setInsecure();
    ok = http.begin(*client, url);
    if (!ok) {
      delete client;
      code = -2;
      return "";
    }
    code = http.GET();
    String body;
    if (code > 0) body = http.getString();
    http.end();
    delete client;
    return body;
  }

  ok = http.begin(url);
  if (!ok) {
    code = -2;
    return "";
  }
  code = http.GET();
  String body;
  if (code > 0) body = http.getString();
  http.end();
  return body;
}

void sendJson(int code, String body) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json; charset=utf-8", body);
}

void handleImagePage() {
  server.send(200, "text/html; charset=utf-8", imagePage());
}

void handleImagePreview() {
  if (!LittleFS.exists(IMAGE_PATH)) {
    server.send(404, "text/plain", "No image");
    return;
  }
  File f = LittleFS.open(IMAGE_PATH, "r");
  if (!f || f.size() != IMAGE_BYTES) {
    if (f) f.close();
    server.send(404, "text/plain", "Bad image");
    return;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.streamFile(f, "application/octet-stream");
  f.close();
}

void handleUploadImageDone() {
  if (imageUploadOk && imageUploadBytes == IMAGE_BYTES) {
    sendJson(200, "{\"ok\":true}");
    Serial.printf("Image saved: %u bytes\n", (unsigned int)imageUploadBytes);
    return;
  }
  LittleFS.remove(IMAGE_PATH);
  sendJson(400, "{\"ok\":false,\"error\":\"圖片大小不正確，請重新裁剪上載\"}");
  Serial.printf("Image upload failed: %u bytes\n", (unsigned int)imageUploadBytes);
}

void handleUploadImageStream() {
  HTTPUpload &upload = server.upload();
  if (upload.status == UPLOAD_FILE_START) {
    imageUploadBytes = 0;
    imageUploadOk = true;
    LittleFS.remove(IMAGE_PATH);
    imageUploadFile = LittleFS.open(IMAGE_PATH, "w");
    if (!imageUploadFile) imageUploadOk = false;
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (!imageUploadOk || !imageUploadFile) return;
    if (imageUploadBytes + upload.currentSize > IMAGE_BYTES) {
      imageUploadOk = false;
      return;
    }
    size_t written = imageUploadFile.write(upload.buf, upload.currentSize);
    imageUploadBytes += written;
    if (written != upload.currentSize) imageUploadOk = false;
  } else if (upload.status == UPLOAD_FILE_END) {
    if (imageUploadFile) imageUploadFile.close();
    if (imageUploadBytes != IMAGE_BYTES) imageUploadOk = false;
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    if (imageUploadFile) imageUploadFile.close();
    imageUploadOk = false;
    LittleFS.remove(IMAGE_PATH);
  }
}

void handleRoot() {
  server.send(200, "text/html; charset=utf-8", homePage());
}

void handleWifiPage() {
  server.send(200, "text/html; charset=utf-8", wifiPage());
}

void handleRoutePage() {
  server.send(200, "text/html; charset=utf-8", routePage());
}

void handleSaveWifi() {
  cfg.wifiSsid = getFormValue("ssid");
  cfg.wifiPass = getFormValue("pass");
  saveConfig();

  bool ok = connectSetupWiFi(20000);
  if (ok) {
    server.send(200, "text/html; charset=utf-8", wifiPage("Wi-Fi 已連接，可以返回主選單設定路線。"));
  } else {
    server.send(200, "text/html; charset=utf-8", wifiPage("Wi-Fi 資料已儲存，但暫時連不上。請檢查 SSID/密碼。", true));
  }
}

void handleSaveRoute() {
  bool hasAny = false;
  for (int i = 0; i < STOP_SLOTS; i++) {
    String n = String(i);
    stopCfg[i].route = getFormValue("route" + n);
    stopCfg[i].route.toUpperCase();
    stopCfg[i].direction = getFormValue("dir" + n) == "inbound" ? "inbound" : "outbound";
    stopCfg[i].serviceType = getFormValue("svc" + n);
    if (stopCfg[i].serviceType.length() == 0) stopCfg[i].serviceType = "1";
    stopCfg[i].stopId = getFormValue("stop" + n);
    stopCfg[i].stopName = getFormValue("name" + n);
    if (stopCfg[i].route.length() > 0 || stopCfg[i].stopId.length() > 0) {
      if (stopCfg[i].route.length() == 0 || stopCfg[i].stopId.length() == 0) {
        server.send(200, "text/html; charset=utf-8", routePage("每一組如要使用，必須同時填 Route 和 Stop ID。", true));
        return;
      }
      hasAny = true;
    }
  }

  if (!hasAny) {
    server.send(200, "text/html; charset=utf-8", routePage("請至少填一組路線和 Stop ID。", true));
    return;
  }

  saveConfig();
  server.send(200, "text/html; charset=utf-8", routePage("已儲存，裝置正在重啟..."));
  delay(800);
  ESP.restart();
}
void handleStops() {
  if (!ensureSetupInternet()) {
    sendJson(503, "{\"ok\":false,\"error\":\"請先完成 Wi-Fi 設定\"}");
    return;
  }

  String route = server.arg("route");
  route.toUpperCase();
  String dir = server.arg("dir") == "inbound" ? "inbound" : "outbound";
  String svc = server.arg("svc");
  if (svc.length() == 0) svc = "1";
  if (route.length() == 0) {
    sendJson(400, "{\"ok\":false,\"error\":\"請先輸入路線\"}");
    return;
  }

  String url = "http://data.etabus.gov.hk/v1/transport/kmb/route-stop/" + route + "/" + dir + "/" + svc;
  Serial.println(url);
  int code;
  String body = httpGetString(url, code, 15000);
  Serial.printf("Route-stop HTTP status: %d, bytes: %d, WiFi: %d, IP: %s\n", code, body.length(), WiFi.status(), WiFi.localIP().toString().c_str());
  if (code != 200) {
    sendJson(502, "{\"ok\":false,\"error\":\"KMB route-stop 更新失敗 " + String(code) + "\"}");
    return;
  }

  DynamicJsonDocument doc(32768);
  DeserializationError err = deserializeJson(doc, body);
  Serial.printf("Route-stop JSON parse: %s\n", err ? err.c_str() : "OK");
  if (err) {
    sendJson(500, "{\"ok\":false,\"error\":\"站位 JSON 解析失敗\"}");
    return;
  }

  JsonArray data = doc["data"].as<JsonArray>();
  String out = "{\"ok\":true,\"stops\":[";
  int count = 0;
  for (JsonObject row : data) {
    String stop = row["stop"] | "";
    if (stop.length() == 0) continue;
    String seq = row["seq"].as<String>();
    if (seq.length() == 0) seq = String(count + 1);
    if (count > 0) out += ",";
    out += "{\"stop\":\"" + jsonEscape(stop) + "\",\"seq\":\"" + jsonEscape(seq) + "\"}";
    count++;
    if (count >= 100) break;
  }
  out += "]}";
  Serial.printf("Route-stop count: %d\n", count);
  sendJson(200, out);
}

void handleStopName() {
  if (!ensureSetupInternet()) {
    sendJson(503, "{\"ok\":false,\"error\":\"Wi-Fi not connected\"}");
    return;
  }

  String stop = server.arg("stop");
  if (stop.length() == 0) {
    sendJson(400, "{\"ok\":false,\"error\":\"Missing stop\"}");
    return;
  }

  String url = "http://data.etabus.gov.hk/v1/transport/kmb/stop/" + stop;
  int code;
  String body = httpGetString(url, code, 10000);
  Serial.printf("Stop HTTP status: %d, stop: %s\n", code, stop.c_str());
  if (code != 200) {
    sendJson(502, "{\"ok\":false,\"error\":\"Stop name failed\"}");
    return;
  }

  DynamicJsonDocument doc(4096);
  DeserializationError err = deserializeJson(doc, body);
  if (err) {
    sendJson(500, "{\"ok\":false,\"error\":\"Stop JSON failed\"}");
    return;
  }

  JsonObject data = doc["data"].as<JsonObject>();
  String name = data["name_tc"] | "";
  if (name.length() == 0) name = data["name_en"] | "";
  if (name.length() == 0) name = stop;
  sendJson(200, "{\"ok\":true,\"name\":\"" + jsonEscape(name) + "\"}");
}

void handleClear() {
  prefs.begin("buseta", false);
  prefs.clear();
  prefs.end();
  server.send(200, "text/html; charset=utf-8", homePage("設定已清除，裝置正在重啟..."));
  delay(800);
  ESP.restart();
}

void handleCaptive() {
  server.sendHeader("Location", "http://192.168.4.1/", true);
  server.send(302, "text/plain", "");
}

void startSetupMode() {
  setupMode = true;
  wifiReady = false;
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(SETUP_AP_SSID, SETUP_AP_PASS);
  delay(200);
  IPAddress ip = WiFi.softAPIP();
  dnsServer.start(DNS_PORT, "*", ip);

  server.on("/", handleRoot);
  server.on("/wifi", HTTP_GET, handleWifiPage);
  server.on("/route", HTTP_GET, handleRoutePage);
  server.on("/image", HTTP_GET, handleImagePage);
  server.on("/image-preview", HTTP_GET, handleImagePreview);
  server.on("/upload-image", HTTP_POST, handleUploadImageDone, handleUploadImageStream);
  server.on("/savewifi", HTTP_POST, handleSaveWifi);
  server.on("/saveroute", HTTP_POST, handleSaveRoute);
  server.on("/save", HTTP_POST, handleSaveRoute);
  server.on("/stops", HTTP_GET, handleStops);
  server.on("/stop-name", HTTP_GET, handleStopName);
  server.on("/clear", HTTP_POST, handleClear);
  server.onNotFound(handleCaptive);
  server.begin();

  if (cfg.wifiSsid.length()) {
    WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  }

  statusLine = "AP: " + String(SETUP_AP_SSID);
  drawStatusScreen("SETUP MODE", "WiFi: ESP32-Bus-Setup", "Open 192.168.4.1", C_YELLOW);
  Serial.printf("Setup AP started: %s / %s / IP %s\n", SETUP_AP_SSID, SETUP_AP_PASS, ip.toString().c_str());
}
bool connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  drawStatusScreen("WIFI", "Connecting...", cfg.wifiSsid, C_YELLOW);
  Serial.printf("Connecting WiFi SSID: %s\n", cfg.wifiSsid.c_str());

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_CONNECT_TIMEOUT_MS) {
    delay(300);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    wifiReady = true;
    statusLine = "WiFi OK " + WiFi.localIP().toString();
    drawStatusScreen("WIFI OK", WiFi.localIP().toString(), "Fetching ETA...", C_GREEN);
    configTime(8 * 3600, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
    Serial.printf("WiFi connected: %s\n", WiFi.localIP().toString().c_str());
    return true;
  }
  wifiReady = false;
  Serial.println("WiFi connect failed");
  return false;
}

bool parseEtaTime(String iso, time_t &epoch, String &timeText, int &minutes) {
  int yy, mo, dd, hh, mi, ss;
  if (sscanf(iso.c_str(), "%d-%d-%dT%d:%d:%d", &yy, &mo, &dd, &hh, &mi, &ss) != 6) {
    return false;
  }
  struct tm t = {};
  t.tm_year = yy - 1900;
  t.tm_mon = mo - 1;
  t.tm_mday = dd;
  t.tm_hour = hh;
  t.tm_min = mi;
  t.tm_sec = ss;
  epoch = mktime(&t);
  char buf[6];
  snprintf(buf, sizeof(buf), "%02d:%02d", hh, mi);
  timeText = String(buf);

  time_t now = time(nullptr);
  if (now > 1700000000) {
    minutes = (int)ceil(difftime(epoch, now) / 60.0);
    if (minutes < 0) minutes = 0;
  } else {
    minutes = 999;
  }
  return true;
}

void clearEtaSlot(int slot, bool isError = false) {
  etaSlots[slot].ready = true;
  etaSlots[slot].error = isError;
  etaSlots[slot].minutes = 999;
  etaSlots[slot].timeText = "--";
  etaSlots[slot].epoch = 0;
}

void fetchEtaSlot(int slot) {
  if (!slotConfigured(slot)) {
    etaSlots[slot].ready = false;
    etaSlots[slot].error = false;
    return;
  }

  String route = stopCfg[slot].route;
  route.toUpperCase();
  String svc = stopCfg[slot].serviceType.length() ? stopCfg[slot].serviceType : "1";
  String url = "https://data.etabus.gov.hk/v1/transport/kmb/eta/" + stopCfg[slot].stopId + "/" + route + "/" + svc;
  Serial.println(url);

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(12000);

  if (!http.begin(client, url)) {
    clearEtaSlot(slot, true);
    return;
  }

  int code = http.GET();
  Serial.printf("Slot %d HTTP status: %d\n", slot, code);
  if (code != 200) {
    http.end();
    clearEtaSlot(slot, true);
    return;
  }

  String body = http.getString();
  http.end();

  DynamicJsonDocument doc(32768);
  DeserializationError err = deserializeJson(doc, body);
  Serial.printf("Slot %d JSON parse: %s\n", slot, err ? err.c_str() : "OK");
  if (err) {
    clearEtaSlot(slot, true);
    return;
  }

  String wantDir = stopCfg[slot].direction == "inbound" ? "I" : "O";
  JsonArray data = doc["data"].as<JsonArray>();
  bool found = false;
  time_t bestEpoch = 0;
  String bestTime = "--";
  int bestMinutes = 999;

  for (JsonObject row : data) {
    String dir = row["dir"] | "";
    if (dir.length() && dir != wantDir) continue;

    const char *eta = row["eta"] | "";
    if (!eta || strlen(eta) == 0) continue;

    time_t epoch;
    String timeText;
    int minutes;
    if (!parseEtaTime(String(eta), epoch, timeText, minutes)) continue;

    if (!found || epoch < bestEpoch) {
      found = true;
      bestEpoch = epoch;
      bestTime = timeText;
      bestMinutes = minutes;
    }
  }

  etaSlots[slot].ready = true;
  etaSlots[slot].error = false;
  etaSlots[slot].epoch = bestEpoch;
  etaSlots[slot].timeText = bestTime;
  etaSlots[slot].minutes = found ? bestMinutes : 999;
}

void fetchEta() {
  if (!wifiReady || WiFi.status() != WL_CONNECTED) {
    errorLine = "WIFI LOST";
    statusLine = "Reconnecting...";
    for (int i = 0; i < STOP_SLOTS; i++) clearEtaSlot(i, true);
    drawEtaScreen();
    connectWiFi();
    return;
  }

  errorLine = "";
  for (int i = 0; i < STOP_SLOTS; i++) {
    fetchEtaSlot(i);
    delay(80);
  }

  struct tm nowTm;
  if (getLocalTime(&nowTm, 100)) {
    char buf[24];
    snprintf(buf, sizeof(buf), "Updated %02d:%02d:%02d", nowTm.tm_hour, nowTm.tm_min, nowTm.tm_sec);
    statusLine = String(buf);
  } else {
    statusLine = "Updated";
  }
  drawEtaScreen();
}
bool bootButtonHeld() {
  pinMode(BOOT_BUTTON, INPUT_PULLUP);
  delay(30);
  if (digitalRead(BOOT_BUTTON) != LOW) return false;
  unsigned long start = millis();
  while (millis() - start < 1200) {
    if (digitalRead(BOOT_BUTTON) != LOW) return false;
    delay(20);
  }
  return true;
}

bool runtimeBootHeld() {
  if (digitalRead(BOOT_BUTTON) == LOW) {
    if (bootDownMs == 0) bootDownMs = millis();
    if (millis() - bootDownMs >= BOOT_RUNTIME_HOLD_MS) {
      bootDownMs = 0;
      return true;
    }
  } else {
    bootDownMs = 0;
  }
  return false;
}

void enterSetupFromRuntime() {
  Serial.println("BOOT held: entering setup mode");
  drawStatusScreen("SETUP MODE", "Entering setup...", "Open 192.168.4.1", C_YELLOW);
  delay(300);
  startSetupMode();
}
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("Bus ETA Display boot");

  bool lcdOk = lcdBegin();
  Serial.printf("LCD begin: %s\n", lcdOk ? "OK" : "FAIL");
  bool fsOk = LittleFS.begin(true);
  Serial.printf("LittleFS begin: %s\n", fsOk ? "OK" : "FAIL");
  drawStatusScreen("BUS ETA", "Booting...", "Hold BOOT for setup", C_YELLOW);

  bool forceSetup = bootButtonHeld();
  bool hasConfig = loadConfig();

  if (forceSetup || !hasConfig) {
    startSetupMode();
    return;
  }

  if (!connectWiFi()) {
    startSetupMode();
    return;
  }

  fetchEta();
  lastEtaMs = millis();
}

void loop() {
  if (setupMode) {
    dnsServer.processNextRequest();
    server.handleClient();
    delay(2);
    return;
  }

  if (runtimeBootHeld()) {
    enterSetupFromRuntime();
    delay(2);
    return;
  }

  if (millis() - lastEtaMs >= ETA_REFRESH_MS) {
    lastEtaMs = millis();
    fetchEta();
  }
  delay(20);
}

































