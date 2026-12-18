/********************************************************************
 * 当前文件针对 AHD 镜头配置
 *
 * 数据通路(): 
 *   副镜头 AHD 720P 25fps YUV422 由 dual_org 硬件连续写入唯一一块 PSRAM buffer
 *   dual_org -> CSC 帧源 (单buffer + 定时器预测交付) -> msi 数据流
 *
 * 时序(实测):
 *   帧周期 P=40ms, 帧 N 写完时刻 t_isr, 帧 N+1 从 t_isr+1.5ms 开始覆写
 *   同一块buffer, 约 38.5ms 写完; CSC 硬件处理一帧约 11~12ms.
 *   CSC 从前往后读, 只要起跑时刻落在 [t_isr-11ms, t_isr+1.5ms] 窗口内,
 *   CSC 读指针就始终领先覆写写指针, 读到的都是完整帧数据(后面的数据
 *   还没被覆写, 依然是旧帧). 所以不能等帧写完的中断来了再启动 CSC,
 *   而要用定时器预测下一次帧完成时刻, 提前把帧交给 CSC.
 *
 * 实现:
 *   1) frame_ready(帧完成中断): 记录 t_isr, 每帧用实测帧间隔刷新交付周期
 *      (配置帧率只决定初值, 实际来多少帧就按多少帧交付, 不丢帧),
 *      并把 simple_timer 在预测帧完成时刻前 LEAD_US;
 *   2) timer_kick(定时器中断): 通知 work 把 buffer 打包成 framebuff
 *      送进 CSC 队列;
 *   3) CSC模块(video_app_csc_msi.c, 不改动) 1ms 轮询队列, 取到帧就
 *      启动 CSC 硬件, CSC 处理区间恰好跨越下一次帧完成中断.
 *******************************************************************/
#include "basic_include.h"
#include "tx_platform.h"
#include "lib/multimedia/msi.h"
#include "lib/heap/av_heap.h"
#include "lib/video/dual/dual_org_dev.h"
#include "hal/timer_device.h"
#include "user_work/user_work.h"

// data申请空间函数
#define STREAM_MALLOC                   av_psram_malloc
#define STREAM_FREE                     av_psram_free
#define STREAM_ZALLOC                   av_psram_zalloc

// 结构体申请空间函数
#define STREAM_LIBC_MALLOC              av_malloc
#define STREAM_LIBC_FREE                av_free
#define STREAM_LIBC_ZALLOC              av_zalloc

extern uint8_t *dual_org_get_frame_buf(uint32_t *size);

/* AHD配置帧率: 只决定帧周期初值, 运行时按实测帧间隔自适应 */
#define DUAL_ORG_FPS                25
/* CSC硬件处理一帧耗时, 单位us(实测11~12ms) */
#define CSC_PROCESS_TIME            11500
/* 交付提前量余量: 保证CSC在帧写完中断之后才处理完 */
#define DUAL_ORG_LEAD_MARGIN_US     3000
/* 帧完成中断前多久把帧交给CSC */
#define DUAL_ORG_LEAD_US            (CSC_PROCESS_TIME - DUAL_ORG_LEAD_MARGIN_US)
/* 帧周期初值 */
#define DUAL_ORG_PERIOD_US          (1000000 / DUAL_ORG_FPS)
/* 热插拔插入后丢帧数量 */
#define DUAL_HOT_PLUG_DROP_NUM      25

struct dual_org_to_msi
{
    struct os_work       work;
    struct msi          *msi;
    uint16_t             w;
    uint16_t             h;
    uint32_t             frame_size;
    uint8_t             *frame_buf;
    struct timer_device *timer;
    volatile uint8_t     deliver_pending;
    int32_t              period_us;
    uint64_t             t_isr_us;
    uint32_t             frame_cnt;
    uint32_t             drop_cnt;
    uint32_t             err_cnt;
    uint8_t              v_status;
};

/*  
 *  镜头状态检测，需要自行实现
 *  返回 1 表示在线，0 表示离线
 */
__weak uint8_t ahd_video_check(void)
{
    return 1;
}

/* 定时器中断: 到达交付时刻, 通知work把帧交给CSC */
static void dual_org_to_msi_timer_kick(uint32 irq_data, uint32 irq_flag)
{
    struct dual_org_to_msi *dual_org_priv = (struct dual_org_to_msi *)irq_data;

    dual_org_priv->deliver_pending = 1;
    os_run_work(&dual_org_priv->work);
}

/* 帧完成中断，dual_org每写满一帧调用一次 */
static void dual_org_to_msi_frame_ready(uint8_t idx, uint8_t *buf, void *arg)
{
    struct dual_org_to_msi *dual_org_priv = (struct dual_org_to_msi *)arg;
    uint64_t now = os_useconds();
    uint32_t arm_us;

    if (dual_org_priv->t_isr_us)
    {
        dual_org_priv->period_us = (int32_t)(now - dual_org_priv->t_isr_us);
    }
    dual_org_priv->t_isr_us = now;

    if (dual_org_priv->period_us > DUAL_ORG_LEAD_US)
    {
        arm_us = (uint32_t)(dual_org_priv->period_us - DUAL_ORG_LEAD_US);
        if (arm_us > 10000000)
        {
            arm_us = 10000000;   /* 防止长时间断流后超出定时器量程 */
        }
        if (timer_device_start(dual_org_priv->timer, arm_us * (system_clock_get() / 1000000),
            dual_org_to_msi_timer_kick, (uint32_t)dual_org_priv))
        {
            os_printf(KERN_ERR "dual_org_to_msi: timer start fail\r\n");
        }
    }
    else
    {
        /* 异常小的帧间隔, 本帧丢帧 */
        os_printf("period too small: %d\r\n", dual_org_priv->period_us);
        dual_org_priv->drop_cnt++;
    }
}

