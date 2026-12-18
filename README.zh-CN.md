# TXW82x 双目上下拼接示例

[English](README.md) | 简体中文

本仓库包含泰芯半导体 TXW82x SDK 和双目拼接示例。两路 MIPI 摄像头的画面上下拼接后，主码流与 AAC 音频（8 kHz，16 位）录制为 MP4，辅码流用于 RTSP 图传。示例还支持按主码流分辨率拍照（MJPEG）。

- **示例** `82xApp_Double_Sensor_Splice_Demo`（`CUSTOMER_ID 12`）
- [简体中文更新日志](changlog.zh-CN.md) · [English changelog](changlog.md)

## 拼接模式

| 摄像头输入 | H.264 主码流 | H.264 辅码流 | 帧率 |
| --- | --- | --- | --- |
| 2 × 720p (默认) | 1280 × 1440 | 640 × 720 | 15 fps |
| 2 × 1080p (GC2053) | 1920 × 2048 | 640 × 720 | 12 fps |

在 RTSP 播放器中打开 `rtsp://<device-ip>:554/h264?1`，将 `<device-ip>` 替换为设备的实际 IP 地址。

## 开发环境

请在 Windows 上使用[玄铁 CDK](https://www.xrvm.cn/soft-tools/tools/CDK)。本工程使用 Shell 脚本和 Windows 可执行程序构建并打包固件。

> **主机支持** — 玄铁 CDS 是独立的开发工具集。本版本尚未验证基于 CDS 的 Linux 构建流程。

## 快速开始

1. 在 Windows 上安装玄铁 CDK。
2. 在 CDK 中打开 [`txw82xApp.cdkproj`](project/txw82xApp/txw82xApp.cdkproj)，选择 `FLASH` 构建配置。
3. 检查 [`project_config.h`](project/txw82xApp/project_config.h) 中的 `CUSTOMER_ID`（默认值为 `12`）。切换至双路 1080p 时，请核对传感器配置表，并按“双1080P”注释调整 `DUAL_SPLICE_FPS`、`VPP_BUF0_LINEBUF_NUM`、`CONFIG_PSRAM_AVHEAP_SIZE` 和 `CONFIG_AVHEAP_SIZE`。
4. 根据实际硬件核对 [`config.cfg`](project/txw82xApp/config.cfg) 中的引脚分配。
5. 在 CDK 中构建工程。`FLASH` 配置会在编译前运行 [`prebuild.sh`](project/txw82xApp/prebuild.sh)，编译后运行 [`BuildBIN.sh`](project/txw82xApp/BuildBIN.sh) 打包固件。

## 仓库结构

- `project/txw82xApp/` — 双摄示例应用、CDK 工程、开发板配置及打包脚本
- `sdk/` — TXW82x SDK 源码、头文件、驱动和中间件
- `libs/` — TXW82x 预编译库
- `csky/` — C-SKY 内核支持及运行时组件
- `ohos/` — OpenHarmony LiteOS-M 组件
- `tools/` — 栈分析工具和 ISP 调试配置

## 量产使用

产品量产前，请核对硬件配置，并替换示例中的默认凭据、私钥、证书及设备专用的默认设置。

## 相关链接

- [泰芯半导体官网](https://taixin-semi.com)
- [玄铁 CDK 与 CDS 开发工具](https://www.xrvm.cn/soft-tools/tools/CDK)
