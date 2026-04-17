#!/usr/bin/env python3
"""
smartKeep MQTT 订阅客户端
实时显示接收到的所有帧类型 (data / event / status)
"""

import struct
import time
import os
from paho.mqtt import client as mqtt_client

# ========== 配置 ==========
BROKER_HOST = "101.132.80.40"
BROKER_PORT = 1883
USERNAME = "djrs"
PASSWORD = "111111"

# 设备 ID (根据实际 MAC 地址修改)
DEVICE_ID = "e22392"  # MAC 后 3 字节

# 节点数量
NODE_COUNT = 3

# Topic 订阅
TOPIC_ALL = f"smartkeep/{DEVICE_ID}/#"  # 订阅该设备所有 topic

# 任务名称映射
TASK_NAMES = {
    0x00: "IDLE",
    0x01: "STS",
    0x02: "TUG",
    0x03: "10MWT",
    0x04: "BALANCE",
    0x05: "FMA",
}

# 事件类型映射
EVENT_TYPES = {
    0x01: "STEP_ON",     # 脚跟着地
    0x02: "STEP_OFF",    # 脚尖离地
}

# ========== 全局状态 ==========
class State:
    """保存各类帧的最新数据"""
    def __init__(self):
        # 统计
        self.data_cnt = 0
        self.total_cnt = 0
        self.last_sec = int(time.time())
        self.fps = 0

        # 重绘控制 (避免闪烁)
        self.last_redraw_ms = 0
        self.REDRAW_INTERVAL_MS = 100  # 最小重绘间隔 100ms

        # 最新帧数据 (格式化后的字符串)
        self.latest_data: str = None      # 数据帧
        self.latest_event: str = None     # 事件帧
        self.latest_status: str = None    # 状态帧

        # 事件帧历史 (保留最近5条)
        self.event_history: list = []

        # 待重绘标记
        self.need_redraw = False

    def update_fps(self):
        """每秒更新 FPS"""
        now = int(time.time())
        if now != self.last_sec:
            self.fps = self.data_cnt
            self.data_cnt = 0
            self.last_sec = now

    def add_event(self, event_str: str):
        """添加事件到历史"""
        self.event_history.append(event_str)
        if len(self.event_history) > 5:
            self.event_history.pop(0)
        self.latest_event = event_str

    def should_redraw(self) -> bool:
        """检查是否应该重绘 (限流)"""
        now_ms = int(time.time() * 1000)
        if now_ms - self.last_redraw_ms >= self.REDRAW_INTERVAL_MS:
            self.last_redraw_ms = now_ms
            return True
        return False


state = State()


def parse_data_frame(payload: bytes) -> dict:
    """解析数据帧 (122B for 3 nodes)"""
    if len(payload) < 12:
        return {"error": f"payload too short: {len(payload)}"}

    # 帧头
    frame_type = payload[0]
    node_mask = payload[1]
    frame_seq = int.from_bytes(payload[2:4], 'little')
    frame_ts = int.from_bytes(payload[4:8], 'little')
    session_id = int.from_bytes(payload[8:10], 'little')
    task_id = payload[10]

    # 节点数据
    nodes = []
    for i in range(NODE_COUNT):
        offset = 12 + i * 36
        if (node_mask >> i) & 1 and offset + 36 <= len(payload):
            nd = payload[offset:offset + 36]
            nodes.append({
                "id": i + 1,
                "euler": struct.unpack('<fff', nd[0:12]),
                "accel": struct.unpack('<fff', nd[12:24]),
                "gyro_norm": struct.unpack('<f', nd[24:28])[0],
                "jerk": struct.unpack('<f', nd[28:32])[0],
                "step_flag": nd[32],
                "seq": int.from_bytes(nd[34:36], 'little'),
            })

    return {
        "frame_type": "data",
        "node_mask": node_mask,
        "frame_seq": frame_seq,
        "frame_ts": frame_ts,
        "session_id": session_id,
        "task_id": task_id,
        "nodes": nodes,
    }


def parse_event_frame(payload: bytes) -> dict:
    """解析事件帧 (41B)"""
    if len(payload) < 11:
        return {"error": f"payload too short: {len(payload)}"}

    frame_type = payload[0]
    event_type = payload[1]
    frame_seq = int.from_bytes(payload[2:4], 'little')
    event_ts = int.from_bytes(payload[4:12], 'little')
    node_id = payload[12]
    session_id = int.from_bytes(payload[13:15], 'little')
    task_id = payload[15]
    event_value = struct.unpack('<f', payload[16:20])[0]

    return {
        "frame_type": "event",
        "event_type": event_type,
        "frame_seq": frame_seq,
        "event_ts": event_ts,
        "node_id": node_id,
        "session_id": session_id,
        "task_id": task_id,
        "event_value": event_value,
    }


def parse_status_frame(payload: bytes) -> dict:
    """解析状态帧 (19B for 3 nodes)"""
    if len(payload) < 18:
        return {"error": f"payload too short: {len(payload)}"}

    frame_type = payload[0]
    session_id = int.from_bytes(payload[2:4], 'little')
    uptime_s = int.from_bytes(payload[4:8], 'little')
    task_id = payload[8]
    node_mask = payload[9]

    battery = list(payload[10:10+NODE_COUNT])
    rssi = [b if b < 128 else b - 256 for b in payload[10+NODE_COUNT:10+2*NODE_COUNT]]

    return {
        "frame_type": "status",
        "session_id": session_id,
        "uptime_s": uptime_s,
        "task_id": task_id,
        "node_mask": node_mask,
        "battery": battery,
        "rssi": rssi,
    }


