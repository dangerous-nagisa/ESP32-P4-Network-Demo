[根目录](../../CLAUDE.md) > [components](../) > **bsp_extra**

# bsp_extra 模块

## 模块职责

板级支持扩展组件，提供音频 codec 初始化、I2S 读写、音频播放器封装和文件迭代器接口。头文件提供 inline stub（返回 `ESP_ERR_NOT_SUPPORTED`），源文件提供基于 `esp_codec_dev` 和 `audio_player` 的真实实现。

## 入口与启动

非自启动组件，需由应用层主动调用：
- `bsp_extra_codec_init()` -> 初始化 speaker + microphone codec
- `bsp_extra_player_init()` -> 初始化 audio_player

## 对外接口

| 函数 | 说明 |
|------|------|
| `bsp_extra_codec_init()` | 初始化音频编解码器 |
| `bsp_extra_player_init/del()` | 播放器生命周期 |
| `bsp_extra_player_play_index/file()` | 播放指定文件 |
| `bsp_extra_codec_volume_set/get()` | 音量控制 |
| `bsp_extra_codec_mute_set()` | 静音控制 |
| `bsp_extra_i2s_read/write()` | I2S 音频数据读写 |
| `bsp_extra_codec_set_fs()` | 设置采样率/位宽/声道 |

## 关键依赖与配置

- `esp_codec_dev` (通过 BSP)
- `audio_player` (chmorgan/esp-audio-player)
- `file_iterator` (chmorgan/esp-file-iterator)
- 默认: 16kHz / 16bit / 2ch / 音量60

## 数据模型

- `file_iterator_instance_t`: 文件迭代器实例（头文件中为 stub struct）

## 测试与质量

无自有测试。

## 相关文件清单

| 文件 | 说明 |
|------|------|
| `include/bsp_board_extra.h` | 公共头文件（含 inline stub） |
| `src/bsp_board_extra.c` | 真实实现 |
| `CMakeLists.txt` | 组件注册（SRCS 为空，纯头文件组件） |
| `idf_component.yml` | 组件元信息 |

## 注意事项

`CMakeLists.txt` 中 `SRCS ""` 表示此组件仅作头文件库注册。`bsp_board_extra.c` 中的实现函数需要在链接时由实际使用的 BSP 板级配置来决定是否编译。

## 变更记录

| 时间 | 操作 |
|------|------|
| 2026-04-03 19:52:20 | 初始化创建 |
