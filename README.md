# lvgl_demo_v9

`lvgl_demo_v9` is an ESP-IDF CMake project for `esp32p4`. The repository currently serves as a display demo plus application skeleton, not a finished product implementation.

## Overview

The current startup flow initializes the display and touch path, runs `lv_demo_benchmark()`, and then creates application task skeletons together with IPC placeholders for later business logic integration.

## Current Status

- Display-related initialization is in place.
- The default UI path runs the LVGL benchmark demo.
- The application layer is still a scaffold intended for follow-up development.

`main/app_tasks.c` currently creates six FreeRTOS task skeletons:

- `Task_UDP_Recv`
- `Task_Aggregator`
- `Task_Algo_Engine`
- `Task_LVGL_Handler`
- `Task_MQTT_Pub`
- `Task_Sys_Monitor`

It also reserves the following IPC placeholders:

- UDP to Aggregator ring buffer
- Aggregator to Algo queue
- Algo to UI shadow mutex
- Algo to MQTT queue

## Repository Layout

Key items at the repository root:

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

Recommended entry points:

- `main/main.c`: startup, display initialization, `lv_demo_benchmark()`, and task creation
- `main/app_tasks.c`: task skeletons and IPC placeholders
- `components/bsp_extra/`: project-owned BSP extensions

## Dependencies And Target Environment

- Target chip: `esp32p4`
- Build system: ESP-IDF CMake project
- Key dependencies:
  - `lvgl/lvgl` `9.4.0`
  - `espressif/esp_lvgl_adapter` `0.3.2`
  - `espressif/esp32_p4_function_ev_board_noglib`
  - `chmorgan/esp-audio-player` `1.0.7`
  - `chmorgan/esp-file-iterator` `0.5.3`
- Partition table:
  - `nvs`
  - `phy_init`
  - `factory` `8M`
  - `storage` `7M`

## Build And Flash

Run from the repository root:

```sh
idf.py menuconfig
idf.py -p <PORT> flash monitor
```

## What Runs Today

Current default behavior:

1. Initialize display and touch related adapters.
2. Start `lv_demo_benchmark()`.
3. Create application task skeletons and IPC placeholders.

At this stage, the visible result is the LVGL benchmark demo, while the rest of the application layer remains a development scaffold.

## Next Development Entry Points

- Replace placeholder task loops in `main/app_tasks.c` with real logic.
- Define real payload types and data flow for the reserved ring buffer, queues, and mutex.
- Extend or switch the UI flow from `main/main.c`.
- Add board-specific support as needed under `components/bsp_extra/`.
