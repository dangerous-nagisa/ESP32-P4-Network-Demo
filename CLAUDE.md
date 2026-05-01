# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## 项目概述

ESP32-P4 WiFi 网络连接演示项目。ESP32-P4 无内置 WiFi，使用 ESP-Hosted 方案通过 SDIO 连接外部 WiFi 芯片。

## 构建命令

```bash
# 设置目标芯片（首次）
idf.py set-target esp32p4

# 配置菜单
idf.py menuconfig

# 构建
idf.py build

# 烧录并监控
idf.py -p COM端口 flash monitor

# 仅监控
idf.py -p COM端口 monitor

# 清理构建
idf.py fullclean
```

## 架构概览

### 文件结构

| 文件 | 职责 |
|------|------|
| `main/main.c` | 入口，WiFi 初始化 |
| `main/app_tasks_network.c` | WiFi STA 连接实现 |
| `main/app_tasks_network.h` | 网络接口定义 |

### WiFi 连接流程

1. NVS 初始化
2. NetIF 初始化
3. 事件循环创建
4. WiFi STA 配置
5. 连接等待（带重试）
6. DNS 手动配置（esp_wifi_remote DHCP 可能不下发）

### 关键配置

- SSID/密码：硬编码于 `app_tasks_network.c`
- 最大重试次数：5 次
- 连接超时：30 秒
- DNS：8.8.8.8 / 114.114.114.114

## 硬件配置

- **芯片:** ESP32-P4 (RISC-V 双核 400MHz)
- **Flash:** 16MB QIO
- **PSRAM:** 启用，250MHz，XIP
- **WiFi:** ESP-Hosted 外部芯片方案（SDIO）

## 注意事项

- WiFi 凭据硬编码于源码，生产环境需改用 NVS
- `CONFIG_IDF_EXPERIMENTAL_FEATURES` 已启用
- DNS 手动配置解决 esp_wifi_remote DHCP 问题
