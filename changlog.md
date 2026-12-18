# TXW82x Double Sensor Splice Demo changelog

## v2.7.0.7-47634 — 2026-12-11

This release adds vertical stitching for two 1080p GC2053 cameras (project ID 12), WebRTC echo cancellation, Opus audio in MP4, H.264 regions of interest and network debugging for the ISP. It also fixes six critical issues in audio, USB, MIPI DSI, SD card access and dual-core ADC operation.

### Release summary

| Category | Changes | Upgrade guidance |
| --- | ---: | --- |
| S1 — Critical fixes | 6 | Prioritize this upgrade for all deployments. Failures can cause hangs, failed resets, service interruptions or data corruption. |
| S2 — Stability fixes | 19 | Upgrade if you use the affected features, especially in long-running systems. |
| S3 — Targeted fixes | 11 | Check whether your configuration or peripherals are affected. |
| S4 — Improvements | 16 | Review performance, compatibility, defaults and interface changes. |
| New — Features | 18 | Review new interfaces, configurations, demos and tools. |
| **Total** | **70** | |

### Upgrade checklist

- **SSID handling** — Check buffer sizes and use the full SSID length returned by UMAC.
- **gen420** — Set `GEN420_MAX_MSG` to the actual queue count for dynamic outputs.
- **Sensor power-up** — Check the `PWR_PDN` and `PWR_RST` timings in each sensor configuration table.
- **Frequency hopping** — The default set contains 16 frequencies from 2412 to 2500 MHz. Use `LMAC_BGN_PCF` to select only the frequencies needed.
- **Automatic white balance (AWB)** — To correct a purple cast in large green areas, calibrate and enable AWB constraints, then enable green correction. It is off by default.

### Updated libraries

The following archives are in the SDK's `libs` directory. Entries without an archive in the detailed list ship as source, headers, configuration or demo files.

| Library | Changes |
| --- | --- |
| `libcore0.a` | PA latch, customer ID, reset and LVD information |
| `libisp.a` | AWB green correction |
| `libvideo0.a` | AWB green correction, DSI reset and termination, CSI host errors, H.264 ROI |
| `libwifi.a`, `libwifi_wpa3.a` | SSID length reporting |
| `liblmac.a` | TRNG and chip version logging |
| `libdsleep.a` | TRNG, PD12/PD13 and first wake reason |
| `libaudio_drver0.a` | ADC and DAC clocking, sample rate changes and ADC shutdown |
| `libusb0.a` | Interrupt protection, receive alignment, isochronous flags, EP0 locks and transfer speed |
| `libsd0.a` | SD read accuracy |

### Detailed changes

#### System

- **[S2]** Preserve the PA latch state across a PMU software reset. (`libcore0.a`)
- **[S2]** Correct the customer ID returned by `sysctrl_efuse_get_customer_id`. (`libcore0.a`)
- **[S3]** Disable external DC-DC converter control during low-power sleep to free PD12 and PD13. (`libdsleep.a`)
- **[S3]** Prevent `wkreason` from returning a random value on first power-up. (`libdsleep.a`)
- **[New]** Add `sys_get_reset_info` and `sys_get_lvd_info` to report reset and low-voltage detection (LVD) information. (`libcore0.a`, `pmu.h`)

#### Wireless

- **[S2]** Fix truncation of SSID lengths returned by the UMAC BSS list. Callers must handle the full reported length. (`libwifi.a`, `libwifi_wpa3.a`)
- **[S2]** Restore the LMAC true random number generator (TRNG). (`liblmac.a`, `libdsleep.a`, `sysctrl.h`)
- **[New]** Log the chip version periodically from LMAC. (`liblmac.a`)
- **[New]** Add `WIFI_HW_CAP` so applications can customize Wi-Fi HT capabilities. (`wifi.c`, `sys_config.h`)
- **[New]** Provide 16 default hopping frequencies from 2412 to 2500 MHz. Use `LMAC_BGN_PCF` to reduce the set as needed. (`wifi.c`)

#### Networking

- **[S2]** Fix a regression introduced by the lwIP upgrade that affected concurrent socket access from multiple threads. (`sys_arch.c`, `opt.h`, `sys.h`)

#### Imaging

- **[S3]** Reduce the purple cast in scenes dominated by green. This requires calibrated and enabled AWB constraints and the green correction option, which defaults to off. (`libisp.a`, `libvideo0.a`)
- **[New]** Add network access to the ISP tool, sensor register reads and writes, YUV capture and live ISP diagnostics. (`sdk/lib/video/isp/isp_tunning.c`)
- **[New]** Add manual controls for the IR-cut filter, infrared lamp and white lamp. (`isp_ircut.c`, `isp_ircut.h`)
- **[S3]** Read the `PWR_PDN` and `PWR_RST` power-up delays from each sensor's configuration table. (`sdk/lib/bus/iic/sensor`, `mipi_csi.c`)
- **[New]** Add AWB constraint parameters `cct_prj_lower_thr` and `cct_prj_upper_thr`. (`sdk/lib/bus/iic/sensor`)
- **[New]** Add driver configurations for the OV2680 and SV9598 sensors. (`sensor_ov2680_mipi.c`, `sensor_sv9598_mipi.c`)

