#include "basic_include.h"
#include "video_app_csc_msi.h"
#include "stream_define.h"
#include "lib/heap/av_heap.h"
#include "lib/heap/av_psram_heap.h"
#include "lib/multimedia/msi.h"
#include "user_work/user_work.h"

// data申请空间函数
#define STREAM_MALLOC                   av_psram_malloc
#define STREAM_FREE                     av_psram_free
#define STREAM_ZALLOC                   av_psram_zalloc

// 结构体申请空间函数
#define STREAM_LIBC_MALLOC              av_malloc
#define STREAM_LIBC_FREE                av_free
#define STREAM_LIBC_ZALLOC              av_zalloc

#ifndef CSC_MSI_RX_NUM
#define CSC_MSI_RX_NUM                  2
#endif

#ifndef CSC_MSI_TX_NUM
#define CSC_MSI_TX_NUM                  2
#endif

enum
{
    CSC_MSI_COEF_TYPE_YUV2RGB = 0,      /* YUV -> RGB */
    CSC_MSI_COEF_TYPE_BYPASS,           /* YUV -> YUV 或 RGB -> RGB, 直通 */
    CSC_MSI_COEF_TYPE_RGB2YUV,          /* RGB -> YUV */
};

struct video_app_csc_priv
{
    struct os_work          work;
    struct csc_device*      csc_dev;
    struct msi*             msi;
    struct fbpool           tx_pool;
    uint8_t                 hardware_ready : 1,
                            wait_irq_done  : 1,
                            rev : 6;
    uint8_t                 stype;
    uint32_t                input_format;
    uint32_t                output_format;
    uint32_t                width;
    uint32_t                height;
    uint8_t                 coef_type;                  /* 由 input/output_format 推导出的 CSC 系数类型 */
    struct framebuff*       current_rx_fb;
    struct framebuff*       current_tx_fb;
};
typedef struct video_app_csc_priv* video_app_csc_priv_t;

static int32_t video_app_csc_msi_action(struct msi *msi, uint32_t cmd_id, uint32_t param1, uint32_t param2)
{
    int32_t ret = RET_OK;
    video_app_csc_priv_t csc_priv = (video_app_csc_priv_t)msi->priv;
    switch (cmd_id)
    {
        case MSI_CMD_POST_DESTROY:
        {
            if(csc_priv) {
                struct framebuff *fb = NULL;
                while (1)
                {
                    fb = fbpool_get(&csc_priv->tx_pool, 0, NULL);
                    if (!fb) {
                        break;
                    }
                    if (fb->data) {
                        STREAM_FREE(fb->data);
                        fb->data = NULL;
                    }
                    if (fb->priv) {
                        STREAM_LIBC_FREE(fb->priv);
                        fb->priv = NULL;
                    }
                }

                fbpool_destroy(&csc_priv->tx_pool);
                STREAM_LIBC_FREE(csc_priv);
                msi->priv = NULL;
            }
        }
        break;

        case MSI_CMD_PRE_DESTROY:
        {
            os_work_cancle2(&csc_priv->work, 1);

            if (csc_priv->current_rx_fb)
            {
                msi_delete_fb(csc_priv->msi, csc_priv->current_rx_fb);
                csc_priv->current_rx_fb = NULL;
            }
            if (csc_priv->current_tx_fb)
            {
                fbpool_put(&csc_priv->tx_pool, csc_priv->current_tx_fb);
                csc_priv->current_tx_fb = NULL;
            }
        }
        break;

        case MSI_CMD_TRANS_FB:
        {
            struct framebuff *fb = (struct framebuff *)param1;
            if (!fb || fb->srcID != FRAMEBUFF_SOURCE_CSC) {
                ret = RET_OK + 1;
            }
        }
        break;

        case MSI_CMD_TRANS_FB_END:
        {
            os_run_work(&csc_priv->work);
        }
        break;

        case MSI_CMD_FREE_FB:
        {
            struct framebuff *fb = (struct framebuff *)param1;
            fbpool_put(&csc_priv->tx_pool, fb);
            // 不需要内核去释放fb
            ret = RET_OK + 1;
        }
        break;

        case MSI_CMD_CSC:
        {
            uint32_t cmd_self = (uint32_t)param1;
            uint32_t arg = param2;
            switch (cmd_self)
            {
                case MSI_CSC_MSI_ENABLE:
                {
                    csc_priv->msi->enable = arg;
                }
                break;
                case MSI_CSC_MSI_SET_STYPE:
                {
                    csc_priv->stype = arg;
                }
                break;
            }
        }
    }
    return ret;
}

