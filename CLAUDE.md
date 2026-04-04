# smartKeep_P4 项目文档

## 项目概览

| 属性 | 值 |
|:---|:---|
| 项目名称 | smartKeep_P4 |
| 目标芯片 | ESP32-P4 (双核, PSRAM 250MHz, 16MB Flash) |
| 开发框架 | ESP-IDF v5.5.x + FreeRTOS |
| 角色 | **网关** — 接收 C3 节点 UDP 数据，聚合后经 MQTT 上报云端 |
| UI | LVGL 9.4.x (MIPI-DSI 显示屏) |
| 网络 | WiFi STA (esp_wifi_remote) + MQTT (EMQX Cloud TLS) |

---

## 系统架构

```mermaid
graph LR
    subgraph C3 节点 x5
        N1[节点1] & N2[节点2] & N3[...] & N5[节点5]
    end

    subgraph P4 网关
        UDP_RX[Task_UDP_Recv<br/>UDP :8888]
        RB[(Ring Buffer)]
        AGG[Task_Aggregator<br/>50Hz 聚合]
        ALGO[Task_Algo_Engine<br/>事件检测 + 帧构建]
        MQTT_PUB[Task_MQTT_Pub<br/>QoS 分级发布]
        LVGL[Task_LVGL_Handler<br/>屏幕显示]
        MON[Task_Sys_Monitor<br/>健康监控]
    end

    subgraph 云端
        BROKER[broker.emqx.io:1883]
        PC[PC mqtt_subscriber.py]
    end

    N1 & N2 & N3 & N5 -->|UDP 广播| UDP_RX
    UDP_RX --> RB
    RB --> AGG
    AGG -->|Queue| ALGO
    ALGO -->|Queue| MQTT_PUB
    ALGO -.->|Mutex| LVGL
    MQTT_PUB --> BROKER
    BROKER --> PC
    MON -.-> ALGO
```

---

## MQTT 协议

### Topic 结构

```
smartkeep/{device_id}/{session_id}/data    ← 数据帧 50Hz
smartkeep/{device_id}/{session_id}/event   ← 事件帧 触发式
smartkeep/{device_id}/status               ← 状态帧 1Hz
```

`device_id` = P4 MAC 后 3 字节十六进制 (如 `a1b2c3`)

### 三类帧

| 帧类型 | frame_type | 大小 | 频率 | QoS |
|:---|:---:|:---:|:---|:---:|
| 数据帧 `mqtt_data_frame_t` | 0x01 | 194B | 50Hz | 0 |
| 事件帧 `mqtt_event_frame_t` | 0x02 | 41B | 触发式 | 1 |
| 状态帧 `mqtt_status_frame_t` | 0x03 | 23B | 1Hz | 1 |

### task_id 编码

| 值 | 任务 |
|:---:|:---|
| 0x00 | IDLE (待机) |
| 0x01 | STS (坐站转移) |
| 0x02 | TUG (计时起走) |
| 0x03 | 10MWT (10米步行) |
| 0x04 | BALANCE (静态平衡) |
| 0x05 | FMA (上肢评估) |

---

## 目录结构

```
smartKeep_P4/
├── CLAUDE.md                     ← 本文件
├── CMakeLists.txt
├── sdkconfig / sdkconfig.defaults
├── partitions.csv
│
├── main/
│   ├── main.c                    ← 启动入口: LVGL → WiFi → Tasks
│   ├── smartkeep_packet.h        ← 协议定义 (所有帧结构 + CRC)
│   ├── app_tasks.h               ← IPC 类型 + 全局对象声明
│   ├── app_tasks.c               ← Aggregator + Algo + LVGL + Monitor
│   ├── app_tasks_network.h       ← 网络 API
│   ├── app_tasks_network.c       ← WiFi + UDP_Recv + MQTT_Pub
│   ├── lvgl_adapter_init.c/h     ← LVGL 显示初始化
│   ├── CMakeLists.txt
│   └── idf_component.yml
│
├── components/
│   └── bsp_extra/                ← 板级扩展 (音频 stub)
│
└── managed_components/           ← 第三方组件
    ├── lvgl__lvgl/
    ├── espressif__esp_lvgl_adapter/
    ├── espressif__esp_wifi_remote/
    └── ...
```

---

## 任务架构

| 任务 | 优先级 | 核心 | 栈 | 职责 |
|:---|:---:|:---:|:---:|:---|
| Task_UDP_Recv | 24 | 0 | 4KB | 接收 C3 UDP 包, CRC 校验, 写 ring buffer |
| Task_Aggregator | 20 | 0 | 4KB | 50Hz 聚合所有节点, 构建数据帧 |
| Task_Algo_Engine | 16 | 1 | 10KB | 事件检测 + 帧格式化 + 状态帧 |
| Task_LVGL_Handler | 12 | 1 | 20KB | 屏幕 UI (占位) |
| Task_MQTT_Pub | 22 | 1 | 8KB | MQTT 发布, QoS 分级, 数据帧异步(enqueue) |
| Task_Sys_Monitor | 4 | 0 | 3KB | 堆内存监控 |

### IPC 数据流

```
UDP_Recv ──[ring buffer 4KB]──► Aggregator ──[queue 1]──► Algo_Engine ──[queue 8]──► MQTT_Pub
```

---

## 关键配置

| 参数 | 值 |
|:---|:---|
| WiFi SSID | `djrs` |
| WiFi 密码 | `2661760820` |
| MQTT Broker | `mqtts://o1bc1a32.ala.cn-hangzhou.emqxsl.cn:8883` (TLS) |
| MQTT 用户名 | `djrs` |
| MQTT 密码 | `111111` |
| MQTT Client ID | `P4_Main_{device_id}` (device_id = MAC 后 3 字节) |
| DNS | 手动注入 8.8.8.8 / 114.114.114.114 (esp_wifi_remote 兼容) |
| UDP 数据端口 | 8888 |
| 聚合周期 | 20ms (50Hz) |
| 节点超时 | 2000ms |

---

## 构建与烧录

```bash
idf.py set-target esp32p4
idf.py build
idf.py -p <PORT> flash monitor
```

---

## 编码规范

- C 语言, ESP-IDF 风格
- FreeRTOS 任务使用 `xTaskCreatePinnedToCore` 绑核
- IPC: ring buffer / queue / mutex
- 编译警告抑制: `-Wno-format -Wno-ignored-qualifiers`

---

## 元信息

| 属性 | 值 |
|:---|:---|
| 文档版本 | v2.0.0 |
| 更新时间 | 2026-04-03 |
