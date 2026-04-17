#!/usr/bin/env python3
"""
smartKeep TUG Full Test - 三节点融合 TUG 量表测试

Features:
  - 三节点融合: 腰部(1) + 左脚(2) + 右脚(3)
  - 完整 TUG 流程: 起立 → 行走去 → 转身 → 行走回 → 坐下
  - 自动阶段检测和切换
  - 实时三节点图表
  - 完整 TUG 报告

Usage:
    python tug_full.py                    # Default: Waist=1, Left=2, Right=3
    python tug_full.py --distance 3.0     # Set walk distance

Dependencies:
    pip install matplotlib
"""

import socket
import struct
import argparse
import time
import math
from enum import Enum
from collections import deque
from dataclasses import dataclass, field
from typing import Optional, List, Dict
from datetime import datetime
from threading import Thread, Event

# Try to import matplotlib
try:
    import matplotlib.pyplot as plt
    from matplotlib.animation import FuncAnimation
    import matplotlib
    matplotlib.use('TkAgg')

    import matplotlib.font_manager as fm
    chinese_fonts = ['SimHei', 'Microsoft YaHei', 'STHeiti']
    font_found = None
    for font_name in chinese_fonts:
        try:
            font_path = fm.findfont(font_name)
            if 'generic' not in font_path.lower():
                font_found = font_name
                break
        except:
            continue

    if font_found:
        plt.rcParams['font.sans-serif'] = [font_found]
        plt.rcParams['axes.unicode_minus'] = False

    HAS_MATPLOTLIB = True
except ImportError:
    HAS_MATPLOTLIB = False
    print("Warning: matplotlib not found, chart disabled")
    print("Install: pip install matplotlib")


# =============================================================================
# Packet Parsing (44 bytes)
# =============================================================================

PKT_FMT = '<BBHIffffffffBBxx'
PKT_SIZE = struct.calcsize(PKT_FMT)

FIELD_NAMES = [
    'node_id', 'battery', 'seq', 'timestamp',
    'roll', 'pitch', 'yaw',
    'ax', 'ay', 'az',
    'gyro_norm', 'jerk',
    'step_flag', 'crc8'
]


def crc8_calc(data: bytes) -> int:
    """CRC-8 checksum"""
    crc = 0x00
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = ((crc << 1) ^ 0x07) if (crc & 0x80) else (crc << 1)
            crc &= 0xFF
    return crc


def parse_packet(data: bytes) -> Optional[dict]:
    """Parse 44-byte packet"""
    if len(data) != PKT_SIZE:
        return None
    fields = struct.unpack(PKT_FMT, data)
    pkt = dict(zip(FIELD_NAMES, fields))
    pkt['crc_ok'] = (pkt['crc8'] == crc8_calc(data[:41]))
    return pkt


# =============================================================================
# ANSI Color codes
# =============================================================================

COLOR_RED = '\033[91m'
COLOR_GREEN = '\033[92m'
COLOR_YELLOW = '\033[93m'
COLOR_BLUE = '\033[94m'
COLOR_MAGENTA = '\033[95m'
COLOR_CYAN = '\033[96m'
COLOR_RESET = '\033[0m'
COLOR_BOLD = '\033[1m'


# =============================================================================
# TUG State Definition
# =============================================================================

class TUGState(Enum):
    IDLE = 0
    WAITING_STABLE = 1
    SITTING = 2
    STAND_UP = 3
    WALK_OUT = 4
    TURNING = 5
    WALK_BACK = 6
    SIT_DOWN = 7
    COMPLETED = 8


STATE_NAMES = {
    TUGState.IDLE: "IDLE",
    TUGState.WAITING_STABLE: "WAITING_STABLE",
    TUGState.SITTING: "SITTING",
    TUGState.STAND_UP: "STAND_UP",
    TUGState.WALK_OUT: "WALK_OUT",
    TUGState.TURNING: "TURNING",
    TUGState.WALK_BACK: "WALK_BACK",
    TUGState.SIT_DOWN: "SIT_DOWN",
    TUGState.COMPLETED: "COMPLETED",
}

STATE_COLORS = {
    TUGState.IDLE: COLOR_RESET,
    TUGState.WAITING_STABLE: COLOR_YELLOW,
    TUGState.SITTING: COLOR_CYAN,
    TUGState.STAND_UP: COLOR_MAGENTA,
    TUGState.WALK_OUT: COLOR_GREEN,
    TUGState.TURNING: COLOR_BLUE,
    TUGState.WALK_BACK: COLOR_GREEN,
    TUGState.SIT_DOWN: COLOR_MAGENTA,
    TUGState.COMPLETED: COLOR_BOLD + COLOR_GREEN,
}


# =============================================================================
# Detection Parameters
# =============================================================================

SAMPLE_RATE = 50

# Waist detection (Node 1)
STABLE_WINDOW = 150                # Stable detection window (3 seconds)
STABLE_THRESHOLD = 8.0             # Stable threshold (deg) - relaxed
FLEXION_THRESHOLD = 20.0           # Stand up flexion (deg)
RECOVERY_THRESHOLD = 10.0          # Stand up recovery (deg)
MIN_FLEXION_DURATION = 0.3
MAX_FLEXION_DURATION = 5.0
TURN_START_VELOCITY = 40.0         # Turn start (deg/s) - increased
TURN_END_VELOCITY = 15.0           # Turn end (deg/s)
TURN_ANGLE_THRESHOLD = 160.0       # Turn angle (deg)
SIT_FLEXION_THRESHOLD = 15.0       # Sit down flexion (deg) - lowered from 25
IMPACT_THRESHOLD = -12.0           # Impact threshold (m/s²) - relaxed
SIT_STABILITY_THRESHOLD = 12.0     # Sit down stability (deg)