static void csc_irq_done(uint32 irq_flag, uint32 irq_data, uint32 param1)
{
    video_app_csc_priv_t csc_priv = (video_app_csc_priv_t)irq_data;
    csc_priv->hardware_ready = 1;
    os_run_work(&csc_priv->work);
}

/* 判断 csc_format(见 hal/csc.h) 是否属于 RGB 域格式 */
static uint8_t video_app_csc_msi_format_is_rgb(uint32_t format)
{
    switch (format)
    {
        case CSC_BGR565:
        case CSC_RGB565:
        case CSC_BGR888:
        case CSC_RGB888:
        case CSC_RGB888P:
            return 1;
        default:
            /* 其余均为 YUV 域格式 */
            return 0;
    }
}

/*
 * 根据输入/输出格式自动选择 CSC 系数类型:
 *   RGB -> YUV : 2
 *   YUV -> RGB : 0
 *   同域直通   : 1 (RGB -> RGB / YUV -> YUV)
 */
static uint8_t video_app_csc_msi_select_coef_type(uint32_t input_format, uint32_t output_format)
{
    uint8_t in_is_rgb  = video_app_csc_msi_format_is_rgb(input_format);
    uint8_t out_is_rgb = video_app_csc_msi_format_is_rgb(output_format);

    if (in_is_rgb == out_is_rgb)
    {
        return CSC_MSI_COEF_TYPE_BYPASS;
    }

    return in_is_rgb ? CSC_MSI_COEF_TYPE_RGB2YUV : CSC_MSI_COEF_TYPE_YUV2RGB;
}

/*
 * 根据输出格式与分辨率直接计算输出帧总字节数(用于预分配输出缓冲):
 *   YUV420P:          w*h*3/2 (Y全采样 + UV各1/4采样);
 *   打包422(YUYV等)/422 planar/SP/RGB565: w*h*2;
 *   RGB888域/444类(打包或planar/SP): w*h*3。
 * 未识别格式保守按最大3B/像素分配, 保证不溢出。
 */
static uint32_t video_app_csc_msi_out_frame_size(uint32_t output_format, uint32_t width, uint32_t height)
{
    uint32_t pixels = width * height;

    switch (output_format)
    {
        case CSC_YUV420P:
            return pixels * 3 / 2;                         /* w*h*3/2 */
        case CSC_YUYV422:
        case CSC_YVYU422:
        case CSC_UYVY422:
        case CSC_VYUY422:
        case CSC_YUV422P:
        case CSC_YUV422SP:
        case CSC_YVU422SP:
        case CSC_BGR565:
        case CSC_RGB565:
            return pixels * 2;                                  /* w*h*2 */
        case CSC_BGR888:
        case CSC_RGB888:
        case CSC_RGB888P:
        case CSC_YUV444:
        case CSC_YVU444:
        case CSC_UVY444:
        case CSC_VUY444:
        case CSC_YUV444P:
        case CSC_YUV444SP:
        case CSC_YVU444SP:
            return pixels * 3;                                  /* w*h*3 */
        default:
            return pixels * 3;                                  /* 未知格式按最大预分配 */
    }
}

/*
 * 按像素格式填充CSC硬件所需的3个平面DMA地址(IN0/1/2或OUT0/1/2):
 *   打包格式(RGB565/888、YUV422打包、YUV444打包): 仅首地址有效, 其余置0;
 *   CSC_YUV420P :  [Y][U=Y+w*h][V=U+w*h/4];
 *   CSC_YUV422P :  [Y][U=Y+w*h][V=U+w*h/2];
 *   CSC_YUV422SP:  [Y][UV=Y+w*h](半平面UV交错);
 *   CSC_YVU422SP:  [Y][VU=Y+w*h](V在前);
 *   CSC_YUV444P :  [Y][U][V]各w*h;
 *   CSC_YUV444SP/ CSC_YVU444SP: [Y][UV(VU)交错=Y+w*h];
 *   CSC_RGB888P :  [R][G][B]各w*h。
 */
