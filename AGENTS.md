# Repository Guidelines

## Project Structure
This repository is organized around two top-level directories: `common_components/` and `lvgl_demo_v9/`. The primary application lives in `lvgl_demo_v9/`, which is an ESP-IDF CMake project targeting `esp32p4`. For most contribution work, focus on first-party code under `lvgl_demo_v9/main/` and `common_components/bsp_extra/`.

Avoid treating generated or vendored content as normal edit targets. In particular, `lvgl_demo_v9/build/` contains build artifacts, and `lvgl_demo_v9/managed_components/` contains third-party managed dependencies. Changes in those locations should not be part of routine contributions unless a maintainer explicitly asks for them.

## Build and Device Validation
Run project commands from `lvgl_demo_v9/`. The documented configuration command is:

```sh
idf.py menuconfig
```

The documented flash and monitor flow is:

```sh
idf.py -p <PORT> flash monitor
```

No first-party automated test directory, unit-test entry point, or CI test script has been confirmed in this repository. Validate changes primarily through successful build/configuration, device flashing, and serial monitor observation. When reporting verification, state exactly what was built, flashed, and observed.

## Contribution Scope
Keep changes narrowly scoped to the feature, fix, or hardware behavior you are addressing. Prefer small, reviewable updates in `lvgl_demo_v9/main/` and `common_components/bsp_extra/`, and avoid incidental edits in unrelated areas.

## Commits and Pull Requests
Complete git history is not available from the current workspace, so no repository-specific commit convention is confirmed. Use a cautious default: write single-line, imperative commit messages focused on one change. For pull requests, include the purpose, affected scope, validation steps, risk or impact, and any related issue. The README points contributors to issues as the feedback channel.
