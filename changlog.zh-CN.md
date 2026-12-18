# TXW82x Double Sensor Splice Demo 更新日志

## v2.7.0.7-47634 — 2026-12-11

本版本新增 双路 GC2053 1080p 摄像头上下拼接方案（项目 ID 12）、WebRTC 回声消除、MP4 封装 Opus 音频、H.264 感兴趣区域（ROI）设置及 ISP 工具网络调试功能。同时修复了音频、USB、MIPI DSI、SD 卡访问和双核 ADC 操作中的 6 个严重问题。

### 版本摘要

| 类别 | 数量 | 升级建议 |
| --- | ---: | --- |
| S1 — 严重问题修复 | 6 | 建议所有用户优先升级。这些问题可能导致死机、无法复位、核心功能中断或数据异常。 |
| S2 — 稳定性修复 | 19 | 建议使用相关功能的用户升级，尤其是需要长期运行的设备。 |
| S3 — 局部问题修复 | 11 | 根据实际配置、外设及使用场景决定是否升级。 |
| S4 — 优化 | 16 | 关注性能、兼容性、默认参数和接口的变化。 |
| New — 新增功能 | 18 | 了解新增接口、方案、示例和工具功能。 |
| **合计** | **70** | |

### 升级注意事项

- **SSID 长度** — UMAC 现已返回完整的 SSID 长度。请检查接收缓冲区大小，并按实际返回的长度处理 SSID。
- **gen420** — 启用动态输出时，请按实际队列数量设置 `GEN420_MAX_MSG`。
- **传感器上电时序** — 请核对各传感器配置表中的 `PWR_PDN` 和 `PWR_RST` 时长。
- **跳频频点** — 默认开放 2412～2500 MHz 范围内的 16 个频点。建议通过 `LMAC_BGN_PCF` 按需减少频点数量。
- **自动白平衡（AWB）** — 如需改善大面积绿色场景偏紫的问题，请先标定并启用 AWB 约束，再开启绿色优化功能。该功能默认关闭。

### 库更新索引

下表列出 SDK 发布包 `libs` 目录中受影响的静态库。详细变更中未标注静态库的条目以源码、头文件、配置或示例的形式发布。

| 静态库 | 更新内容 |
| --- | --- |
| `libcore0.a` | PA 锁存状态、客户 ID、复位及低电压检测（LVD）信息 |
| `libisp.a` | AWB 绿色优化 |
| `libvideo0.a` | AWB 绿色优化、DSI 复位和终端电阻、CSI 主机错误检查、H.264 ROI |
| `libwifi.a`、`libwifi_wpa3.a` | SSID 长度获取 |
| `liblmac.a` | 真随机数发生器（TRNG）、芯片版本日志 |
| `libdsleep.a` | TRNG、PD12/PD13 引脚占用、首次上电时的唤醒原因 |
| `libaudio_drver0.a` | ADC 和 DAC 时钟、采样率切换、ADC 关闭流程 |
| `libusb0.a` | 中断保护、接收长度对齐、等时端点标志、EP0 锁释放及读写速度 |
| `libsd0.a` | SD 卡数据读取 |

### 详细变更

#### 系统

- **[S2]** 修复 PMU 软件复位后 PA 锁存状态被清除的问题。（`libcore0.a`）
- **[S2]** 修复 `sysctrl_efuse_get_customer_id` 读取客户 ID 异常的问题。（`libcore0.a`）
- **[S3]** 关闭外部 DC-DC 转换器控制功能，避免低功耗休眠占用 PD12 和 PD13。（`libdsleep.a`）
- **[S3]** 修复首次上电时 `wkreason` 为随机值的问题。（`libdsleep.a`）
- **[New]** 新增 `sys_get_reset_info` 和 `sys_get_lvd_info` 接口，分别获取复位和低电压检测信息。（`libcore0.a`、`pmu.h`）

#### 无线