static int32 dual_org_to_msi_work(struct os_work *work)
{
    struct dual_org_to_msi *dual_org_priv = (struct dual_org_to_msi *)work;
    static uint8_t          drop_num = 0;

    uint32_t flag = disable_irq();
    if (!dual_org_priv->deliver_pending)
    {
        enable_irq(flag);
        goto dual_org_to_msi_work_end;
    }
    dual_org_priv->deliver_pending = 0;
    enable_irq(flag);

    uint8_t v_status = ahd_video_check();
    if (v_status != dual_org_priv->v_status)
    {
        if (v_status)
        {
            drop_num = DUAL_HOT_PLUG_DROP_NUM;
            SYSEVT_NEW_AHD_EVT(SYSEVT_AHD_DEVICE_CONNECT, 0);
        }
        else
        {
            SYSEVT_NEW_AHD_EVT(SYSEVT_AHD_DEVICE_DISCONNECT, 0);
        }
        dual_org_priv->v_status = v_status;
        goto dual_org_to_msi_work_end;
    }

    if(v_status == 0 || drop_num != 0)
    {
        if (drop_num > 0)
        {
            drop_num--;
        }
        goto dual_org_to_msi_work_end;
    }

    // static uint8_t skip_cnt = 0;
    // if (++skip_cnt < 2)
    // {
    //     goto dual_org_to_msi_work_end;
    // }
    // skip_cnt = 0;

    struct framebuff *fb = fb_alloc(dual_org_priv->frame_buf, (int32_t)dual_org_priv->frame_size, (F_YUV << 8) | FSTYPE_YUV_OTHER, dual_org_priv->msi);
    if (!fb)
    {
        dual_org_priv->err_cnt++;
        os_printf(KERN_INFO "dual_org_to_msi: ok=%u drop=%u err=%u\r\n", dual_org_priv->frame_cnt, dual_org_priv->drop_cnt, dual_org_priv->err_cnt);
        goto dual_org_to_msi_work_end;
    }

    fb->srcID = FRAMEBUFF_SOURCE_CSC;
    fb->time  = os_jiffies();

    if (msi_output_fb(dual_org_priv->msi, fb) > 0)
    {
        dual_org_priv->frame_cnt++;
        _os_printf(KERN_INFO "D");
    }
    else
    {
        dual_org_priv->err_cnt++;
        // os_printf(KERN_ERR "dual_org_to_msi: ok=%u drop=%u err=%u\r\n", dual_org_priv->frame_cnt, dual_org_priv->drop_cnt, dual_org_priv->err_cnt);
    }

dual_org_to_msi_work_end:
    return 0;
}

static int32 dual_org_to_msi_action(struct msi *msi, uint32 cmd_id, uint32 param1, uint32 param2)
{
    struct dual_org_to_msi *dual_org_priv   = (struct dual_org_to_msi *)msi->priv;
    int32_t                 ret = RET_OK;

    switch (cmd_id)
    {
        case MSI_CMD_PRE_DESTROY:
        {
            timer_device_stop(dual_org_priv->timer);
            os_work_cancle2(&dual_org_priv->work, 1);
        }
        break;

        case MSI_CMD_POST_DESTROY:
        {
            STREAM_LIBC_FREE(dual_org_priv);
            msi->priv = NULL;
        }
        break;

        default:
            break;
    }
    return ret;
}

struct msi *dual_org_to_msi_init(const char *name, uint16_t w, uint16_t h)
{
    uint8_t     isnew = 0;
    struct msi *msi   = msi_new(name, 0, &isnew);
    if (!msi)
    {
        return NULL;
    }

    if (!isnew)
    {
        os_printf(KERN_ERR "dual_org_to_msi: msi %s already exists\r\n", name);
        msi_destroy(msi);
        return NULL;
    }

    struct dual_org_to_msi *dual_org_priv = (struct dual_org_to_msi *)STREAM_LIBC_ZALLOC(sizeof(struct dual_org_to_msi));
    if (!dual_org_priv) {
        msi_destroy(msi);
        return NULL;
    }

    dual_org_priv->msi       = msi;
    dual_org_priv->w         = w;
    dual_org_priv->h         = h;
    dual_org_priv->frame_buf = dual_org_get_frame_buf(&dual_org_priv->frame_size);
    // dual_org_priv->frame_buf = ahd_test_bin_load();
    dual_org_priv->period_us = DUAL_ORG_PERIOD_US;
    dual_org_priv->v_status  = ahd_video_check();
    
    if (!dual_org_priv->frame_buf)
    {
        os_printf(KERN_ERR "dual_org_to_msi: frame buf not ready\r\n");
    }

    msi->priv   = dual_org_priv;
    msi->action = dual_org_to_msi_action;
    msi->enable = 1;

    OS_WORK_INIT(&dual_org_priv->work, dual_org_to_msi_work, 0);

    /* dual_org 每写满一帧就会回调(中断上下文), 用 dual_org_priv 作为回调的用户参数 */
    dual_org_set_frame_cb(dual_org_to_msi_frame_ready, dual_org_priv);

    /* simple_timer: 在预测的帧完成时刻前把帧交给CSC(见文件头时序说明) */
    dual_org_priv->timer = (struct timer_device *)dev_get(HG_SIMTMR3_DEVID);
    if (dual_org_priv->timer && (timer_device_open(dual_org_priv->timer, TIMER_TYPE_ONCE, 0) == RET_OK)) {
        os_printf(KERN_INFO "dual_org_to_msi: %s init, %ux%u, timer ok\r\n", name, w, h);
    } else {
        os_printf(KERN_ERR "dual_org_to_msi: %s init, get/open timer fail\r\n", name);
    }
    return msi;
}
