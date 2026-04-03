[根目录](../CLAUDE.md) > **main**

# main 模块

## 模块职责

应用程序主模块，包含固件入口、LVGL 显示适配、WiFi STA 网络连接、FreeRTOS 任务骨架和 IPC 通信对象。

## 入口与启动

- **入口文件**: `main.c` -> `app_main()` -> 创建 `start_task`
- **启动序列**: 显示初始化 -> 背光 -> WiFi连接 -> 任务创建

## 源文件清单

| 文件 | 职责 |
|------|------|
| `main.c` | 固件入口 `app_main()`，创建 start_task 执行初始化序列 |
| `lvgl_adapter_init.c/.h` | 封装 BSP 显示/触摸初始化 + esp_lv_adapter 注册 |
| `app_tasks.c/.h` | 4 个 FreeRTOS 工作任务骨架 + IPC 对象创建 |
| `app_tasks_network.c/.h` | WiFi STA 连接 + 2 个网络任务骨架 (UDP_Recv / MQTT_Pub) |

## 对外接口

本模块为顶层应用，无对外 API。内部关键函数：

- `lvgl_adapter_init(cfg)` -> 返回 `lv_display_t*`
- `app_network_bringup_sta()` -> 阻塞至获取 IP 或超时
- `app_tasks_create()` -> 一次性创建所有任务和 IPC

## 任务分配

| 任务 | 栈大小 | 优先级 | 绑核 | 状态 |
|------|--------|--------|------|------|
| Task_Aggregator | 4096 | 20 | Core0 | 占位 |
| Task_Algo_Engine | 10240 | 16 | Core1 | 占位 |
| Task_LVGL_Handler | 20480 | 12 | Core1 | 占位 |
| Task_Sys_Monitor | 3072 | 4 | Core0 | 占位 |
| Task_UDP_Recv | 4096 | 24 | Core0 | 占位 |
| Task_MQTT_Pub | 4096 | 8 | Core0 | 占位 |

## IPC 对象

| 对象 | 类型 | 方向 |
|------|------|------|
| `g_udp_to_aggregator_ringbuf` | RingBuffer (2048B, NOSPLIT) | UDP_Recv -> Aggregator |
| `g_aggregator_to_algo_queue` | Queue (深度8, 64B item) | Aggregator -> Algo |
| `g_algo_ui_shadow_mutex` | Mutex | Algo <-> LVGL_Handler |
| `g_algo_to_mqtt_queue` | Queue (深度8, 64B item) | Algo -> MQTT_Pub |

## 关键依赖与配置

- `lvgl/lvgl 9.4.x`, `espressif/esp_lvgl_adapter 0.3.x`
- `espressif/esp32_p4_function_ev_board_noglib` (BSP)
- `espressif/esp_wifi_remote ^1.4.2`
- `esp_wifi`, `esp_netif`, `lwip`, `esp_event`, `nvs_flash`

## 数据模型

当前 payload 均为占位：
- `app_aggregator_algo_msg_t`: 64 字节 reserved
- `app_algo_mqtt_msg_t`: 64 字节 reserved

## 测试与质量

无自有测试。

## 常见问题

- **WiFi 凭据**: 硬编码在 `app_tasks_network.c` 宏 `APP_WIFI_STA_SSID` / `APP_WIFI_STA_PASSWORD`
- **LVGL handler**: 由 esp_lv_adapter 内部管理，`Task_LVGL_Handler` 不应直接调用 `lv_timer_handler()`

## 变更记录

| 时间 | 操作 |
|------|------|
| 2026-04-03 19:52:20 | 初始化创建 |