- **[S2]** 修复 UMAC 对外提供的 BSS 列表中 SSID 长度被截断的问题。调用方需按完整长度处理 SSID。（`libwifi.a`、`libwifi_wpa3.a`）
- **[S2]** 修复 LMAC 真随机数发生器（TRNG）失效的问题。（`liblmac.a`、`libdsleep.a`、`sysctrl.h`）
- **[New]** LMAC 现可周期性打印芯片版本。（`liblmac.a`）
- **[New]** 新增 `WIFI_HW_CAP` 宏，支持按方案需求调整 Wi-Fi HT 能力。（`wifi.c`、`sys_config.h`）
- **[New]** 默认开放 2412～2500 MHz 范围内的 16 个跳频频点，可通过 `LMAC_BGN_PCF` 按需减少。（`wifi.c`）

#### 网络

- **[S2]** 修复 lwIP 升级后引入的多线程访问套接字异常问题。（`sys_arch.c`、`opt.h`、`sys.h`）

#### 图像

- **[S3]** 改善大面积绿色场景下画面偏紫的问题。需先标定并启用 AWB 约束，再开启默认关闭的绿色优化功能。（`libisp.a`、`libvideo0.a`）
- **[New]** ISP 工具新增网络通信、传感器寄存器读写、YUV 图像采集及 ISP 实时信息获取功能。（`sdk/lib/video/isp/isp_tunning.c`）
- **[New]** 新增手动控制红外截止滤光片、红外灯和白光灯的接口。（`isp_ircut.c`、`isp_ircut.h`）
- **[S3]** 传感器上电时序中的 `PWR_PDN` 和 `PWR_RST` 时长改由各传感器配置表控制。（`sdk/lib/bus/iic/sensor`、`mipi_csi.c`）
- **[New]** 新增 AWB 约束参数 `cct_prj_lower_thr` 和 `cct_prj_upper_thr`。（`sdk/lib/bus/iic/sensor`）
- **[New]** 新增 OV2680 和 SV9598 传感器驱动配置。（`sensor_ov2680_mipi.c`、`sensor_sv9598_mipi.c`）

#### 视频缩放与路由

- **[S2]** 修复内存不足导致 Scale2 启动失败后，必须等待超时才能释放锁的问题。（`sdk/app/scale_msi/scale2_msi.c`）
- **[S3]** 修复 Scale3 配置 `EXTRA_COUNT` 后分配过多内存的问题。（`sdk/app/scale_msi/scale3_normal_msi.c`）
- **[S3]** 修正 `mem_cache` 预分配时的时间更新逻辑。（`sdk/app/mem_cache/mem_cache.c`）
- **[S4]** Scale3 新增 `work_mode` 配置，支持由工作队列触发。新增指定单缓冲区通路，并支持在自动模式下对 PSRAM 缓冲区中的数据进行编码。（`sdk/app/scale_msi/scale3_normal_msi.c`、`scale3_normal_msi.h`）
- **[S4]** 优化显示所需空间变化时 Scale3 申请内存失败的处理逻辑。（`sdk/app/scale_msi/scale3_msi.c`）
- **[S4]** Scale2 的 YUV 工作任务改为收到数据或中断时唤醒。（`sdk/app/video_app/scale2_yuv_msi.c`）
- **[New]** 新增 Scale2 YUV 路由模块 `yuv_to_yuv_msi`，支持将一路 YUV 输入转换为多路指定分辨率的 YUV 输出，并可配置优先级。（`sdk/app/video_app/yuv_to_yuv_msi.c`、`yuv_to_yuv_msi.h`）

#### H.264 与 MJPEG 编解码

