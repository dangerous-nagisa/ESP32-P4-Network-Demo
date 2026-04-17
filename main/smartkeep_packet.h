/**
 * @file smartkeep_packet.h
 * @brief smartKeep 数据协议定义
 *
 * 包含:
 *   1. C3 → P4 的 UDP 包 (node_packet_t, 44B)
 *   2. P4 → MQTT 的三类帧:
 *      - mqtt_data_frame_t   (194B, 50Hz)
 *      - mqtt_event_frame_t  (42B, 触发式)
 *      - mqtt_status_frame_t (22B, 1Hz)
 */

#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * 常量定义
 * ========================================================================= */

#define SMARTKEEP_NODE_MAX      3
#define SMARTKEEP_UDP_PORT      8888

/* frame_type 编码 */
#define FRAME_TYPE_DATA         0x01
#define FRAME_TYPE_EVENT        0x02
#define FRAME_TYPE_STATUS       0x03

/* step_flag 编码 */
#define STEP_NONE               0
#define STEP_HEEL_STRIKE        1
#define STEP_TOE_OFF            2

/* task_id 宏 */
#define TASK_IDLE               0x00
#define TASK_STS                0x01    // 坐站转移
#define TASK_TUG                0x02    // TUG
#define TASK_10MWT              0x03    // 10 米步行
#define TASK_BALANCE            0x04    // 静态站立平衡
#define TASK_FMA                0x05    // 上肢 FMA

/* event_type 宏 */
#define EVT_STEP_ON             0x01    // 触地, value = 冲击加速度(g)
#define EVT_STEP_OFF            0x02    // 离地, value = 步态周期(ms)
#define EVT_STS_START           0x11    // 坐站开始, value = 初始躯干角(deg)
#define EVT_STS_PEAK            0x12    // 躯干前倾峰值, value = 峰值角(deg)
#define EVT_STS_END             0x13    // 坐站结束, value = 单次耗时(ms)
#define EVT_TUG_TURN_START      0x21    // 转身开始, value = 角速度(deg/s)
#define EVT_TUG_TURN_END        0x22    // 转身结束, value = 耗时(ms)
#define EVT_BALANCE_FALL        0x31    // 平衡丢失, value = 偏移角(deg)
#define EVT_JERK_PEAK           0x41    // Jerk 峰值, value = jerk(g/s)

/* =========================================================================
 * C3 → P4 UDP 包 (44 字节, 与 C3 固件二进制兼容)
 * ========================================================================= */

typedef struct {
    uint8_t  node_id;       // 1~5
    uint8_t  battery;       // 0~100, 0xFF=未实现
    uint16_t seq;           // 包序号
    uint32_t timestamp;     // ms since boot

    float    euler[3];      // roll / pitch / yaw  (deg)
    float    accel[3];      // ax / ay / az  (m/s²)
    float    gyro_norm;     // |ω|  (deg/s)
    float    jerk;          // |da/dt|  (m/s³)

    uint8_t  step_flag;     // 0/1/2
    uint8_t  crc8;
    /* 2B padding → sizeof = 44 */
} node_packet_t;

#define SMARTKEEP_PKT_SIZE  44
_Static_assert(sizeof(node_packet_t) == SMARTKEEP_PKT_SIZE,
               "node_packet_t size mismatch");

/* =========================================================================
 * P4 → MQTT: 数据帧 (194 字节, 50Hz)
 * ========================================================================= */

/** 单节点精简数据 (36 字节) */
typedef struct __attribute__((packed)) {
    float    euler[3];      // roll / pitch / yaw  (deg)        12B
    float    accel[3];      // ax / ay / az  (g)                12B
    float    gyro_norm;     // |ω|  (deg/s)                      4B
    float    jerk;          // Δ|a|/dt  (g/s)                    4B
    uint8_t  step_flag;     // 0=无 1=触地 2=离地                 1B
    uint8_t  rssi;          // C3 WiFi RSSI (dBm 补码)           1B
    uint16_t seq;           // C3 帧序列号                        2B
} node_data_t;              // 36 字节