# Walk phase protection
MIN_WALK_STEPS = 6                  # Minimum steps before phase transition

# Gait detection (Node 2 + 3) - Roll wave detection
ROLL_RISE_THRESHOLD = 30.0          # Roll rise threshold (deg)
ROLL_PEAK_THRESHOLD = 40.0          # Roll peak threshold for step detection
ROLL_FALL_THRESHOLD = 20.0          # Roll fall threshold (return to baseline)
ROLL_AMPLITUDE_MIN = 30.0           # Minimum roll amplitude for valid step
AY_IMPACT_THRESHOLD = -12.0         # ay impact threshold for landing (m/s²)
STEP_MIN_INTERVAL = 0.4             # Minimum time between steps (s)
STEP_MAX_INTERVAL = 2.0             # Maximum time for one step (s)

# Plot window
PLOT_WINDOW = 300


# =============================================================================
# Data Classes
# =============================================================================

@dataclass
class TUGMetrics:
    """TUG test metrics"""
    # Stand up phase
    stand_up_start: float = 0.0
    stand_up_end: float = 0.0
    stand_up_duration: float = 0.0
    max_flexion_angle: float = 0.0
    peak_angular_velocity: float = 0.0

    # Walk out phase
    walk_out_start: float = 0.0
    walk_out_end: float = 0.0
    walk_out_duration: float = 0.0
    walk_out_steps: int = 0
    walk_out_speed: float = 0.0
    walk_out_symmetry: float = 0.0

    # Turn phase
    turn_start: float = 0.0
    turn_end: float = 0.0
    turn_duration: float = 0.0
    turn_angle: float = 0.0
    turn_stability: float = 0.0

    # Walk back phase
    walk_back_start: float = 0.0
    walk_back_end: float = 0.0
    walk_back_duration: float = 0.0
    walk_back_steps: int = 0
    walk_back_speed: float = 0.0
    walk_back_symmetry: float = 0.0

    # Sit down phase
    sit_down_start: float = 0.0
    sit_down_end: float = 0.0
    sit_down_duration: float = 0.0
    impact_gforce: float = 0.0

    # Summary
    total_duration: float = 0.0


# =============================================================================
# Step Detector - Roll Wave Detection
# =============================================================================

class StepDetector:
    """
    Step detection using Roll wave pattern

    Detection logic:
    1. Detect Roll valley (lowest point) - foot on ground
    2. Roll rises from valley to peak - foot swinging forward
    3. Roll reaches peak + ay impact - landing detected
    4. Alternating between left and right foot
    """

    def __init__(self, node_id: int, side: str):
        self.node_id = node_id
        self.side = side

        # State
        self.state = 'stance'  # 'stance' or 'swing'
        self.swing_start: Optional[float] = None
        self.roll_valley: float = 0.0
        self.roll_peak: float = 0.0
        self.last_step_time: Optional[float] = None

        # Events
        self.steps: List[float] = []  # Step times (landing)
        self.swing_times: List[float] = []  # Swing phase durations

        # Previous values
        self.prev_roll: Optional[float] = None
        self.prev_time: Optional[float] = None
        self.roll_buffer: deque = deque(maxlen=10)  # For finding valley/peak

    def update(self, t: float, roll: float, ay: float) -> Optional[str]:
        """
        Process sensor data and detect step events

        Returns: 'step' when a step is detected (landing), or None
        """
        event = None

        # Update roll buffer
        self.roll_buffer.append(roll)

        # Calculate roll trend
        roll_trend = 0.0
        if self.prev_roll is not None:
            roll_trend = roll - self.prev_roll

        # State machine
        if self.state == 'stance':
            # Looking for roll rise (start of swing)
            if roll_trend > 0 and roll > self.roll_valley + ROLL_RISE_THRESHOLD:
                # Start of swing phase
                self.state = 'swing'
                self.swing_start = t
                self.roll_peak = roll

        elif self.state == 'swing':
            # Track roll peak
            if roll > self.roll_peak:
                self.roll_peak = roll

            # Check for landing: roll falling + ay impact
            roll_amplitude = self.roll_peak - self.roll_valley

            # Landing conditions:
            # 1. Roll has started falling from peak
            # 2. Roll amplitude is significant
            # 3. ay shows impact
            # 4. Enough time has passed
            time_ok = self.swing_start and (t - self.swing_start) > STEP_MIN_INTERVAL
            roll_falling = roll_trend < 0 and roll < self.roll_peak - ROLL_FALL_THRESHOLD
            valid_amplitude = roll_amplitude > ROLL_AMPLITUDE_MIN
            ay_impact = ay < AY_IMPACT_THRESHOLD

            if time_ok and roll_falling and valid_amplitude:
                # Landing detected!
                self.steps.append(t)

                if self.swing_start:
                    swing_duration = t - self.swing_start
                    self.swing_times.append(swing_duration)

                self.last_step_time = t
                event = 'step'

                # Reset for next step
                self.state = 'stance'
                self.roll_valley = roll
                self.roll_peak = roll
                self.swing_start = None

            # Timeout: if swing takes too long, reset
            if self.swing_start and (t - self.swing_start) > STEP_MAX_INTERVAL:
                self.state = 'stance'
                self.roll_valley = roll
                self.roll_peak = roll
                self.swing_start = None

        # Update valley when in stance
        if self.state == 'stance':
            if roll < self.roll_valley or self.roll_valley == 0:
                self.roll_valley = roll

        # Store previous values
        self.prev_roll = roll
        self.prev_time = t

        return event

    def get_step_count(self) -> int:
        return len(self.steps)

    def reset(self):
        self.state = 'stance'
        self.swing_start = None
        self.roll_valley = 0.0
        self.roll_peak = 0.0
        self.last_step_time = None
        self.steps.clear()
        self.swing_times.clear()
        self.prev_roll = None
        self.prev_time = None
        self.roll_buffer.clear()


