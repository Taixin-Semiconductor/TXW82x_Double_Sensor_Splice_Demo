# TXW82x Double Sensor Splice Demo

English | [简体中文](README.zh-CN.md)

This repository contains the Taixin Semiconductor TXW82x SDK and a demo that stacks two MIPI camera images vertically. It records the main stream with AAC audio (8 kHz, 16-bit) in MP4 files, streams the substream over RTSP and captures MJPEG snapshots at the main stream resolution.

- **Demo** `82xApp_Double_Sensor_Splice_Demo` (`CUSTOMER_ID 12`)
- [English changelog](changlog.md) · [简体中文更新日志](changlog.zh-CN.md)

## Stitching modes

| Camera inputs | H.264 main stream | H.264 substream | Frame rate |
| --- | --- | --- | --- |
| 2 × 720p (default) | 1280 × 1440 | 640 × 720 | 15 fps |
| 2 × 1080p (GC2053) | 1920 × 2048 | 640 × 720 | 12 fps |

Open `rtsp://<device-ip>:554/h264?1` in an RTSP player, replacing `<device-ip>` with the device IP address.

## Development environment

Use [XuanTie CDK](https://www.xrvm.cn/soft-tools/tools/CDK) on Windows. The supplied project uses shell scripts and Windows executables to build and package the firmware.

> **Host support** — XuanTie CDS is a separate toolset. A Linux build using CDS has not been verified for this release.

## Getting started

1. Install XuanTie CDK on Windows.
2. Open [`txw82xApp.cdkproj`](project/txw82xApp/txw82xApp.cdkproj) in CDK and select the `FLASH` configuration.
3. Check that [`project_config.h`](project/txw82xApp/project_config.h) selects `CUSTOMER_ID 12`. For dual 1080p, check the sensor tables and use the settings marked `双1080P` for `DUAL_SPLICE_FPS`, `VPP_BUF0_LINEBUF_NUM`, `CONFIG_PSRAM_AVHEAP_SIZE` and `CONFIG_AVHEAP_SIZE`.
4. Check the pin assignments in [`config.cfg`](project/txw82xApp/config.cfg) against your board.
5. Build the project in CDK. The `FLASH` configuration runs [`prebuild.sh`](project/txw82xApp/prebuild.sh) before compilation and [`BuildBIN.sh`](project/txw82xApp/BuildBIN.sh) afterward to package the firmware.

## Repository layout

- `project/txw82xApp/` — Demo application, CDK project, board configuration and packaging scripts
- `sdk/` — TXW82x SDK sources, headers, drivers and middleware
- `libs/` — Prebuilt TXW82x libraries
- `csky/` — C-SKY core support and runtime components
- `ohos/` — OpenHarmony LiteOS-M components
- `tools/` — Stack analysis utility and ISP tuning configuration

## Production use

Before shipping, verify the board configuration and replace any demo credentials, private keys, certificates and device-specific defaults.

## Links

- [Taixin Semiconductor](https://taixin-semi.com)
- [XuanTie CDK and CDS development tools](https://www.xrvm.cn/soft-tools/tools/CDK)
