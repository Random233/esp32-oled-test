/*
 * ESP32 + SSD1306 OLED (128x64, I2C) 实时天气显示（中文界面，单页布局）
 *
 * 数据源: uapis.cn 免费天气 API（国内直连，无需 API Key）
 * 接线(与 oled_test 相同): VCC->3V3, GND->GND, SCL->GPIO22, SDA->GPIO21
 *
 * 单页信息布局（突出温度与天气图标，其余信息压缩为底部两行小字）：
 *   顶部（小字）  : 城市 + 实时时间
 *   主体（重点）  : 左侧大号温度 + ℃，右侧 32x32 天气图标
 *   底部第 1 行   : 天气描述 + 今日最高 | 最低（仅数字+单位）
 *   底部第 2 行   : 体感 | 湿度 | 风速（仅数字+单位，各项用 | 分隔）
 *
 * 使用前只需修改下方"用户配置"里的 WiFi 名称/密码和城市名/经纬度。
 * 中文显示使用 U8g2 的 wqy12 完整 GB2312 点阵字库（UTF-8，含 ℃ 与全部常用汉字）。
 */
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <time.h>

/* ================= 用户配置 ================= */
#include "secrets.h"   // WIFI_SSID / WIFI_PASS（见 secrets.h.example）

#define CITY_NAME  "我的城市"          // 屏幕顶部显示的中文城市名
#define CITY_QUERY "pingdingshan"        // 查询用城市名（uapis.cn 支持英文/拼音）
// 其他城市参考: shanghai 上海, guangzhou 广州, shenzhen 深圳,
//               chengdu 成都, hangzhou 杭州, wuhan 武汉

#define UPDATE_INTERVAL_MS (10UL * 60UL * 1000UL)  // 天气数据每 10 分钟刷新
#define RETRY_INTERVAL_MS  (30UL * 1000UL)         // 失败后 30 秒重试
/* ============================================ */

#define OLED_SDA 21
#define OLED_SCL 22

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, /* reset=*/ U8X8_PIN_NONE);

struct Weather {
  float temp = NAN;
  float feels = NAN;
  float hum = NAN;
  float tmax = NAN;
  float tmin = NAN;
  int code = -1;
  char windTxt[12] = "--";
};

/* ================= 运行状态 ================= */
static Weather  gWeather;              // 最近一次成功获取的天气数据
static bool     gHaveData  = false;    // 是否已有可用数据
static uint32_t gNextFetch = 0;        // 下次获取天气数据的时刻

static void showMessage(const char* l1, const char* l2 = nullptr, const char* l3 = nullptr) {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_wqy12_t_gb2312);
  if (l1) u8g2.drawUTF8(0, 14, l1);
  if (l2) u8g2.drawUTF8(0, 32, l2);
  if (l3) u8g2.drawUTF8(0, 50, l3);
  u8g2.sendBuffer();
}

// 读取本地时间（NTP 同步失败时年份会小于 2020，视为无效）
static bool getClock(int& hh, int& mm) {
  struct tm t;
  if (getLocalTime(&t, 10) && t.tm_year >= 120) {
    hh = t.tm_hour;
    mm = t.tm_min;
    return true;
  }
  return false;
}

static bool connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) return true;
  Serial.printf("[WIFI] connecting to %s ...\n", WIFI_SSID);
  showMessage("正在连接 WiFi...", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  // 降低发射功率 / 开启 Modem sleep，减小 WiFi 连接与通信时的电流尖峰（避免供电不足触发 brownout 复位）
  delay(50);
  WiFi.setTxPower(WIFI_POWER_11dBm);
  WiFi.setSleep(true);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
    delay(300);
    Serial.print('.');
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("[WIFI] connected, IP %s, RSSI %d dBm\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
    return true;
  }
  Serial.println("[WIFI] connect failed");
  return false;
}

static void syncClock() {
  configTime(8 * 3600, 0, "ntp.aliyun.com", "pool.ntp.org");
  struct tm t;
  if (getLocalTime(&t, 5000)) Serial.printf("[TIME] synced %02d:%02d\n", t.tm_hour, t.tm_min);
}

static const char* weatherText(int code) {
  switch (code) {
    case 0: return "晴";
    case 1: return "晴间多云";
    case 2: return "多云";
    case 3: return "阴";
    case 45: return "雾";
    case 48: return "霾";
    case 51: case 53: case 55: return "毛毛雨";
    case 56: case 57: return "冻毛毛雨";
    case 61: return "小雨";
    case 63: return "中雨";
    case 65: return "大雨";
    case 66: case 67: return "冻雨";
    case 71: return "小雪";
    case 73: return "中雪";
    case 75: return "大雪";
    case 77: return "米雪";
    case 80: case 81: return "阵雨";
    case 82: return "强阵雨";
    case 85: case 86: return "阵雪";
    case 95: return "雷阵雨";
    case 96: case 99: return "雷暴冰雹";
    default: return "未知";
  }
}