# =============================================================================
# Data Buffer
# =============================================================================

class DataBuffer:
    """Thread-safe three-node data buffer"""

    def __init__(self, maxlen: int = PLOT_WINDOW):
        self.maxlen = maxlen
        # Waist (Node 1)
        self.waist_timestamps: deque = deque(maxlen=maxlen)
        self.waist_roll: deque = deque(maxlen=maxlen)
        self.waist_pitch: deque = deque(maxlen=maxlen)
        self.waist_yaw: deque = deque(maxlen=maxlen)
        self.waist_ay: deque = deque(maxlen=maxlen)
        # Left foot (Node 2)
        self.left_timestamps: deque = deque(maxlen=maxlen)
        self.left_roll: deque = deque(maxlen=maxlen)
        self.left_pitch: deque = deque(maxlen=maxlen)
        self.left_yaw: deque = deque(maxlen=maxlen)
        # Right foot (Node 3)
        self.right_timestamps: deque = deque(maxlen=maxlen)
        self.right_roll: deque = deque(maxlen=maxlen)
        self.right_pitch: deque = deque(maxlen=maxlen)
        self.right_yaw: deque = deque(maxlen=maxlen)
        # Lock
        self.lock = Event()
        self.lock.set()
        # Events
        self.events: List[tuple] = []

    def append_waist(self, t: float, roll: float, pitch: float, yaw: float, ay: float):
        self.lock.clear()
        self.waist_timestamps.append(t)
        self.waist_roll.append(roll)
        self.waist_pitch.append(pitch)
        self.waist_yaw.append(yaw)
        self.waist_ay.append(ay)
        self.lock.set()

    def append_left(self, t: float, roll: float, pitch: float, yaw: float):
        self.lock.clear()
        self.left_timestamps.append(t)
        self.left_roll.append(roll)
        self.left_pitch.append(pitch)
        self.left_yaw.append(yaw)
        self.lock.set()

    def append_right(self, t: float, roll: float, pitch: float, yaw: float):
        self.lock.clear()
        self.right_timestamps.append(t)
        self.right_roll.append(roll)
        self.right_pitch.append(pitch)
        self.right_yaw.append(yaw)
        self.lock.set()

    def add_event(self, t: float, event_name: str):
        self.events.append((t, event_name))

    def get_waist_data(self):
        self.lock.wait()
        return (
            list(self.waist_timestamps),
            list(self.waist_roll),
            list(self.waist_pitch),
            list(self.waist_yaw),
            list(self.waist_ay)
        )

    def get_left_data(self):
        self.lock.wait()
        return (
            list(self.left_timestamps),
            list(self.left_roll),
            list(self.left_pitch),
            list(self.left_yaw)
        )

    def get_right_data(self):
        self.lock.wait()
        return (
            list(self.right_timestamps),
            list(self.right_roll),
            list(self.right_pitch),
            list(self.right_yaw)
        )


# =============================================================================
# TUG State Machine
# =============================================================================