def format_data_frame(data: dict) -> str:
    """格式化数据帧显示 (紧凑版)"""
    lines = []
    lines.append(f"  ts={data['frame_ts']:8d}ms  seq={data['frame_seq']:5d}  mask=0x{data['node_mask']:02x}  "
                 f"session={data['session_id']:04x}  task={TASK_NAMES.get(data['task_id'], '?')}")

    for node in data.get("nodes", []):
        e = node["euler"]
        a = node["accel"]
        step = "HEEL" if node["step_flag"] == 1 else ("TOE" if node["step_flag"] == 2 else "-")
        lines.append(f"  #{node['id']}: euler=({e[0]:6.1f},{e[1]:6.1f},{e[2]:6.1f})°  "
                     f"accel=({a[0]:5.2f},{a[1]:5.2f},{a[2]:5.2f})  gyro={node['gyro_norm']:5.1f}  {step}")

    return "\n".join(lines)


def format_event_frame(data: dict) -> str:
    """格式化事件帧显示"""
    evt_name = EVENT_TYPES.get(data["event_type"], f"0x{data['event_type']:02x}")
    ts = time.strftime('%H:%M:%S')
    return f"  [{ts}] {evt_name}  node=#{data['node_id']}  value={data['event_value']:.2f}"


def format_status_frame(data: dict) -> str:
    """格式化状态帧显示"""
    lines = []
    lines.append(f"  uptime={data['uptime_s']}s  session={data['session_id']:04x}  "
                 f"task={TASK_NAMES.get(data['task_id'], '?')}")
    lines.append(f"  online: {bin(data['node_mask']).count('1')}/{NODE_COUNT}  mask=0x{data['node_mask']:02x}")

    bats = []
    for i in range(NODE_COUNT):
        if (data['node_mask'] >> i) & 1:
            bats.append(f"#{i+1}:{data['battery'][i]:3d}%")
    if bats:
        lines.append(f"  battery: " + "  ".join(bats))

    return "\n".join(lines)


# ========== MQTT 回调 ==========
def on_connect(client, userdata, flags, rc, properties=None):
    if rc == 0:
        print(f"\n✓ Connected to {BROKER_HOST}:{BROKER_PORT}")
        client.subscribe(TOPIC_ALL, qos=0)
        print(f"✓ Subscribed to: {TOPIC_ALL}\n")
    else:
        print(f"✗ Connection failed: rc={rc}")


def on_disconnect(client, userdata, rc, properties=None):
    print(f"\n⚠ Disconnected: rc={rc}")


def redraw_screen():
    """重绘整个屏幕，显示所有帧的最新状态"""
    os.system('cls' if os.name == 'nt' else 'clear')

    print(f"\n{'═' * 60}")
    print(f"  smartKeep MQTT Monitor  |  {time.strftime('%H:%M:%S')}")
    print(f"{'═' * 60}")
    print(f"  FPS: {state.fps:3d}  |  Total: {state.total_cnt}")
    print(f"{'═' * 60}")

    # 数据帧区域
    print(f"\n  [DATA FRAME]")
    print(f"  {'─' * 56}")
    if state.latest_data:
        print(state.latest_data)
    else:
        print(f"  (等待数据...)")

    # 状态帧区域
    print(f"\n  [STATUS FRAME]")
    print(f"  {'─' * 56}")
    if state.latest_status:
        print(state.latest_status)
    else:
        print(f"  (等待状态...)")

    # 事件帧区域
    print(f"\n  [EVENT HISTORY] (最近5条)")
    print(f"  {'─' * 56}")
    if state.event_history:
        for evt in state.event_history:
            print(evt)
    else:
        print(f"  (等待事件...)")

    print(f"\n{'═' * 60}")
    print(f"  Press Ctrl+C to exit")


def on_message(client, userdata, msg):
    """消息回调 - 分别保存各类帧并刷新显示"""
    topic = msg.topic
    payload = msg.payload

    # 解析 topic 中的帧类型
    parts = topic.split("/")
    frame_type = parts[-1] if len(parts) >= 4 else "unknown"

    # 更新统计
    state.total_cnt += 1
    if frame_type == "data":
        state.data_cnt += 1

    state.update_fps()

    # 根据帧类型解析并保存
    if frame_type == "data":
        data = parse_data_frame(payload)
        if "error" not in data:
            state.latest_data = format_data_frame(data)
            state.need_redraw = True

    elif frame_type == "event":
        data = parse_event_frame(payload)
        if "error" not in data:
            evt_str = format_event_frame(data)
            state.add_event(evt_str)
            state.need_redraw = True

    elif frame_type == "status":
        data = parse_status_frame(payload)
        if "error" not in data:
            state.latest_status = format_status_frame(data)
            state.need_redraw = True

    # 限流重绘：只有标记需要重绘 且 时间间隔足够时才重绘
    if state.need_redraw and state.should_redraw():
        state.need_redraw = False
        redraw_screen()


# ========== 主函数 ==========
def main():
    client_id = f"Monitor_{int(time.time())}"

    client = mqtt_client.Client(
        client_id=client_id,
        protocol=mqtt_client.MQTTv5,
        callback_api_version=mqtt_client.CallbackAPIVersion.VERSION2
    )

    client.username_pw_set(USERNAME, PASSWORD)
    client.on_connect = on_connect
    client.on_disconnect = on_disconnect
    client.on_message = on_message

    print(f"Connecting to {BROKER_HOST}:{BROKER_PORT} ...")

    try:
        client.connect(BROKER_HOST, BROKER_PORT, keepalive=120)
        client.loop_forever()
    except KeyboardInterrupt:
        print("\n\nBye!")
    except Exception as e:
        print(f"Error: {e}")


if __name__ == "__main__":
    main()
