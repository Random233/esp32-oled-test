# ESP32 OLED（SSD1306 128×64，I2C）测试

ESP32 经典款开发板（30 针）驱动 4 针 OLED 模块的测试程序与接线说明。

## 文件

| 路径 | 说明 |
|---|---|
| `oled_test/oled_test.ino` | OLED 测试程序：I2C 扫描、自动尝试 0x3C/0x3D、屏幕显示 + 串口日志 |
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