static void video_app_csc_msi_fill_plane_addr(uint32_t format, uint32_t base, uint32_t w, uint32_t h, uint32_t addr[3])
{
    uint32_t ysize = w * h;

    addr[0] = base;
    addr[1] = 0;
    addr[2] = 0;

    switch (format)
    {
        /* 420 planar: Y + U(w*h/4) + V(w*h/4) */
        case CSC_YUV420P:
            addr[1] = base + ysize;
            addr[2] = addr[1] + ysize / 4;
            break;

        /* 422 planar: Y + U(w*h/2) + V(w*h/2) */
        case CSC_YUV422P:
            addr[1] = base + ysize;
            addr[2] = addr[1] + ysize / 2;
            break;

        /* 422 semi-planar: Y + UV(VU)交错平面(w*h字节) */
        case CSC_YUV422SP:
        case CSC_YVU422SP:
            addr[1] = base + ysize;
            break;

        /* 444 planar: Y/U/V各w*h */
        case CSC_YUV444P:
            addr[1] = base + ysize;
            addr[2] = addr[1] + ysize;
            break;

        /* 444 semi-planar: Y + UV(VU)交错平面(2*w*h字节) */
        case CSC_YUV444SP:
        case CSC_YVU444SP:
            addr[1] = base + ysize;
            break;

        /* RGB888 planar: R/G/B各w*h */
        case CSC_RGB888P:
            addr[1] = base + ysize;
            addr[2] = addr[1] + ysize;
            break;

        /* 打包格式: 仅首地址, 保持默认 */
        default:
            break;
    }
}

static int32 video_app_csc_msi_work(struct os_work *work)
{
    video_app_csc_priv_t csc_priv = (video_app_csc_priv_t)work;
    uint32_t in_addr[3];
    uint32_t out_addr[3];

    if (csc_priv->hardware_ready) 
    {
        if (csc_priv->wait_irq_done)
        {
            uint32_t fb_time = csc_priv->current_rx_fb->time ? csc_priv->current_rx_fb->time : os_jiffies();
            csc_priv->current_tx_fb->time = fb_time;
            msi_output_fb(csc_priv->msi, csc_priv->current_tx_fb);
            msi_delete_fb(csc_priv->msi, csc_priv->current_rx_fb);
            csc_priv->current_tx_fb = NULL;
            csc_priv->current_rx_fb = NULL;
            csc_priv->wait_irq_done = 0;
            _os_printf(KERN_INFO "C");
        }

        if (!csc_priv->current_rx_fb)
        {
            csc_priv->current_rx_fb = msi_get_fb(csc_priv->msi, 0);
            if (!csc_priv->current_rx_fb) {
                goto __video_app_csc_msi_work_end;
            }
        }
    
        if (csc_priv->current_rx_fb)
        {
            if (!csc_priv->current_tx_fb)
            {
                csc_priv->current_tx_fb = fbpool_get(&csc_priv->tx_pool, 0, csc_priv->msi);
                if (!csc_priv->current_tx_fb)
                {
                    os_run_work_delay(&csc_priv->work, 1);
                    os_printf("csc tx pool is full\n");
                    goto __video_app_csc_msi_work_end;
                }
            }
            uint8_t *csc_input_addr         = csc_priv->current_rx_fb->data;
            uint8_t *csc_output_addr        = csc_priv->current_tx_fb->data;

            csc_priv->hardware_ready        = 0;
            csc_priv->wait_irq_done         = 1;
            csc_priv->current_tx_fb->mtype  = F_YUV;
            csc_priv->current_tx_fb->stype  = csc_priv->stype;
            csc_priv->current_tx_fb->srcID  = FRAMEBUFF_SOURCE_CSC;

            struct yuv_arg_s * yuv_msg      = csc_priv->current_tx_fb->priv;
            yuv_msg->y_size                 = csc_priv->width*csc_priv->height;
            yuv_msg->uv_off                 = 0;
            yuv_msg->y_off                  = 0;
            yuv_msg->x                      = 0;
            yuv_msg->y                      = 0;
            yuv_msg->out_w                  = csc_priv->width;
            yuv_msg->out_h                  = csc_priv->height;

            csc_init(csc_priv->csc_dev);
            csc_set_type(csc_priv->csc_dev, csc_priv->coef_type);                                   /* 系数类型: 由输入/输出格式决定 */
            csc_set_photo_size(csc_priv->csc_dev, csc_priv->width, csc_priv->height);
            csc_set_format(csc_priv->csc_dev, csc_priv->input_format, csc_priv->output_format);     /* 输入/输出像素格式 */
            /* 按输入/输出格式自动适配3个平面地址(打包类仅首地址, planar/SP类逐平面偏移) */
            video_app_csc_msi_fill_plane_addr(csc_priv->input_format, (uint32_t)csc_input_addr,
                                              csc_priv->width, csc_priv->height, in_addr);
            video_app_csc_msi_fill_plane_addr(csc_priv->output_format, (uint32_t)csc_output_addr,
                                              csc_priv->width, csc_priv->height, out_addr);
            csc_set_input_addr(csc_priv->csc_dev, in_addr[0], in_addr[1], in_addr[2]);
            csc_set_output_addr(csc_priv->csc_dev, out_addr[0], out_addr[1], out_addr[2]);
            csc_start_run(csc_priv->csc_dev);
        }
    }

__video_app_csc_msi_work_end:
    return 0;
}