// 把接口返回的中文天气描述映射为内部代号（用于图标与短描述）
static int codeFromText(const char* s) {
  if (!s) return 2;
  if (strstr(s, "晴间")) return 1;
  if (strstr(s, "晴")) return 0;
  if (strstr(s, "多云")) return 2;
  if (strstr(s, "阴")) return 3;
  if (strstr(s, "雷")) return 95;
  if (strstr(s, "雪") || strstr(s, "冰雹")) return 71;
  if (strstr(s, "雨")) return 61;
  if (strstr(s, "霾")) return 48;
  if (strstr(s, "雾") || strstr(s, "沙") || strstr(s, "尘")) return 45;
  return 2;
}

// 用基本图形画 32x32 天气图标，左上角 (x, y)
static void drawIcon(int code, int x, int y) {
  const int cx = x + 16, cy = y + 16;
  if (code == 0 || code == 1) {
    u8g2.drawDisc(cx, cy, 7);
    u8g2.drawLine(cx, cy - 11, cx, cy - 14);
    u8g2.drawLine(cx, cy + 11, cx, cy + 14);
    u8g2.drawLine(cx - 11, cy, cx - 14, cy);
    u8g2.drawLine(cx + 11, cy, cx + 14, cy);
    u8g2.drawLine(cx - 8, cy - 8, cx - 10, cy - 10);
    u8g2.drawLine(cx + 8, cy - 8, cx + 10, cy - 10);
    u8g2.drawLine(cx - 8, cy + 8, cx - 10, cy + 10);
    u8g2.drawLine(cx + 8, cy + 8, cx + 10, cy + 10);
    if (code == 1) {
      // 晴间多云：右上加一朵小云
      u8g2.setDrawColor(0);
      u8g2.drawDisc(x + 25, y + 8, 6);
      u8g2.setDrawColor(1);
      u8g2.drawCircle(x + 25, y + 8, 6);
    }
  } else {
    u8g2.drawDisc(cx - 7, cy + 2, 7);
    u8g2.drawDisc(cx + 1, cy - 3, 9);
    u8g2.drawDisc(cx + 9, cy + 3, 6);
    u8g2.drawBox(cx - 7, cy + 2, 17, 7);
    if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) {
      for (int i = 0; i < 3; i++) {
        int rx = cx - 8 + i * 8;
        u8g2.drawLine(rx, cy + 13, rx - 2, cy + 18);
        u8g2.drawLine(rx + 1, cy + 13, rx - 1, cy + 18);
      }
    } else if ((code >= 71 && code <= 77) || code == 85 || code == 86) {
      for (int i = 0; i < 3; i++) {
        int sx = cx - 8 + i * 8, sy = cy + 16;
        u8g2.drawPixel(sx, sy);
        u8g2.drawLine(sx - 2, sy, sx + 2, sy);
        u8g2.drawLine(sx, sy - 2, sx, sy + 2);
      }
    } else if (code >= 95) {
      u8g2.drawLine(cx + 2, cy + 10, cx - 3, cy + 17);
      u8g2.drawLine(cx - 3, cy + 17, cx + 1, cy + 17);
      u8g2.drawLine(cx + 1, cy + 17, cx - 2, cy + 23);
    }
  }
}

static bool fetchWeather(Weather& w) {
  WiFiClientSecure client;
  client.setInsecure();  // 跳过证书校验，省去维护根证书
  HTTPClient http;

  String url = "https://uapis.cn/api/v1/misc/weather?city=";
  url += CITY_QUERY;
  url += "&extended=true&forecast=true";

  Serial.printf("[HTTP] GET %s\n", url.c_str());
  http.setTimeout(10000);
  if (!http.begin(client, url)) { Serial.println("[HTTP] begin failed"); return false; }
  int httpCode = http.GET();
  Serial.printf("[HTTP] code=%d\n", httpCode);
  if (httpCode != HTTP_CODE_OK) { http.end(); return false; }

  String payload = http.getString();
  http.end();
  Serial.println(payload);

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, payload);
  if (err) { Serial.printf("[JSON] parse error: %s\n", err.c_str()); return false; }

  w.temp  = doc["temperature"] | NAN;
  w.feels = doc["feels_like"] | NAN;
  w.hum   = doc["humidity"] | NAN;
  w.tmax  = doc["temp_max"] | NAN;
  w.tmin  = doc["temp_min"] | NAN;
  if (isnan(w.tmax)) w.tmax = doc["forecast"][0]["temp_max"] | NAN;
  if (isnan(w.tmin)) w.tmin = doc["forecast"][0]["temp_min"] | NAN;
  if (isnan(w.feels)) w.feels = w.temp;

  const char* wtxt = doc["weather"] | "";
  w.code = codeFromText(wtxt);

  const char* wp = doc["wind_power"] | "--";
  snprintf(w.windTxt, sizeof(w.windTxt), "%s级", wp);

  if (isnan(w.temp)) { Serial.println("[JSON] missing temperature"); return false; }
  return true;
}