class TUGStateMachine:
    """Three-node fusion TUG state machine"""

    def __init__(self, buffer: DataBuffer, distance: float = 3.0):
        self.buffer = buffer
        self.distance = distance
        self.state = TUGState.IDLE
        self.metrics = TUGMetrics()

        # Waist detection
        self.baseline_roll: float = 0.0
        self.baseline_yaw: float = 0.0
        self.roll_buffer: deque = deque(maxlen=STABLE_WINDOW)
        self.pitch_buffer: deque = deque(maxlen=STABLE_WINDOW)
        self.flexion_start: Optional[float] = None
        self.max_roll_during_flexion: float = 0.0
        self.peak_gyro: float = 0.0
        self.turn_start_yaw: float = 0.0
        self.prev_yaw: float = 0.0
        self.roll_during_turn: List[float] = []
        self.pitch_during_turn: List[float] = []
        self.sit_down_start_time: Optional[float] = None
        self.impact_detected: bool = False
        self.min_ay: float = -10.0
        self._sit_stable_start: Optional[float] = None

        # Gait detection
        self.left_detector = StepDetector(2, 'left')
        self.right_detector = StepDetector(3, 'right')
        self.next_expected: Optional[str] = None
        self.last_global_step: Optional[float] = None

        # Walk phase tracking
        self.current_walk_phase: Optional[str] = None  # 'out' or 'back'

        # Test timing
        self.test_start_time: float = 0.0

        # Debug
        self.last_stable_print: float = 0.0

    def _std(self, data: List[float]) -> float:
        if len(data) < 2:
            return 0.0
        mean = sum(data) / len(data)
        variance = sum((x - mean) ** 2 for x in data) / len(data)
        return math.sqrt(variance)

    def update(self, pkt: dict, rel_time: float) -> Optional[str]:
        node_id = pkt['node_id']
        event = None

        if node_id == 1:
            event = self._process_waist(pkt, rel_time)
        elif node_id in [2, 3]:
            event = self._process_feet(pkt, rel_time)

        if event:
            self.buffer.add_event(rel_time, event)

        if node_id == 1:
            self.prev_yaw = pkt['yaw']

        return event

    def _process_waist(self, pkt: dict, rel_time: float) -> Optional[str]:
        """Process waist node (Node 1) data"""
        roll = pkt['roll']
        pitch = pkt['pitch']
        yaw = pkt['yaw']
        gyro_norm = pkt['gyro_norm']
        ay = pkt['ay']

        event = None

        if self.state == TUGState.IDLE:
            self.state = TUGState.WAITING_STABLE
            return "START_WAITING"

        elif self.state == TUGState.WAITING_STABLE:
            self.roll_buffer.append(roll)
            self.pitch_buffer.append(pitch)

            if len(self.roll_buffer) >= STABLE_WINDOW:
                roll_std = self._std(list(self.roll_buffer))
                pitch_std = self._std(list(self.pitch_buffer))

                # Print status every 0.5 seconds
                if rel_time - self.last_stable_print > 0.5:
                    self.last_stable_print = rel_time
                    print(f"  [Waiting] Roll std: {roll_std:.1f}°, Pitch std: {pitch_std:.1f}° (threshold: {STABLE_THRESHOLD}°)")

                if roll_std < STABLE_THRESHOLD and pitch_std < STABLE_THRESHOLD:
                    self.baseline_roll = sum(self.roll_buffer) / len(self.roll_buffer)
                    self.state = TUGState.SITTING
                    self.test_start_time = rel_time
                    return "STABLE_DETECTED"

        elif self.state == TUGState.SITTING:
            roll_delta = abs(roll - self.baseline_roll)

            if self.flexion_start is None:
                if roll_delta > FLEXION_THRESHOLD:
                    self.flexion_start = rel_time
                    self.metrics.stand_up_start = rel_time
                    self.max_roll_during_flexion = roll_delta
                    self.peak_gyro = gyro_norm
            else:
                self.max_roll_during_flexion = max(self.max_roll_during_flexion, roll_delta)
                self.peak_gyro = max(self.peak_gyro, gyro_norm)

                if roll_delta < RECOVERY_THRESHOLD:
                    duration = rel_time - self.flexion_start
                    if MIN_FLEXION_DURATION < duration < MAX_FLEXION_DURATION:
                        self.metrics.stand_up_end = rel_time
                        self.metrics.stand_up_duration = duration
                        self.metrics.max_flexion_angle = self.max_roll_during_flexion
                        self.metrics.peak_angular_velocity = self.peak_gyro

                        self.flexion_start = None
                        self.state = TUGState.WALK_OUT
                        self.current_walk_phase = 'out'
                        self._start_walk_phase(rel_time)
                        return "STAND_UP_COMPLETE"

        elif self.state == TUGState.WALK_OUT:
            yaw_velocity = abs(yaw - self.prev_yaw) * SAMPLE_RATE

            # Must have at least 6 steps before turning
            total_steps = self.left_detector.get_step_count() + self.right_detector.get_step_count()

            if yaw_velocity > TURN_START_VELOCITY and total_steps >= 6:
                self._end_walk_phase(rel_time, 'out')
                self.turn_start_yaw = yaw
                self.metrics.turn_start = rel_time
                self.roll_during_turn = []
                self.pitch_during_turn = []
                self.state = TUGState.TURNING
                return "TURN_START"

        elif self.state == TUGState.TURNING:
            yaw_delta = abs(yaw - self.turn_start_yaw)
            if yaw_delta > 180:
                yaw_delta = 360 - yaw_delta

            self.roll_during_turn.append(roll)
            self.pitch_during_turn.append(pitch)

            # Turn complete: just Yaw change > 160°
            if yaw_delta > TURN_ANGLE_THRESHOLD:
                self.metrics.turn_end = rel_time
                self.metrics.turn_duration = rel_time - self.metrics.turn_start
                self.metrics.turn_angle = yaw_delta

                if self.roll_during_turn and self.pitch_during_turn:
                    self.metrics.turn_stability = (
                        self._std(self.roll_during_turn) +
                        self._std(self.pitch_during_turn)
                    )

                self.state = TUGState.WALK_BACK
                self.current_walk_phase = 'back'
                self._start_walk_phase(rel_time)
                return "TURN_COMPLETE"

        elif self.state == TUGState.WALK_BACK:
            total_steps = self.left_detector.get_step_count() + self.right_detector.get_step_count()

            # Only check for sit down after at least 6 steps
            if total_steps >= 6:
                roll_delta = abs(roll - self.baseline_roll)

                if self.sit_down_start_time is None:
                    if roll_delta > SIT_FLEXION_THRESHOLD:
                        self.sit_down_start_time = rel_time
                        self.metrics.sit_down_start = rel_time
                        self._end_walk_phase(rel_time, 'back')
                        self.state = TUGState.SIT_DOWN
                        return "SIT_DOWN_START"

        elif self.state == TUGState.SIT_DOWN:
            roll_delta = abs(roll - self.baseline_roll)

            # Detect impact (ay spike down)
            if ay < IMPACT_THRESHOLD:
                self.impact_detected = True
                self.min_ay = min(self.min_ay, ay)

            # Sit down complete conditions:
            # 1. Impact detected
            # 2. Roll is relatively stable (within threshold of baseline)
            if self.impact_detected and roll_delta < SIT_STABILITY_THRESHOLD:
                if self.sit_down_start_time is not None:
                    self.metrics.sit_down_end = rel_time
                    self.metrics.sit_down_duration = rel_time - self.sit_down_start_time
                self.metrics.impact_gforce = abs(self.min_ay - (-10.0)) / 9.8
                self.metrics.total_duration = rel_time - self.test_start_time

                self.state = TUGState.COMPLETED
                return "SIT_DOWN_COMPLETE"

            # Fallback: if roll is very close to baseline and stable, complete
            if roll_delta < SIT_STABILITY_THRESHOLD * 0.5:
                # Check if stable for a short time
                if not hasattr(self, '_sit_stable_start') or self._sit_stable_start is None:
                    self._sit_stable_start = rel_time
                elif rel_time - self._sit_stable_start > 0.5:
                    if self.sit_down_start_time is not None:
                        self.metrics.sit_down_end = rel_time
                        self.metrics.sit_down_duration = rel_time - self.sit_down_start_time
                    self.metrics.impact_gforce = abs(self.min_ay - (-10.0)) / 9.8 if self.impact_detected else 0.0
                    self.metrics.total_duration = rel_time - self.test_start_time
                    self.state = TUGState.COMPLETED
                    return "SIT_DOWN_COMPLETE"
            else:
                self._sit_stable_start = None

        return event

    def _process_feet(self, pkt: dict, rel_time: float) -> Optional[str]:
        """Process feet nodes (Node 2, 3) data using Roll wave detection"""
        if self.state not in [TUGState.WALK_OUT, TUGState.WALK_BACK]:
            return None

        node_id = pkt['node_id']
        roll = pkt['roll']
        ay = pkt['ay']

        event = None

        if node_id == 2:  # Left foot
            evt = self.left_detector.update(rel_time, roll, ay)
            if evt == 'step':
                if self._check_gait_accept(rel_time, 'left'):
                    self._on_step(rel_time, 'left')
                    event = f"LEFT_STEP_{self.current_walk_phase.upper()}"
                else:
                    # Reject - too close to previous step
                    pass

        elif node_id == 3:  # Right foot
            evt = self.right_detector.update(rel_time, roll, ay)
            if evt == 'step':
                if self._check_gait_accept(rel_time, 'right'):
                    self._on_step(rel_time, 'right')
                    event = f"RIGHT_STEP_{self.current_walk_phase.upper()}"
                else:
                    # Reject - too close to previous step
                    pass

        return event

    def _start_walk_phase(self, t: float):
        """Start a walk phase (out or back)"""
        self.left_detector.reset()
        self.right_detector.reset()
        self.next_expected = None
        self.last_global_step = None

        if self.current_walk_phase == 'out':
            self.metrics.walk_out_start = t
        else:
            self.metrics.walk_back_start = t

    def _end_walk_phase(self, t: float, phase: str):
        """End a walk phase and calculate metrics"""
        if phase == 'out':
            self.metrics.walk_out_end = t
            self.metrics.walk_out_duration = t - self.metrics.walk_out_start
            self.metrics.walk_out_steps = (
                self.left_detector.get_step_count() +
                self.right_detector.get_step_count()
            )
            if self.metrics.walk_out_duration > 0:
                self.metrics.walk_out_speed = self.distance / self.metrics.walk_out_duration
            self.metrics.walk_out_symmetry = self._calc_symmetry(
                self.left_detector.swing_times,
                self.right_detector.swing_times
            )
        else:
            self.metrics.walk_back_end = t
            self.metrics.walk_back_duration = t - self.metrics.walk_back_start
            self.metrics.walk_back_steps = (
                self.left_detector.get_step_count() +
                self.right_detector.get_step_count()
            )
            if self.metrics.walk_back_duration > 0:
                self.metrics.walk_back_speed = self.distance / self.metrics.walk_back_duration
            self.metrics.walk_back_symmetry = self._calc_symmetry(
                self.left_detector.swing_times,
                self.right_detector.swing_times
            )

    def _check_gait_accept(self, t: float, side: str) -> bool:
        """Check if step should be accepted (alternating pattern)"""
        if self.next_expected is None:
            self.next_expected = 'right' if side == 'left' else 'left'
            self.last_global_step = t
            return True
        elif self.next_expected == side:
            self.next_expected = 'right' if side == 'left' else 'left'
            self.last_global_step = t
            return True
        else:
            return False

    def _on_step(self, t: float, side: str):
        """Handle step event"""
        pass  # Just for logging, step already recorded in detector

    def _calc_symmetry(self, left: List[float], right: List[float]) -> float:
        if not left or not right:
            return 0.0
        left_mean = sum(left) / len(left)
        right_mean = sum(right) / len(right)
        avg = (left_mean + right_mean) / 2
        if avg == 0:
            return 0.0
        return max(0.0, min(100.0, (1 - abs(left_mean - right_mean) / avg) * 100))

    def reset(self):
        self.state = TUGState.IDLE
        self.metrics = TUGMetrics()
        self.baseline_roll = 0.0
        self.baseline_yaw = 0.0
        self.roll_buffer.clear()
        self.pitch_buffer.clear()
        self.flexion_start = None
        self.max_roll_during_flexion = 0.0
        self.peak_gyro = 0.0
        self.turn_start_yaw = 0.0
        self.prev_yaw = 0.0
        self.roll_during_turn.clear()
        self.pitch_during_turn.clear()
        self.sit_down_start_time = None
        self.impact_detected = False
        self.min_ay = -10.0
        self._sit_stable_start = None
        self.left_detector.reset()
        self.right_detector.reset()
        self.next_expected = None
        self.last_global_step = None
        self.current_walk_phase = None
        self.test_start_time = 0.0
        self.last_stable_print = 0.0


