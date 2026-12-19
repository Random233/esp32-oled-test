/*
 * ESP32 + 4针 OLED (SSD1306 128x64, I2C) 测试程序
 *
 * 接线（经典 30 针 ESP32）:
 *   OLED VCC/VDD -> 3V3
 *   OLED GND/VSS -> GND
 *   OLED SCL     -> GPIO22
 *   OLED SDA     -> GPIO21
 * 若使用 HW-677 拓展板: SCL 接 D22, SDA 接 D21, VCC 接电源区 3V3, GND 接 GND。
 *
 * 程序功能:
 *   1. 上电先扫描 I2C 总线，串口打印所有发现的地址；
 *   2. 自动尝试 SSD1306 地址 0x3C，失败再试 0x3D；
 *   3. 屏幕显示标题、地址、引脚，并每 200ms 刷新一次运行计时和进度条。
 *   串口波特率 115200。
 */
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define OLED_SDA 21
#define OLED_SCL 22
#define SCREEN_W 128
#define SCREEN_H 64
#define LED_PIN  2          // 板载 LED，心跳指示用

Adafruit_SSD1306 display(SCREEN_W, SCREEN_H, &Wire, -1);
uint8_t oledAddr = 0;

static void i2cScan() {
  Serial.println(F("[I2C] scanning 0x08-0x77 ..."));
  uint8_t n = 0;
  for (uint8_t a = 0x08; a <= 0x77; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      Serial.printf("[I2C] device found at 0x%02X\n", a);
      n++;
    }
  }
  if (n == 0) Serial.println(F("[I2C] no device found -> check VCC=3V3, GND, SCL=22, SDA=21"));
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  delay(800);
  Serial.println();
  Serial.println(F("=== ESP32 OLED (SSD1306 128x64 I2C) test ==="));
  Serial.printf("Wiring: VCC->3V3, GND->GND, SCL->GPIO%d, SDA->GPIO%d\n", OLED_SCL, OLED_SDA);

  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.setClock(400000);
  delay(50);
  i2cScan();

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("[OLED] begin(0x3C) failed, trying 0x3D ..."));
    if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
      Serial.println(F("[OLED] begin(0x3D) failed too -> OLED not responding"));
      while (true) { digitalWrite(LED_PIN, !digitalRead(LED_PIN)); delay(200); }
    }
    oledAddr = 0x3D;
  } else {
    oledAddr = 0x3C;
  }
  Serial.printf("[OLED] init OK at 0x%02X\n", oledAddr);

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(2);
  display.setCursor(0, 0);
  display.println(F("OLED OK!"));
  display.setTextSize(1);
  display.setCursor(0, 22);
  display.printf("Addr: 0x%02X", oledAddr);
  display.setCursor(0, 34);
  display.printf("SDA=GPIO%d SCL=GPIO%d", OLED_SDA, OLED_SCL);
  display.drawRect(0, 46, 124, 8, SSD1306_WHITE);
  display.display();
  Serial.println(F("[OLED] boot screen drawn"));
}

void loop() {
  static uint32_t last = 0;
  static uint32_t count = 0;
  static uint32_t sec = 0;

  if (millis() - last >= 200) {
    last = millis();
    count++;

    // 每秒在串口打印一次
    if (millis() / 1000 != sec) {
      sec = millis() / 1000;
      Serial.printf("[OLED] alive, uptime %lu s, count %lu\n", (unsigned long)sec, (unsigned long)count);
    }

    // 底部进度条来回走 + 计数行
    display.fillRect(2, 48, 120, 4, SSD1306_BLACK);
    int w = (count * 5) % 118 + 2;
    if (((count / 24) & 1) == 0) display.fillRect(2, 48, w, 4, SSD1306_WHITE);
    else display.fillRect(124 - w, 48, w, 4, SSD1306_WHITE);

    display.fillRect(0, 56, 128, 8, SSD1306_BLACK);
    display.setTextSize(1);
    display.setCursor(0, 56);
    display.printf("Uptime: %lu s  #%lu", (unsigned long)sec, (unsigned long)count);

    // 板载 LED 心跳
    digitalWrite(LED_PIN, (count % 10) < 5 ? HIGH : LOW);
    display.display();
  }
}