/* ================= 单页天气界面 ================= */
static void drawWeatherPage() {
  char buf[64];
  u8g2.clearBuffer();

  // 顶部小字：城市 + 实时时间
  u8g2.setFont(u8g2_font_wqy12_t_gb2312);
  u8g2.drawUTF8(0, 11, CITY_NAME);
  int hh, mm;
  if (getClock(hh, mm)) sprintf(buf, "%02d:%02d", hh, mm);
  else strcpy(buf, "--:--");
  u8g2.drawUTF8(u8g2.getUTF8Width(CITY_NAME) + 6, 11, buf);

  // 主体左侧：大号温度 + °C
  const int tempX = 2;
  sprintf(buf, "%d", (int)roundf(gWeather.temp));
  u8g2.setFont(u8g2_font_logisoso24_tn);
  u8g2.drawStr(tempX, 38, buf);
  int tw = u8g2.getUTF8Width(buf);

  u8g2.setFont(u8g2_font_wqy12_t_gb2312);
  u8g2.drawUTF8(tempX + tw + 2, 38, "℃");

  // 主体右侧：32x32 天气图标
  drawIcon(gWeather.code, 94, 8);

  // 底部第 1 行：天气描述 + 今日最高 | 最低（仅数字+单位）
  sprintf(buf, "%s %d℃ | %d℃", weatherText(gWeather.code),
          (int)roundf(gWeather.tmax), (int)roundf(gWeather.tmin));
  u8g2.drawUTF8(0, 51, buf);

  // 底部第 2 行：体感 | 湿度 | 风力（仅数字+单位，用 | 分隔）
  sprintf(buf, "%d℃ | %d%% | %s", (int)roundf(gWeather.feels),
          (int)roundf(gWeather.hum), gWeather.windTxt);
  u8g2.drawUTF8(0, 63, buf);

  u8g2.sendBuffer();
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("=== ESP32 OLED Weather (single page, wqy12 gb2312) ===");

  Wire.begin(OLED_SDA, OLED_SCL);
  u8g2.begin();
  u8g2.setContrast(255);
  u8g2.clearBuffer();
  u8g2.sendBuffer();

  gNextFetch = millis();  // 立即开始首次获取
}

void loop() {
  uint32_t now = millis();

  // ---------- 1) 到时间就获取/刷新天气数据 ----------
  if ((int32_t)(now - gNextFetch) >= 0) {
    if (!connectWiFi()) {
      Serial.println("[WIFI] connect failed, retry in 30s");
      if (!gHaveData) showMessage("WiFi 连接失败", WIFI_SSID, "30 秒后重试");
      else drawWeatherPage();  // 无网络时继续显示上一份数据
      gNextFetch = millis() + RETRY_INTERVAL_MS;
      return;
    }

    if (!gHaveData) showMessage("正在获取天气...", CITY_NAME);

    Weather w;
    if (fetchWeather(w)) {
      gWeather  = w;
      gHaveData = true;

      int ch, cm;
      if (!getClock(ch, cm)) syncClock();

      gNextFetch = millis() + UPDATE_INTERVAL_MS;
      drawWeatherPage();

      Serial.printf("[WEATHER] %s %.1fC %s hum %.0f%% wind %s\n",
                    CITY_NAME, w.temp, weatherText(w.code), w.hum, w.windTxt);
    } else {
      Serial.println("[WEATHER] fetch failed");
      if (!gHaveData) showMessage("天气获取失败", "open-meteo.com", "30 秒后重试");
      else drawWeatherPage();  // 恢复显示上一份数据
      gNextFetch = millis() + RETRY_INTERVAL_MS;
    }
    return;
  }

  if (!gHaveData) { delay(50); return; }

  // ---------- 2) 顶部时间每分钟更新一次 ----------
  static uint32_t lastClockCheck = 0;
  static int lastMM = -1;
  if (millis() - lastClockCheck >= 1000) {
    lastClockCheck = millis();
    int hh, mm;
    if (getClock(hh, mm) && mm != lastMM) {
      lastMM = mm;
      drawWeatherPage();
    }
  }
}