# =============================================================================
# Real-time Plotter
# =============================================================================

class TUGPlotter:
    """Real-time three-node TUG visualization"""

    def __init__(self, buffer: DataBuffer, state_machine: TUGStateMachine):
        self.buffer = buffer
        self.state_machine = state_machine

        self.fig, self.axes = plt.subplots(4, 1, figsize=(12, 10))
        self.fig.suptitle('TUG Full Test - Real-time Data', fontsize=14, fontweight='bold')

        # Waist (Node 1)
        self.ax1 = self.axes[0]
        self.ax1.set_ylabel('Waist (deg)')
        self.ax1.grid(True, alpha=0.3)
        self.line_waist_roll, = self.ax1.plot([], [], 'r-', label='Roll', linewidth=1.5)
        self.line_waist_pitch, = self.ax1.plot([], [], 'g-', label='Pitch', linewidth=1.5)
        self.line_waist_yaw, = self.ax1.plot([], [], 'b-', label='Yaw', linewidth=1.5)
        self.baseline_line = self.ax1.axhline(y=0, color='r', linestyle='--', alpha=0.5)
        self.ax1.legend(loc='upper right')

        # Left foot (Node 2)
        self.ax2 = self.axes[1]
        self.ax2.set_ylabel('Left Foot (deg)')
        self.ax2.grid(True, alpha=0.3)
        self.line_left_roll, = self.ax2.plot([], [], 'r-', label='Roll', linewidth=1.5)
        self.line_left_pitch, = self.ax2.plot([], [], 'g-', label='Pitch', linewidth=1.5)
        self.line_left_yaw, = self.ax2.plot([], [], 'b-', label='Yaw', linewidth=1.5)
        self.ax2.legend(loc='upper right')

        # Right foot (Node 3)
        self.ax3 = self.axes[2]
        self.ax3.set_ylabel('Right Foot (deg)')
        self.ax3.grid(True, alpha=0.3)
        self.line_right_roll, = self.ax3.plot([], [], 'r-', label='Roll', linewidth=1.5)
        self.line_right_pitch, = self.ax3.plot([], [], 'g-', label='Pitch', linewidth=1.5)
        self.line_right_yaw, = self.ax3.plot([], [], 'b-', label='Yaw', linewidth=1.5)
        self.ax3.legend(loc='upper right')

        # ay (Node 1)
        self.ax4 = self.axes[3]
        self.ax4.set_xlabel('Time (s)')
        self.ax4.set_ylabel('ay (m/s2)')
        self.ax4.grid(True, alpha=0.3)
        self.line_waist_ay, = self.ax4.plot([], [], 'm-', label='ay (Waist)', linewidth=1.5)
        self.impact_line = self.ax4.axhline(y=IMPACT_THRESHOLD, color='m', linestyle='--', alpha=0.5)
        self.ax4.legend(loc='upper right')

        self.status_text = self.fig.text(0.02, 0.98, '', fontsize=10,
                                          verticalalignment='top',
                                          bbox=dict(boxstyle='round', facecolor='wheat', alpha=0.8))

        self.event_lines = []
        plt.tight_layout(rect=[0, 0, 1, 0.95])

    def init_animation(self):
        self.line_waist_roll.set_data([], [])
        self.line_waist_pitch.set_data([], [])
        self.line_waist_yaw.set_data([], [])
        self.line_left_roll.set_data([], [])
        self.line_left_pitch.set_data([], [])
        self.line_left_yaw.set_data([], [])
        self.line_right_roll.set_data([], [])
        self.line_right_pitch.set_data([], [])
        self.line_right_yaw.set_data([], [])
        self.line_waist_ay.set_data([], [])
        return (self.line_waist_roll, self.line_waist_pitch, self.line_waist_yaw,
                self.line_left_roll, self.line_left_pitch, self.line_left_yaw,
                self.line_right_roll, self.line_right_pitch, self.line_right_yaw,
                self.line_waist_ay)

    def update(self, frame):
        # Get data
        wt, wr, wp, wy, way = self.buffer.get_waist_data()
        lt, lr, lp, ly = self.buffer.get_left_data()
        rt, rr, rp, ry = self.buffer.get_right_data()

        # Update waist
        if len(wt) >= 2:
            self.line_waist_roll.set_data(wt, wr)
            self.line_waist_pitch.set_data(wt, wp)
            self.line_waist_yaw.set_data(wt, wy)
            self.line_waist_ay.set_data(wt, way)
            self.baseline_line.set_ydata([self.state_machine.baseline_roll])

        # Update left
        if len(lt) >= 2:
            self.line_left_roll.set_data(lt, lr)
            self.line_left_pitch.set_data(lt, lp)
            self.line_left_yaw.set_data(lt, ly)

        # Update right
        if len(rt) >= 2:
            self.line_right_roll.set_data(rt, rr)
            self.line_right_pitch.set_data(rt, rp)
            self.line_right_yaw.set_data(rt, ry)

        # Autoscale
        for ax in self.axes:
            ax.relim()
            ax.autoscale_view()

        # Clear event lines
        for line in self.event_lines:
            line.remove()
        self.event_lines.clear()

        # Draw event lines
        colors = {
            'STABLE_DETECTED': 'green',
            'STAND_UP_COMPLETE': 'blue',
            'TURN_START': 'orange',
            'TURN_COMPLETE': 'purple',
            'SIT_DOWN_START': 'cyan',
            'SIT_DOWN_COMPLETE': 'red',
        }
        for t, event in self.buffer.events[-15:]:
            color = colors.get(event.split('_')[0], 'gray')
            for ax in self.axes:
                line = ax.axvline(x=t, color=color, linestyle='--', alpha=0.6)
                self.event_lines.append(line)

        # Update status
        state = self.state_machine.state
        state_name = STATE_NAMES.get(state, "UNKNOWN")
        state_color = STATE_COLORS.get(state, COLOR_RESET)
        m = self.state_machine.metrics

        status_lines = [f"State: {state_color}{state_name}{COLOR_RESET}"]

        if state == TUGState.SITTING:
            status_lines.append(f"Baseline Roll: {self.state_machine.baseline_roll:.1f} deg")

        elif state == TUGState.WALK_OUT:
            total = self.state_machine.left_detector.get_step_count() + self.state_machine.right_detector.get_step_count()
            status_lines.append(f"Walk OUT Steps: {total} (need 6 for turn)")
            status_lines.append(f"Left: {self.state_machine.left_detector.get_step_count()}")
            status_lines.append(f"Right: {self.state_machine.right_detector.get_step_count()}")

        elif state == TUGState.TURNING:
            if wt:
                yaw_delta = abs(wy[-1] - self.state_machine.turn_start_yaw) if wy else 0
                if yaw_delta > 180:
                    yaw_delta = 360 - yaw_delta
                status_lines.append(f"Turn Angle: {yaw_delta:.1f} deg")

        elif state == TUGState.SIT_DOWN:
            if wr:
                roll_delta = abs(wr[-1] - self.state_machine.baseline_roll)
                status_lines.append(f"Roll delta: {roll_delta:.1f} deg (threshold: {SIT_STABILITY_THRESHOLD} deg)")
            if way:
                status_lines.append(f"ay: {way[-1]:.1f} m/s2 (impact: {IMPACT_THRESHOLD})")
            status_lines.append(f"Impact detected: {self.state_machine.impact_detected}")

        elif state == TUGState.WALK_BACK:
            total = self.state_machine.left_detector.get_step_count() + self.state_machine.right_detector.get_step_count()
            status_lines.append(f"Walk BACK Steps: {total} (need 6 for sit)")
            status_lines.append(f"Left: {self.state_machine.left_detector.get_step_count()}")
            status_lines.append(f"Right: {self.state_machine.right_detector.get_step_count()}")

        elif state == TUGState.COMPLETED:
            status_lines.append(f"Total TUG Time: {m.total_duration:.2f} s")

        self.status_text.set_text('\n'.join(status_lines))

        return (self.line_waist_roll, self.line_waist_pitch, self.line_waist_yaw,
                self.line_left_roll, self.line_left_pitch, self.line_left_yaw,
                self.line_right_roll, self.line_right_pitch, self.line_right_yaw,
                self.line_waist_ay)

    def run(self):
        self.anim = FuncAnimation(
            self.fig, self.update,
            init_func=self.init_animation,
            interval=50,
            blit=False,
            cache_frame_data=False
        )
        plt.show()


