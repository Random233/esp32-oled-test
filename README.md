# ESP32 OLED（SSD1306 128×64，I2C）测试与实时天气

ESP32 经典款开发板（30 针）驱动 4 针 OLED 模块的测试程序、实时天气显示程序与接线说明。

## 文件

| 路径 | 说明 |
|---|---|
| `oled_test/oled_test.ino` | OLED 测试程序：I2C 扫描、自动尝试 0x3C/0x3D、屏幕显示 + 串口日志 |
| `oled_weather/oled_weather.ino` | 实时天气程序：中文单页界面，温度+图标突出显示，数据每 10 分钟刷新 |
| `oled_weather/secrets.h.example` | WiFi 凭据模板（复制为 `secrets.h` 并填写，`secrets.h` 已被 .gitignore 排除） |
| `images/oled_test_result.jpg` | 实测照片（OLED 正常显示测试画面） |

## 接线

| OLED 引脚 | ESP32 |
|---|---|
| VCC / VDD | 3V3 |
| GND / VSS | GND |
| SCL | GPIO22（拓展板 D22） |
| SDA | GPIO21（拓展板 D21） |

- 4 针模块即 I2C 接口，**同名相连不交叉**；内置上拉电阻，无需外加。
- 不要接 5V/VIN，使用 3.3V 供电。

## 程序功能

1. 上电先扫描 I2C 总线（0x08–0x77），串口 115200 打印找到的地址；
2. 先尝试 SSD1306 地址 `0x3C`，失败再试 `0x3D`；都失败则串口报错并快速闪烁板载 LED（GPIO2）；
3. 初始化成功后屏幕显示 `OLED OK!`、地址、`SDA=GPIO21 SCL=GPIO22`，底部进度条来回移动并显示 `Uptime: xx s #n`；
4. 串口每秒输出 `[OLED] alive, uptime x s, count x`。

若更换了引脚，只需改文件开头的 `OLED_SDA` / `OLED_SCL` 两行。

## 编译与烧录

- 环境：Arduino IDE 2.x 或 arduino-cli，ESP32 核心 **3.3.10**，库：`Adafruit SSD1306`、`Adafruit GFX Library`、`Adafruit BusIO`
- 开发板：`ESP32 Dev Module`（FQBN `esp32:esp32:esp32`），串口 115200

```bash
arduino-cli compile --fqbn esp32:esp32:esp32 oled_test
arduino-cli upload  -p COM3 --fqbn esp32:esp32:esp32 oled_test
```

## 实测结果

```
=== ESP32 OLED (SSD1306 128x64 I2C) test ===
Wiring: VCC->3V3, GND->GND, SCL->GPIO22, SDA->GPIO21
[I2C] scanning 0x08-0x77 ...
[I2C] device found at 0x3C
[OLED] init OK at 0x3C
[OLED] boot screen drawn
[OLED] alive, uptime 1 s, count 2
...
```

- I2C 地址 `0x3C`，SSD1306 初始化成功，屏幕正常显示，串口计数递增。

## 测试照片

![ESP32 驱动 SSD1306 OLED 实测照片：屏幕显示 OLED OK! / Addr: 0x3C / SDA=GPIO21 SCL=GPIO22 / Uptime](images/oled_test_result.jpg)

上图为实测画面：OLED 运行 2355 秒后仍正常显示 `OLED OK!`、`Addr: 0x3C`、`SDA=GPIO21 SCL=GPIO22` 与计时行；ESP32-32D 板载 PWR/LED 点亮。

---

## 实时天气程序（`oled_weather`）

接线与 `oled_test` 完全相同（VCC→3V3、GND→GND、SCL→GPIO22、SDA→GPIO21）。

### 界面布局（128×64 单页，所有信息同屏）

```
北京              17:27     ← 城市 + 实时时间（小字）
0℃                  ☁       ← 主体：大号温度 + °C，右侧 32×32 天气图标
多云 4℃ | -8℃               ← 今日最高 | 最低
-1℃ | 50% | 3-4级           ← 体感 | 湿度 | 风力
```

- 温度与天气图标为视觉重点（`logisoso24` 大号数字 + 32px 图标），其余指标压缩为底部两行小字；
- 底部指标不带中文标签，仅用数字 + 单位，各项以 `|` 分隔；
- 中文与 `℃` 使用 U8g2 的完整 GB2312 点阵字库 `u8g2_font_wqy12_t_gb2312`（精简子集字库如 `wqy12_t_chinese3` 会缺「晴、阴、雨、雷、℃」等字形）。

### 数据源

- **uapis.cn** 免费天气接口，国内直连、无需 API Key：
  `https://uapis.cn/api/v1/misc/weather?city=<拼音或英文城市名>&extended=true&forecast=true`
- 返回当前温度、体感温度、湿度、风力等级、今日最高/最低、中文天气描述；
- 天气数据每 10 分钟刷新一次，失败时保留上一次数据并在 30 秒后重试；NTP 对时后顶部时间每分钟更新。

### 配置

1. 复制 `oled_weather/secrets.h.example` 为 `oled_weather/secrets.h`，填入 2.4GHz WiFi 的名称和密码；
2. 在 `oled_weather/oled_weather.ino` 顶部修改城市：

```cpp
#define CITY_NAME  "北京"          // 屏幕顶部显示的中文城市名
#define CITY_QUERY "beijing"       // 查询用（uapis.cn 支持拼音 / 英文）
```

其他城市参考：`shanghai`、`guangzhou`、`shenzhen`、`chengdu`、`hangzhou`、`wuhan`。

### 依赖与编译

- 库：`U8g2` 2.36.19、`ArduinoJson` 7.4.3，以及 ESP32 核心自带的 WiFi/HTTPClient；
- 固件约占用 **97% Flash**（GB2312 完整字库较大），后续扩展功能需换分区方案或改用小字库；
- 若 WiFi 发射功率过高会触发 brownout 复位、过低则 HTTPS 易失败，程序中使用 `WIFI_POWER_11dBm` + modem sleep 作为折中。

```bash
arduino-cli compile --fqbn esp32:esp32:esp32 oled_weather
arduino-cli upload  -p COM3 --fqbn esp32:esp32:esp32 oled_weather
```

### 实测串口输出

```
=== ESP32 OLED Weather (single page, wqy12 gb2312) ===
[WIFI] connected, IP 192.168.1.10, RSSI -69 dBm
[HTTP] code=200
[TIME] synced 17:27
[WEATHER] 北京 0.0C 多云 hum 50% wind 3-4级
```