- **[S2]** 修复多路 H.264 解码时帧长度异常的问题。（`sdk/app/decode/h264_decode_msi.c`）
- **[S2]** 将标志位置位操作移至 H.264 中断处理程序，修复 Scale2 中断先到达时引起的解码时序异常。（`sdk/app/decode/h264_decode_msi.c`）
- **[S2]** 改由 VPP 注册的回调函数触发 H.264 编码，避免多镜头场景下配置与实际帧数据不匹配。（`sdk/app/video_app/video_app_h264_msi.c`、`sdk/lib/video/h264/h264_drv.c`）
- **[S2]** 修复 JPEG 编码时帧缓冲区分配失败或消息入队失败导致的内存泄漏。（`sdk/lib/video/dvp/jpeg/jpg_v3_msi.c`）
- **[S2]** 修复 JPG0 和 JPG1 共用 gen420 时因异步冲突导致帧缓冲区持续被占用的问题。gen420 现支持动态输出，`GEN420_MAX_MSG` 需按实际队列数量设置。（`sdk/app/video_app/gen420_hardware_msi.c`、`gen420_hardware_msi.h`、`gen420_jpg_msi.c`、`jpg_concat_msi.c`）
- **[S3]** 修复自动设置 H.264 分辨率后无法使用缩放功能的问题。（`sdk/app/video_app/video_app_h264_msi.c`）
- **[S3]** 修复 H.264 出现 `pixel fast` 时错误帧号未更新的问题。（`sdk/lib/video/h264/h264_drv.c`）
- **[S4]** 新增修改 JPEG 解码输出分辨率的接口。（`jpg_decode_msg_msi.c`）
- **[S4]** 统一 H.264 出现 `pixel fast` 后的码流恢复逻辑，不再区分动态和静态码率。（`sdk/lib/video/h264/h264_drv.c`）
- **[S4]** JPEG 解码工作任务改为收到数据或中断时唤醒。（`sdk/app/decode/jpg_decode_msi.c`、`jpg_decode_msg_msi.c`）
- **[New]** 新增 H.264 纯 I 帧码率调节功能，并支持在纯 I 帧模式下出现 `pixel fast` 时调整量化参数（QP）。（`sdk/lib/video/h264/h264_drv.c`、`sdk/include/lib/video/h264/h264_drv.h`）

#### MP4 与 AVI 录制

- **[S2]** 修复 MP4 录制期间热插拔存储卡导致索引超出实际写入数据范围的问题，并修复未预分配空间时文件尾部多余数据未被裁剪的问题。（`sdk/app/mp4/mp4_encode.c`、`mp4_encode.h`、`sdk/app/record/mux_file.c`、`mux_file.h`）
- **[S3]** 修复 MP4 事件预录异常的问题。（`sdk/lib/video/miniMP4/mp4_encode_msi2.c`）
- **[S4]** 写卡缓存改用硬件拷贝，并减少写卡时的文件定位次数。（`sdk/app/record/mux_file.c`）
- **[S4]** 优化 MP4 和 AVI 写卡录制代码。（`sdk/lib/video/miniMP4/mp4_encode_msi2.c`、`sdk/app/avi_encode/avi_encode_msi2.c`）
- **[New]** 新增 MP4 封装 Opus 音频的支持。（`sdk/app/mp4/mp4_encode.c`、`mp4_encode.h`、`sdk/lib/video/miniMP4/mp4_encode_msi2.c`）

#### 拍照与缩略图

- **[S3]** 为缩略图文件名添加后缀，防止多路缩略图因重名而互相覆盖。（`sdk/app/recorder/file_process.c`）
- **[New]** 新增统一缩略图通路 `record_thumb`，支持从 JPEG 或 YUV 输入生成指定分辨率的缩略图。原有缩略图通路已改用该模块。（`sdk/app/video_app/record_thumb.c`、`record_thumb.h`、`avi_thumb_msi.c`、`jpg_thumb_msi.c`、`jpg_to_jpg_msi.c`）

#### 拼接、图传与色彩空间转换

- **[S2]** 修复双目拼接时释放 VPP 资源导致内存重复释放的问题。（`sdk/lib/video/vpp/vpp_dev.c`）
- **[S4]** 优化 MJPEG 图传，支持通过尾部信息区分不同数据源。（`sdk/app/spook/rtsp_mjpeg_live.c`）
- **[S4]** 减少图传任务的栈空间占用，避免任务栈空间不足。（`sdk/app/spook/rtp-h264.c`、`rtp.c`、`rtp.h`、`rtsp_common.c`）
- **[S4]** CSC 通路可自动识别色彩空间转换类型，工作任务仅在收到帧后唤醒。（`sdk/app/video_app/video_app_csc_msi.c`）

#### 音频