# =============================================================================
# UDP Receiver
# =============================================================================

class UDPReceiver(Thread):
    """UDP three-node data receiver"""

    def __init__(self, port: int, buffer: DataBuffer, state_machine: TUGStateMachine):
        super().__init__(daemon=True)
        self.port = port
        self.buffer = buffer
        self.state_machine = state_machine
        self.running = False
        self.start_time = 0

    def run(self):
        import select

        sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        sock.bind(('0.0.0.0', self.port))
        sock.setblocking(False)

        self.running = True
        self.start_time = time.time()

        print(f"[UDP] Listening on 0.0.0.0:{self.port}")
        print(f"[UDP] Nodes: Waist(1) + Left(2) + Right(3)")

        while self.running:
            try:
                readable, _, _ = select.select([sock], [], [], 0.1)

                for s in readable:
                    data, addr = s.recvfrom(128)

                    if len(data) != PKT_SIZE:
                        continue

                    pkt = parse_packet(data)
                    if pkt is None:
                        continue

                    if not pkt['crc_ok']:
                        continue

                    rel_time = time.time() - self.start_time
                    node_id = pkt['node_id']

                    if node_id == 1:
                        self.buffer.append_waist(
                            rel_time, pkt['roll'], pkt['pitch'], pkt['yaw'], pkt['ay']
                        )
                    elif node_id == 2:
                        self.buffer.append_left(
                            rel_time, pkt['roll'], pkt['pitch'], pkt['yaw']
                        )
                    elif node_id == 3:
                        self.buffer.append_right(
                            rel_time, pkt['roll'], pkt['pitch'], pkt['yaw']
                        )
                    else:
                        continue

                    event = self.state_machine.update(pkt, rel_time)
                    if event:
                        self._print_event(event, rel_time)

            except Exception as e:
                print(f"[UDP] Error: {e}")

        sock.close()

    def _print_event(self, event: str, t: float):
        """Print event with color"""
        if 'STEP' in event:
            if 'LEFT' in event:
                print(f"  {COLOR_CYAN}[LEFT]  STEP{COLOR_RESET}  t={t:.2f}s")
            else:
                print(f"  {COLOR_GREEN}[RIGHT] STEP{COLOR_RESET}  t={t:.2f}s")
        else:
            state = self.state_machine.state
            color = STATE_COLORS.get(state, COLOR_RESET)
            print(f"  {color}{COLOR_BOLD}>>> {event}{COLOR_RESET}  t={t:.2f}s")

    def stop(self):
        self.running = False