/* 目前 CSC 数据流仅用在 LVGL 由 RGB565 -> YUV420P -> VIDEO P0 的通路上 */
void video_app_csc_msi_init(const char* csc_msi_name, uint32_t input_format, uint32_t output_format, uint32_t width, uint32_t height)
{
    struct msi *msi = NULL;

video_app_csc_msi_init_start:
    msi = msi_new(csc_msi_name, CSC_MSI_RX_NUM, NULL);
    if (!msi) {
        return;
    }

    video_app_csc_priv_t csc_priv = (video_app_csc_priv_t)msi->priv;

    if (!csc_priv) 
    {
        csc_priv                    = (video_app_csc_priv_t)STREAM_LIBC_ZALLOC(sizeof(struct video_app_csc_priv));
        msi->priv                   = (void *)csc_priv;
        msi->action                 = (msi_action)video_app_csc_msi_action;
        csc_priv->csc_dev           = (struct csc_device *)dev_get(HG_CSC_DEVID);
        csc_priv->msi               = msi;
        csc_priv->input_format      = input_format;
        csc_priv->output_format     = output_format;
        csc_priv->width             = width;
        csc_priv->height            = height;
        csc_priv->coef_type         = video_app_csc_msi_select_coef_type(input_format, output_format);
        csc_priv->hardware_ready    = 1;
        csc_priv->stype             = FSTYPE_YUV_P0;
        /* 按输出格式与分辨率预分配: 直接算输出帧总字节数 */
        uint32_t out_frame_size     = video_app_csc_msi_out_frame_size(output_format, csc_priv->width, csc_priv->height);
        fbpool_init(&csc_priv->tx_pool, CSC_MSI_TX_NUM);

        for(int i = 0; i < CSC_MSI_TX_NUM; i++)
        {
            uint8_t *csc_output_addr = (uint8_t*)STREAM_MALLOC(out_frame_size);
            if (!csc_output_addr) {
                return ;
            }
            sys_dcache_invalid_range((uint32_t*)csc_output_addr, out_frame_size);

            struct yuv_arg_s * yuv_msg = (struct yuv_arg_s *)STREAM_LIBC_ZALLOC(sizeof(struct yuv_arg_s));
            if (!yuv_msg) {
                return;
            }

            FBPOOL_SET_INFO(&csc_priv->tx_pool, i, csc_output_addr, out_frame_size, yuv_msg);
        }

        csc_request_irq(csc_priv->csc_dev, CSC_DONE_IRQ, (csc_irq_hdl )&csc_irq_done, (uint32)csc_priv);
        OS_WORK_INIT(&csc_priv->work, video_app_csc_msi_work, 0);
        msi->enable                 = 1;
    }
    else 
    {
        msi->name = NULL;
        msi_destroy(msi);
        os_sleep_ms(1);
        goto video_app_csc_msi_init_start;
    }

} 