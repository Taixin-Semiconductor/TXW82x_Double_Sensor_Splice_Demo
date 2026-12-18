#ifndef _ISP_TUNING_H_
#define _ISP_TUNING_H_

#ifdef __cplusplus
extern "C" {
#endif

#include "osal/string.h"
#include "osal/semaphore.h"
#include "osal/mutex.h"
#include "rtthread.h"

/* Enable the TCP tuning transport independently of the USB CDC transport. */
#ifndef ISP_TUNNING_USE_CDC
#define ISP_TUNNING_USE_CDC 1
#endif

#ifndef ISP_TUNNING_USE_NET
#define ISP_TUNNING_USE_NET 1
#endif

static inline void *isp_tunning_data_malloc(int size)
{
#ifdef PSRAM_HEAP
    return os_malloc_psram(size);
#else
    return os_malloc(size);
#endif
}

static inline void isp_tunning_data_free(void *p)
{
#ifdef PSRAM_HEAP
    os_free_psram(p);
#else
    os_free(p);
#endif
}

typedef enum {
    ISP_TRANSPORT_CDC = 0,
    ISP_TRANSPORT_NET = 1,
} isp_transport_t;

enum tunning_img_type {
    TUNNING_IMG_JPEG,
    TUNNING_IMG_H264,
};

enum {
    TUNNING_ERR_CODE_RIGHT = 0,
    TUNNING_ERR_CODE_GET_PARAM_ERR,
    TUNNING_ERR_CODE_CFG_PARAM_ERR,
    TUNNING_ERR_CODE_MALLOC_ERR,
};


#define TUNNING_PACKAGE_INFO_SIZE       (2 + 2 + 4 + 2 + 2 + 4)     // tunning_head + tunning_code + data_size + data_crc + package_crc + line_break
#define TUNNING_PACKET_SIZE             (2*1024)                    // package_data + package_crc(uint16) + package_line_break(uint16)

#define TUNNING_IMG_MSI    "tunning_video_msi"
#define TUNNING_YUV_MSI    "tunning_yuv_msi"    /* YUV 数据消费者 msi */

typedef struct {
    uint16 color_temp;      /* 色温 */
    int16  delta_cb;        /* Cb 偏差 */
    int16  delta_cr;        /* Cr 偏差 */
    uint16 gain_b;          /* 当前 B 通道 AWB 增益(awb_curr_gain[3]) */
    uint16 gain_r;          /* 当前 R 通道 AWB 增益(awb_curr_gain[0]) */
    uint32 target_cb;       /* 目标 cb */
    uint32 target_cr;       /* 目标 cr */
    uint32 white_f;         /* 前段白点计数 */
    uint32 white_b;         /* 后段白点计数 */
    uint16 front_mean_y;    /* 前段 Y 均值 */
    uint16 front_mean_cb;   /* 前段 Cb 均值 */
    uint16 front_mean_cr;   /* 前段 Cr 均值 */
    uint16 back_mean_y;     /* 后段 Y 均值 */
    uint16 back_mean_cb;    /* 后段 Cb 均值 */
    uint16 back_mean_cr;    /* 后段 Cr 均值 */
    uint16 reserve;
} ISP_STATUS_AWB_INFO;

typedef struct {
    float  bv;              /* 当前 bv */
    float  exposure_value;  /* 当前总曝光量 */
    uint32 exposure_line;   /* 曝光行数 */
    uint16 analog_gain;     /* 模拟增益 */
    uint16 luma_target;     /* 目标亮度 */
    uint16 luma_avg;        /* 当前亮度均值 */
    uint8  stb_lock;        /* 稳定标记 */
    uint8  stb_cnt;         /* 稳定计数 */
} ISP_STATUS_AE_INFO;

typedef struct {
    uint32              sensor_no;  /* sensor 序号 */
    float               fps;        /* 帧率 */
    ISP_STATUS_AWB_INFO awb;        /* AWB 信息 */
    ISP_STATUS_AE_INFO  ae;         /* AE 信息 */
} ISP_STATUS_INFO;

typedef struct {
    uint8_t     rw_mode;
    uint8_t     reg_length;
    uint16_t    reg_adrr;
    uint8_t     reg_data;
} TUNING_SENSOR_IIC;


struct isp_tunnning_dev {
    /* USB and TCP share one serialized ISP command worker. */
    os_mutex_t              cmd_mutex;
    struct os_semaphore     usb_write_sema;
    struct os_semaphore     usb_cmd_sema;
    struct os_semaphore     cmd_idle;
    struct os_semaphore     net_cmd_done;
    scatter_data            write_data;
    struct isp_device       *p_isp;
    struct dual_device      *p_dual;
    struct vpp_device       *p_vpp;
    struct msi              *video_msi;     /* 取图的源 msi       : auto-jpg          */
    struct msi              *v_msi;         /* 取图的消费者 msi   : tunning_video_msi */
    struct msi              *yuv_msi_src;   /* 取YUV的源 msi      : preview_scale3    */
    struct msi              *yuv_msi;       /* 取YUV的消费者 msi  : tunning_yuv_msi   */
    rt_device_t             device;
    rt_ssize_t              (*write_handle)(rt_device_t dev, rt_off_t pos, const void *buffer, rt_size_t size);
    isp_transport_t         transport;
    uint32                  *p_data;
    uint16                  cmd_head;
    uint16                  cmd_num;
    uint16                  cmd_channel;
    uint16                  cmd_size;
    uint16                  tunning_head;
    uint16                  tunning_succ;
    uint16                  tunning_err;
    uint32                  backup_addr;
    uint16                  response[6];
    uint16                  message_head[8];
};

extern struct isp_tunnning_dev *isp_tunning;

void isp_tunning_init(uint32 img_w, uint32 img_h);
int isp_tunning_net_dispatch(const uint8 *request, uint32 request_len,
                             rt_device_t device,
                             rt_ssize_t (*write_handle)(rt_device_t dev,
                                                        rt_off_t pos,
                                                        const void *buffer,
                                                        rt_size_t size));
#ifdef __cplusplus
}
#endif

#endif