# =============================================================================
# TUG Full Analyzer
# =============================================================================

class TUGFullAnalyzer:
    """Three-node TUG analyzer"""

    def __init__(self, port: int = 8888, distance: float = 3.0, enable_plot: bool = True):
        self.port = port
        self.distance = distance
        self.enable_plot = enable_plot and HAS_MATPLOTLIB

        self.buffer = DataBuffer()
        self.state_machine = TUGStateMachine(self.buffer, distance)
        self.receiver = None
        self.plotter = None

    def print_report(self):
        """Print TUG test report"""
        m = self.state_machine.metrics

        print()
        print("=" * 60)
        print("  TUG Full Test Report")
        print("=" * 60)
        print(f"  Time: {datetime.now().strftime('%Y-%m-%d %H:%M:%S')}")
        print(f"  Sensors: Node 1 (Waist) + Node 2 (Left) + Node 3 (Right)")
        print(f"  Distance: {self.distance} m")
        print()

        print("  --- Phase 1: Stand Up ---")
        print(f"  Duration: {m.stand_up_duration:.2f} s")
        print(f"  Max Flexion: {m.max_flexion_angle:.1f} deg")
        print(f"  Peak Velocity: {m.peak_angular_velocity:.1f} deg/s")
        print()

        print("  --- Phase 2: Walk Out ---")
        print(f"  Duration: {m.walk_out_duration:.2f} s")
        print(f"  Steps: {m.walk_out_steps}")
        print(f"  Speed: {m.walk_out_speed:.2f} m/s")
        print(f"  Symmetry: {m.walk_out_symmetry:.1f}%")
        print()

        print("  --- Phase 3: Turn ---")
        print(f"  Duration: {m.turn_duration:.2f} s")
        print(f"  Angle: {m.turn_angle:.1f} deg")
        print(f"  Stability: {m.turn_stability:.1f} deg")
        print()

        print("  --- Phase 4: Walk Back ---")
        print(f"  Duration: {m.walk_back_duration:.2f} s")
        print(f"  Steps: {m.walk_back_steps}")
        print(f"  Speed: {m.walk_back_speed:.2f} m/s")
        print(f"  Symmetry: {m.walk_back_symmetry:.1f}%")
        print()

        print("  --- Phase 5: Sit Down ---")
        print(f"  Duration: {m.sit_down_duration:.2f} s")
        print(f"  Impact: {m.impact_gforce:.2f} g")
        print()

        print("  --- Summary ---")
        print(f"  {COLOR_BOLD}{COLOR_GREEN}Total TUG Time: {m.total_duration:.2f} s{COLOR_RESET}")
        print("=" * 60)

    def run(self):
        """Run the analyzer"""
        print("=" * 60)
        print("  TUG Full Test - Three-node Fusion")
        print("=" * 60)
        print(f"  UDP Port: {self.port}")
        print(f"  Distance: {self.distance} m")
        print(f"  Nodes: Waist(1) + Left(2) + Right(3)")
        print(f"  Chart: {'Enabled' if self.enable_plot else 'Disabled'}")
        print("-" * 60)
        print("  Test Procedure:")
        print("  1. Sit still for 3 seconds -> Auto start")
        print("  2. Stand up -> Walk out 3m")
        print("  3. Turn 180deg -> Walk back 3m")
        print("  4. Sit down -> Complete")
        print("-" * 60)
        print("  Waiting for data from sensors...")
        print("-" * 60)
        print("  Press Ctrl+C to exit")
        print("=" * 60)

        self.receiver = UDPReceiver(self.port, self.buffer, self.state_machine)
        self.receiver.start()

        try:
            if self.enable_plot:
                self.plotter = TUGPlotter(self.buffer, self.state_machine)
                self.plotter.run()
            else:
                while True:
                    time.sleep(0.5)
                    if self.state_machine.state == TUGState.COMPLETED:
                        self.print_report()
                        break

        except KeyboardInterrupt:
            print("\n[Main] Interrupted")
        finally:
            if self.receiver:
                self.receiver.stop()
                self.receiver.join(timeout=1.0)

            if self.state_machine.state == TUGState.COMPLETED:
                self.print_report()

            print("[Main] Exit")


# =============================================================================
# Main Entry
# =============================================================================

def main():
    parser = argparse.ArgumentParser(
        description='smartKeep TUG Full Test - Three-node Fusion',
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog='''
Examples:
    python tug_full.py
    python tug_full.py --distance 3.0
    python tug_full.py --no-plot
        '''
    )
    parser.add_argument('--port', type=int, default=8888,
                        help='UDP port (default: 8888)')
    parser.add_argument('--distance', '-d', type=float, default=3.0,
                        help='Walk distance in meters (default: 3.0)')
    parser.add_argument('--no-plot', action='store_true',
                        help='Disable real-time chart')

    args = parser.parse_args()

    analyzer = TUGFullAnalyzer(
        port=args.port,
        distance=args.distance,
        enable_plot=not args.no_plot
    )
    analyzer.run()


if __name__ == '__main__':
    main()