#### Video scaling and routing

- **[S2]** Release the scaler lock without waiting for a timeout when insufficient memory prevents Scale2 from starting. (`sdk/app/scale_msi/scale2_msi.c`)
- **[S3]** Prevent Scale3 from allocating excess memory when `EXTRA_COUNT` is set. (`sdk/app/scale_msi/scale3_normal_msi.c`)
- **[S3]** Correct the timestamp update during memory cache preallocation. (`sdk/app/mem_cache/mem_cache.c`)
- **[S4]** Add a Scale3 `work_mode` for workqueue triggering, a dedicated single-buffer path and PSRAM buffer encoding in automatic mode. (`sdk/app/scale_msi/scale3_normal_msi.c`, `scale3_normal_msi.h`)
- **[S4]** Improve how Scale3 handles allocation failures when display memory requirements change. (`sdk/app/scale_msi/scale3_msi.c`)
- **[S4]** Wake the Scale2 YUV worker on incoming data or interrupts. (`sdk/app/video_app/scale2_yuv_msi.c`)
- **[New]** Add `yuv_to_yuv_msi` to route one YUV input to multiple Scale2 outputs with configurable resolutions and priorities. (`sdk/app/video_app/yuv_to_yuv_msi.c`, `yuv_to_yuv_msi.h`)

#### H.264 and MJPEG

- **[S2]** Correct invalid frame lengths during multichannel H.264 decoding. (`sdk/app/decode/h264_decode_msi.c`)
- **[S2]** Set the decode flag in the H.264 interrupt handler to handle cases where the Scale2 interrupt arrives first. (`sdk/app/decode/h264_decode_msi.c`)
- **[S2]** Trigger H.264 encoding through a registered VPP callback to keep multicamera settings in sync with frame data. (`sdk/app/video_app/video_app_h264_msi.c`, `sdk/lib/video/h264/h264_drv.c`)
- **[S2]** Prevent JPEG encoder memory leaks when frame buffer allocation or message queue submission fails. (`sdk/lib/video/dvp/jpeg/jpg_v3_msi.c`)
- **[S2]** Resolve an asynchronous conflict that kept frame buffers busy when JPG0 and JPG1 shared gen420. Outputs are now dynamic. Set `GEN420_MAX_MSG` to the actual queue count. (`sdk/app/video_app/gen420_hardware_msi.c`, `gen420_hardware_msi.h`, `gen420_jpg_msi.c`, `jpg_concat_msi.c`)
- **[S3]** Restore scaling when H.264 resolution is set to automatic. (`sdk/app/video_app/video_app_h264_msi.c`)
- **[S3]** Update the error frame number on H.264 `pixel fast` events. (`sdk/lib/video/h264/h264_drv.c`)
- **[S4]** Add an interface to change the JPEG decoder output resolution. (`jpg_decode_msg_msi.c`)
- **[S4]** Use the same H.264 stream recovery procedure for fixed and variable bitrates after a `pixel fast` event. (`sdk/lib/video/h264/h264_drv.c`)
- **[S4]** Wake the JPEG decode worker on incoming data or interrupts. (`sdk/app/decode/jpg_decode_msi.c`, `jpg_decode_msg_msi.c`)
- **[New]** Add bitrate adjustment for I-frame-only H.264 streams and adjust the quantization parameter (QP) on `pixel fast` events. (`sdk/lib/video/h264/h264_drv.c`, `sdk/include/lib/video/h264/h264_drv.h`)

#### MP4 and AVI recording

- **[S2]** Keep MP4 indexes within the data actually written during card hot swaps and trim trailing data when preallocation is disabled. (`sdk/app/mp4/mp4_encode.c`, `mp4_encode.h`, `sdk/app/record/mux_file.c`, `mux_file.h`)
- **[S3]** Fix MP4 pre-recording for event-triggered recordings. (`sdk/lib/video/miniMP4/mp4_encode_msi2.c`)
- **[S4]** Use hardware copies for the card write buffer and reduce seeks during recording. (`sdk/app/record/mux_file.c`)
- **[S4]** Streamline the MP4 and AVI card recording code. (`sdk/lib/video/miniMP4/mp4_encode_msi2.c`, `sdk/app/avi_encode/avi_encode_msi2.c`)
- **[New]** Support muxing Opus audio into MP4 files. (`sdk/app/mp4/mp4_encode.c`, `mp4_encode.h`, `sdk/lib/video/miniMP4/mp4_encode_msi2.c`)

#### Snapshots and thumbnails

- **[S3]** Append a suffix to thumbnail filenames so different channels cannot overwrite each other's files. (`sdk/app/recorder/file_process.c`)
- **[New]** Route existing thumbnail generation through `record_thumb`, which accepts JPEG or YUV input and produces thumbnails at a specified resolution. (`sdk/app/video_app/record_thumb.c`, `record_thumb.h`, `avi_thumb_msi.c`, `jpg_thumb_msi.c`, `jpg_to_jpg_msi.c`)

