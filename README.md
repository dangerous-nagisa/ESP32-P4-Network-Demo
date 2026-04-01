# lvgl_demo_v9

`lvgl_demo_v9` 是一个面向 `esp32p4` 的 ESP-IDF CMake 项目。当前仓库用于显示演示与应用骨架搭建，尚不是完整的产品实现。

## 概述

当前启动流程会初始化显示与触摸链路，运行 `lv_demo_benchmark()`，随后创建应用任务骨架以及 IPC 占位结构，供后续业务逻辑集成使用。

## 当前状态

- 与显示相关的初始化已经就绪。
- 默认 UI 路径当前运行 LVGL benchmark demo。
- 应用层仍处于骨架阶段，供后续开发接入。

`main/app_tasks.c` 当前会创建 6 个 FreeRTOS 任务骨架：

- `Task_UDP_Recv`
- `Task_Aggregator`
- `Task_Algo_Engine`
- `Task_LVGL_Handler`
- `Task_MQTT_Pub`
- `Task_Sys_Monitor`

同时还预留了以下 IPC 占位：

- UDP to Aggregator ring buffer
- Aggregator to Algo queue
- Algo to UI shadow mutex
- Algo to MQTT queue

## 仓库结构

仓库根目录中的关键内容如下：

```text
.
|-- main/
|-- components/bsp_extra/
|-- CMakeLists.txt
|-- sdkconfig
|-- sdkconfig.defaults
|-- partitions.csv
`-- dependencies.lock
```

推荐优先阅读的入口：

- `main/main.c`：启动流程、显示初始化、`lv_demo_benchmark()` 与任务创建
- `main/app_tasks.c`：任务骨架与 IPC 占位
- `components/bsp_extra/`：项目自有 BSP 扩展

## 依赖与目标环境

- 目标芯片：`esp32p4`
- 构建系统：ESP-IDF CMake project
- 关键依赖：
  - `lvgl/lvgl` `9.4.0`
  - `espressif/esp_lvgl_adapter` `0.3.2`
  - `espressif/esp32_p4_function_ev_board_noglib`
  - `chmorgan/esp-audio-player` `1.0.7`
  - `chmorgan/esp-file-iterator` `0.5.3`
- 分区表：
  - `nvs`
  - `phy_init`
  - `factory` `8M`
  - `storage` `7M`

## 构建与烧录

请在仓库根目录执行：

```sh
idf.py menuconfig
idf.py -p <PORT> flash monitor
```

## 当前可运行内容

当前默认行为如下：

1. 初始化显示与触摸相关适配层。
2. 启动 `lv_demo_benchmark()`。
3. 创建应用任务骨架与 IPC 占位。

在现阶段，可见结果主要是 LVGL benchmark demo，其余应用层仍为开发骨架。

## 后续开发入口

- 将 `main/app_tasks.c` 中的占位任务循环替换为实际业务逻辑。
- 为预留的 ring buffer、queues 与 mutex 定义真实的 payload 类型和数据流。
- 从 `main/main.c` 继续扩展或切换 UI 流程。
- 按需在 `components/bsp_extra/` 下补充板级支持。
