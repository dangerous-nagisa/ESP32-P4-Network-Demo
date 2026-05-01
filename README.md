# ESP32-P4 Network Demo

ESP32-P4 WiFi 网络连接演示项目。使用 ESP-Hosted 方案通过 SDIO 连接外部 WiFi 芯片。

## 硬件要求

- ESP32-P4 开发板
- ESP-Hosted WiFi 模块（ESP32-C3/C6 等，通过 SDIO 连接）

## 快速开始

```bash
# 设置目标芯片
idf.py set-target esp32p4

# 编译
idf.py build

# 烧录并监控
idf.py -p COM<端口> flash monitor
```

## 配置

WiFi 凭据在 `main/app_tasks_network.c` 中修改：

```c
#define APP_WIFI_STA_SSID "your_ssid"
#define APP_WIFI_STA_PASSWORD "your_password"
```

## 预期输出

```
I (xxx) main: Starting ESP32-P4 network demo...
I (xxx) app_network: WiFi STA started, connecting to SSID "your_ssid"
I (xxx) app_network: WiFi connected, got IPv4 192.168.x.x
I (xxx) app_network: DNS set: 8.8.8.8 / 114.114.114.114
I (xxx) main: WiFi connected successfully!
```

## 项目结构

```
main/
├── main.c              # 入口
├── app_tasks_network.c # WiFi 连接实现
└── app_tasks_network.h # 接口定义
```

## 注意事项

- ESP32-P4 无内置 WiFi，需外部 WiFi 芯片
- DNS 手动配置为 8.8.8.8 / 114.114.114.114（解决 esp_wifi_remote DHCP 问题）
- 默认最大重试 5 次，连接超时 30 秒