- **[S1]** 修复未开启 `ASYNC_PERIS_CLKCON` 时音频 ADC 和 DAC 无法工作的问题。（`libaudio_drver0.a`）
- **[S2]** 修复音频 DAC 切换采样率后音量异常的问题。（`libaudio_drver0.a`）
- **[S2]** 修复关闭音频 ADC 时影响音频 DAC 工作的问题。（`libaudio_drver0.a`）
- **[S4]** 修正音频编码模块的通道值检测报错问题。（`audio_code_ctrl.c`）
- **[New]** 新增 WebRTC AECM 回声消除功能，可通过 `WEBRTC_AECM_ENABLE` 宏启用。（`sdk/lib/audio/aecm`、`audio_adc.h`）

#### 显示

- **[S2]** 修复 LCD 在部分自动触发（`auto kick`）场景下显示异常的问题。（`sdk/driver/lcdc/hglcdc_v3.c`）

#### 存储

- **[S4]** 新增 exFAT 分配位图缓存，减少频繁写入 SD 卡的操作，提高写卡效率。（`sdk/lib/fs/fatfs/fatfs_test.c`、`sdk/lib/fs/fatfs/ff.c`、`sdk/lib/fs/fatfs/ff.h`）

#### 双目上下拼接

- **[S4]** MIPI 配置支持双路 1080p 拼接，可通过 `DUAL_SPLICE_FPS` 设置拼接帧率。（`sdk/lib/video/mipi_csi/mipi_csi.c`、`sdk/include/lib/video/mipi_csi/mipi_csi.h`）
- **[New]** 项目 ID 12 新增双路 GC2053 1080p 上下拼接模式。H.264 主码流为 1920 × 2048，辅码流为 640 × 720，均为 12 fps。主码流以 MP4 格式录制到 SD 卡。工程默认仍为双路 720p、15 fps。（`project_config.h`、`app_double_sensor_splice.c`）
- **[New]** GC2083 新增双目从机模式配置，支持 1920 × 1024，默认分辨率为 1920 × 1080。（`sdk/lib/bus/iic/sensor/sensor_gc2083_mipi.c`、`sensor_gc2083_mipi_csi1.c`）

#### 驱动

- **[S1]** 为 USB 2.0 多端点收发时的部分寄存器配置增加关中断保护，防止出现异常数据包。（`libusb0.a`）
- **[S2]** USB 1.1 接收长度自动向上对齐至 4 字节，避免长度未对齐时尾部数据无法写入 SRAM。（`libusb0.a`）
- **[S2]** 修复 USB 1.1 设备等时端点类型标志被误清除的问题。（`libusb0.a`）
- **[S2]** 修复 USB 2.0 EP0 收发超时后未释放锁，导致后续传输无法获取锁的问题。（`libusb0.a`）
- **[S4]** 减少 USB 1.1 和 USB 2.0 读写过程中进入控制中断的次数，小幅提升读写速度。（`libusb0.a`）
- **[S1]** MIPI DSI 异常复位时同步复位 D-PHY，避免 D-PHY 无法重新运行。（`libvideo0.a`）
- **[New]** 新增 DSI 内部高速 50 Ω 终端电阻调节配置。（`libvideo0.a`）
- **[New]** 新增 MIPI CSI 主机错误标志检查。（`libvideo0.a`）
- **[S1]** 修复 SD 卡读取过程中偶发的数据错误。（`libsd0.a`、`sdk/lib/sdhost/sdhost.c`、`sdk/lib/sdhost/sdhost.h`）
- **[S1]** 修复 SD 卡上电期间 400 kHz 时钟输出异常的问题。（`sdk/lib/sdhost/sdhost.c`）
- **[New]** 新增 H.264 感兴趣区域（ROI）窗口设置。（`libvideo0.a`、`sdk/hal/h264.c`、`h264.h`）
- **[S1]** 增加 CPU 自旋锁互斥保护，避免双核异步访问 ADC 时误清状态位。（`hgadc_v1.c`）
- **[S4]** 优化 `memcpy` 拷贝逻辑，仅使用 DMA 处理缓存对齐的部分。（`sdk/hal/dma.c`、`sdk/include/hal/dma.h`、`sdk/driver/dma/hg_m2m_dma.c`、`sdk/include/dev/dma/hg_m2m_dma.h`、`sdk/include/dev/dma/hg_m2m_dma_core1.h`）
- **[S3]** 修复 VPP 水印 X 坐标寄存器配置错误的问题。（`sdk/driver/vpp/hgvpp_v3.c`）