_Static_assert(sizeof(node_data_t) == 36, "node_data_t size mismatch");

/** P4 聚合帧 */
typedef struct __attribute__((packed)) {
    /* 帧头 12B */
    uint8_t  frame_type;    // 0x01 = data frame
    uint8_t  node_mask;     // bit[i]=1 → 节点 i+1 数据有效
    uint16_t frame_seq;     // P4 帧序号
    uint32_t frame_ts;      // P4 本地时间戳 (ms)
    uint16_t session_id;    // 当前评估会话 ID
    uint8_t  task_id;       // 任务类型
    uint8_t  reserved;      // 对齐保留

    /* 节点数据 108B */
    node_data_t nodes[SMARTKEEP_NODE_MAX];   // 3 × 36 = 108

    /* 帧尾 2B */
    uint16_t crc16;         // CRC-16/CCITT
} mqtt_data_frame_t;        // 194 字节

_Static_assert(sizeof(mqtt_data_frame_t) == 122, "mqtt_data_frame_t size mismatch (3 nodes)");

/* =========================================================================
 * P4 → MQTT: 事件帧 (42 字节, 触发式)
 * ========================================================================= */

typedef struct __attribute__((packed)) {
    /* 帧头 */
    uint8_t  frame_type;    // 0x02 = event frame
    uint8_t  node_id;       // 触发事件的节点
    uint16_t frame_seq;
    uint32_t event_ts;      // 事件时间戳 (ms)
    uint16_t session_id;
    uint8_t  task_id;

    /* 事件内容 */
    uint8_t  event_type;    // EVT_xxx
    float    event_value;   // 事件特征值
    float    euler_snap[3]; // 姿态角快照
    float    accel_snap[3]; // 加速度快照

    uint8_t  crc8;
} mqtt_event_frame_t;       // 42 字节

_Static_assert(sizeof(mqtt_event_frame_t) == 41, "mqtt_event_frame_t size mismatch");

/* =========================================================================
 * P4 → MQTT: 状态帧 (22 字节, 1Hz)
 * ========================================================================= */

typedef struct __attribute__((packed)) {
    uint8_t  frame_type;            // 0x03 = status frame
    uint8_t  node_mask_online;      // 在线节点 bitmask
    uint16_t session_id;
    uint32_t uptime_s;              // P4 运行时间 (s)

    uint8_t  battery[SMARTKEEP_NODE_MAX];  // 各节点电量 0~100%
    int8_t   rssi[SMARTKEEP_NODE_MAX];     // 各节点 RSSI (dBm)

    uint8_t  p4_battery;
    uint8_t  wifi_rssi;             // P4 到路由器 RSSI
    uint8_t  mqtt_reconnect_cnt;    // MQTT 重连次数
    uint8_t  task_id;

    uint8_t  crc8;
} mqtt_status_frame_t;              // 18 字节 (3节点)

_Static_assert(sizeof(mqtt_status_frame_t) == 19, "mqtt_status_frame_t size mismatch (3 nodes)");

/* =========================================================================
 * CRC 工具函数
 * ========================================================================= */

/** CRC-8 (poly=0x07, init=0x00) */
static inline uint8_t smartkeep_crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0x00;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x80) ? ((crc << 1) ^ 0x07) : (crc << 1);
        }
    }
    return crc;
}

/** CRC-16/CCITT (poly=0x1021, init=0xFFFF) */
static inline uint16_t smartkeep_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) : (crc << 1);
        }
    }
    return crc;
}

/** 校验 C3 UDP 包 CRC */
static inline bool smartkeep_pkt_verify(const node_packet_t *pkt)
{
    uint8_t calc = smartkeep_crc8((const uint8_t *)pkt,
                                  offsetof(node_packet_t, crc8));
    return calc == pkt->crc8;
}

#ifdef __cplusplus
}
#endif