#### Stitching, streaming and color conversion

- **[S2]** Prevent a double free when releasing VPP resources after dual-camera stitching. (`sdk/lib/video/vpp/vpp_dev.c`)
- **[S4]** Distinguish MJPEG data sources using the stream trailer. (`sdk/app/spook/rtsp_mjpeg_live.c`)
- **[S4]** Reduce streaming task stack usage to prevent stack exhaustion. (`sdk/app/spook/rtp-h264.c`, `rtp.c`, `rtp.h`, `rtsp_common.c`)
- **[S4]** Detect the color space conversion type automatically and wake the CSC worker only when a frame arrives. (`sdk/app/video_app/video_app_csc_msi.c`)

#### Audio

- **[S1]** Restore audio ADC and DAC operation when `ASYNC_PERIS_CLKCON` was initially disabled. (`libaudio_drver0.a`)
- **[S2]** Correct DAC volume after sample rate changes. (`libaudio_drver0.a`)
- **[S2]** Prevent closing the audio ADC from disrupting the DAC. (`libaudio_drver0.a`)
- **[S4]** Correct the audio encoder's channel validation error. (`audio_code_ctrl.c`)
- **[New]** Add WebRTC AECM echo cancellation controlled by `WEBRTC_AECM_ENABLE`. (`sdk/lib/audio/aecm`, `audio_adc.h`)

#### Display

- **[S2]** Fix LCD display errors in automatic trigger mode (`auto kick`). (`sdk/driver/lcdc/hglcdc_v3.c`)

#### Storage

- **[S4]** Cache the exFAT allocation bitmap to reduce SD card writes and improve write throughput. (`sdk/lib/fs/fatfs/fatfs_test.c`, `sdk/lib/fs/fatfs/ff.c`, `sdk/lib/fs/fatfs/ff.h`)

#### Dual-camera stitching

- **[S4]** Update the MIPI configuration for dual 1080p stitching and make the frame rate configurable with `DUAL_SPLICE_FPS`. (`sdk/lib/video/mipi_csi/mipi_csi.c`, `sdk/include/lib/video/mipi_csi/mipi_csi.h`)
- **[New]** Add vertical stitching for two 1080p GC2053 cameras to project ID 12. Both H.264 streams run at 12 fps, with a 1920 × 2048 main stream for MP4 recording and a 640 × 720 substream. The project still defaults to dual 720p at 15 fps. (`project_config.h`, `app_double_sensor_splice.c`)
- **[New]** Add a 1920 × 1024 slave-mode configuration for the GC2083 in dual-camera systems. The default remains 1920 × 1080. (`sdk/lib/bus/iic/sensor/sensor_gc2083_mipi.c`, `sensor_gc2083_mipi_csi1.c`)

#### Drivers

- **[S1]** Protect USB 2.0 register updates from interrupts during multi-endpoint transfers to prevent malformed packets. (`libusb0.a`)
- **[S2]** Round USB 1.1 receive lengths up to a multiple of four bytes so trailing data reaches SRAM. (`libusb0.a`)
- **[S2]** Prevent accidental clearing of the USB 1.1 device isochronous endpoint type flag. (`libusb0.a`)
- **[S2]** Release the USB 2.0 EP0 lock after transmit or receive timeouts so the next transfer can acquire it. (`libusb0.a`)
- **[S4]** Reduce control interrupts during USB 1.1 and 2.0 transfers for a small improvement in read and write speeds. (`libusb0.a`)
- **[S1]** Reset the D-PHY together with MIPI DSI so it restarts after an unexpected DSI reset. (`libvideo0.a`)
- **[New]** Allow adjustment of the internal 50-ohm high-speed DSI termination. (`libvideo0.a`)
- **[New]** Check the MIPI CSI host error flags. (`libvideo0.a`)
- **[S1]** Fix intermittent incorrect data reads from SD cards. (`libsd0.a`, `sdk/lib/sdhost/sdhost.c`, `sdk/lib/sdhost/sdhost.h`)
- **[S1]** Correct the 400 kHz clock output during SD card power-up. (`sdk/lib/sdhost/sdhost.c`)
- **[New]** Add H.264 region-of-interest (ROI) window configuration. (`libvideo0.a`, `sdk/hal/h264.c`, `h264.h`)
- **[S1]** Use a CPU spinlock to prevent asynchronous ADC access from two cores from clearing status bits incorrectly. (`hgadc_v1.c`)
- **[S4]** Use DMA only for cache-aligned portions of `memcpy` operations. (`sdk/hal/dma.c`, `sdk/include/hal/dma.h`, `sdk/driver/dma/hg_m2m_dma.c`, `sdk/include/dev/dma/hg_m2m_dma.h`, `sdk/include/dev/dma/hg_m2m_dma_core1.h`)
- **[S3]** Correct the VPP watermark X-coordinate register setting. (`sdk/driver/vpp/hgvpp_v3.c`)
