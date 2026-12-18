#include "basic_include.h"
#include "dev.h"
#include "devid.h"
#include "hal/scale.h"
#include "lib/heap/av_heap.h"
#include "lib/heap/av_psram_heap.h"
#include "lib/multimedia/msi.h"
#include "lib/scale/scale_common.h"
#include "lib/scale/scale_dev.h"
#include "stream_define.h"
#include "user_work/user_work.h"
#include "dev/scale/hgscale.h"
#include "mem_cache/mem_cache.h"
#include "yuv_to_yuv_msi.h"

/*
 * 本路由模块实现 YUV TO YUV 的功能，接收 YUV 数据，输出需要的 YUV 数据，通过 scale2 实现缩放。
 * 支持不同分辨率输出，相同配置合并，多路分时复用，原分辨率直出等功能，每个 msi 的输入源只有一个。
 * 接收 YUV 帧：请求的输出尺寸和裁剪区域与输入一致时直接克隆转发，其余请求统一交给 scale2 处理。
 * 缩放几何参数相同的请求共用一个 scale2 事务。
 * 各分组按 priority 数值由小到大依次派发。
 * 模块默认最多支持 3 条路由和 3 个分组，可自行配置。
 * 调用者未指定队列深度时使用 8 帧的输入队列，释放的 PSRAM 输出缓冲保留 1 秒。
 * filter 字段为 0 表示不过滤，输出 stype 为 0 表示沿用输入 stype。
 * 使用方法：先调用 yuv_to_yuv_msi_init 初始化 msi，再调用 yuv_to_yuv_msi_register 注册路由，返回 handle，使用 handle 调用 yuv_to_yuv_msi_set_enable 启用/禁用路由。
 */
#define YUV_TO_YUV_MAX_ROUTES       3
#define YUV_TO_YUV_MAX_GROUPS       YUV_TO_YUV_MAX_ROUTES
#define YUV_TO_YUV_QUEUE_DEPTH      8
#define YUV_TO_YUV_MEM_INFO_NUM     (YUV_TO_YUV_MAX_GROUPS + 4)
#define YUV_TO_YUV_TTL              1000
#define YUV_TO_YUV_SCALE_TIMEOUT_MS 1000
#define YUV_TO_YUV_OUT_SIZE(w, h)   ((uint32_t)(w) * (uint32_t)(h) * 3 / 2)
#define YUV_TO_YUV_SCALE_BUSY       1
#define YUV_TO_YUV_CLONE_PRIV       0x08
#define YUV_TO_YUV_SIGNATURE        0x59555632

#define STREAM_MALLOC               av_psram_malloc
#define STREAM_ZALLOC               av_psram_zalloc
#define STREAM_FREE                 av_psram_free

#define STREAM_LIBC_MALLOC          av_malloc
#define STREAM_LIBC_ZALLOC          av_zalloc
#define STREAM_LIBC_FREE            av_free

struct yuv_to_yuv_route {
    uint8_t                     used;
    uint8_t                     enable;
    uint16_t                    handle;
    struct yuv_to_yuv_route_cfg cfg;
    struct msi                 *output_msi;
};

struct yuv_to_yuv_job {
    struct yuv_to_yuv_route_cfg cfg;
    struct msi                 *output_msi;
    uint16_t                    output_w;
    uint16_t                    output_h;
    uint8_t                     output_stype;
};

struct yuv_to_yuv_group {
    uint16_t output_w;
    uint16_t output_h;
    uint16_t crop_x;
    uint16_t crop_y;
    uint16_t crop_w;
    uint16_t crop_h;
    uint16_t output_x;
    uint16_t output_y;
    uint8_t  output_stype;
    uint8_t  loc_mode;
    uint8_t  priority;
    uint8_t  direct;
    uint8_t  route_count;
    uint8_t  route_index[YUV_TO_YUV_MAX_ROUTES];
};

struct yuv_to_yuv_s {
    struct os_work       work;
    uint32_t             signature;
    struct os_mutex      route_lock;
    struct msi          *msi;
    struct scale_device *scale_dev;
    struct mem_info    **mem_info;
    uint32_t             mem_info_size;

    struct yuv_to_yuv_route routes[YUV_TO_YUV_MAX_ROUTES];
    const char             *input_name;
    struct msi             *input_msi;
    struct framebuff       *in_fb;
    struct framebuff       *out_fb;
    struct yuv_arg_s       *in_arg;
    struct yuv_to_yuv_job   jobs[YUV_TO_YUV_MAX_ROUTES];
    struct yuv_to_yuv_group groups[YUV_TO_YUV_MAX_GROUPS];
    uint8_t                 job_count;
    uint8_t                 group_count;
    uint8_t                 group_pos;
    volatile uint8_t        busy;
    volatile uint8_t        done;
    volatile uint8_t        error;
    uint8_t                 scale_lock;
    uint8_t                 irq_frame;
    uint8_t                 irq_overflow;
    uint32_t                start_time;
    uint8_t                 stop;
    uint8_t                 del;
};

static void yuv_to_yuv_unlock(struct yuv_to_yuv_s *s)
{
    if (s && s->scale_lock)
    {
        scale_mutex_unlock(2, SCALE_LOCK_YUV_SCALE2);
        s->scale_lock = 0;
    }
}

static void yuv_to_yuv_release_scale_irq(struct yuv_to_yuv_s *s)
{
    if (!s || !s->scale_dev)
    {
        return;
    }
    if (s->irq_frame)
    {
        scale_release_irq(s->scale_dev, FRAME_END);
        s->irq_frame = 0;
    }
    if (s->irq_overflow)
    {
        scale_release_irq(s->scale_dev, INBUF_OV);
        s->irq_overflow = 0;
    }
}

static uint8_t yuv_to_yuv_match(const struct yuv_to_yuv_route_cfg *cfg, struct framebuff *fb, struct yuv_arg_s *arg)
{
    if (cfg->filter_input_name && (!fb->msi || !fb->msi->name ||
         os_strcmp(cfg->filter_input_name, fb->msi->name) != 0))
    {
        return 0;
    }
    if (cfg->filter_stype && cfg->filter_stype != fb->stype)
    {
        return 0;
    }
    if (cfg->filter_src_id && cfg->filter_src_id != fb->srcID)
    {
        return 0;
    }
    if (cfg->filter_w && cfg->filter_w != arg->out_w)
    {
        return 0;
    }
    if (cfg->filter_h && cfg->filter_h != arg->out_h)
    {
        return 0;
    }
    if (cfg->filter_magic && cfg->filter_magic != arg->magic)
    {
        return 0;
    }
    return 1;
}

static uint8_t yuv_to_yuv_group_equal(struct yuv_to_yuv_group *group, struct yuv_to_yuv_job *job)
{
    if (group->direct || group->output_w != job->output_w ||
        group->output_h != job->output_h ||
        group->crop_x != job->cfg.crop_x ||
        group->crop_y != job->cfg.crop_y ||
        group->crop_w != job->cfg.crop_w ||
        group->crop_h != job->cfg.crop_h)
    {
        return 0;
    }
    return group->loc_mode == job->cfg.loc_mode &&
           group->output_stype == job->output_stype &&
           group->output_x == job->cfg.output_x && group->output_y == job->cfg.output_y;
}

static void yuv_to_yuv_sort_jobs(struct yuv_to_yuv_s *s)
{
    for (uint8_t i = 1; i < s->job_count; i++)
    {
        struct yuv_to_yuv_job tmp = s->jobs[i];
        uint8_t j = i;
        while (j && tmp.cfg.priority < s->jobs[j - 1].cfg.priority)
        {
            s->jobs[j] = s->jobs[j - 1];
            j--;
        }
        s->jobs[j] = tmp;
    }
}

static struct framebuff *yuv_to_yuv_alloc_output(struct yuv_to_yuv_s *s, uint16_t w, uint16_t h, uint8_t stype)
{
    struct framebuff *fb   = NULL;
    uint8_t          *data = NULL;
    uint32_t          size = YUV_TO_YUV_OUT_SIZE(w, h);

    data = mem_cache_alloc(s->mem_info, s->mem_info_size, size, STREAM_MALLOC);
    if (!data)
    {
        return NULL;
    }
    fb = fb_alloc(data, size, F_YUV << 8 | stype, s->msi);
    if (!fb)
    {
        mem_cache_free(data);
        return NULL;
    }
    fb->priv = STREAM_LIBC_ZALLOC(sizeof(struct yuv_arg_s));
    if (!fb->priv)
    {
        msi_delete_fb(NULL, fb);
        return NULL;
    }
    return fb;
}

static void yuv_to_yuv_send_one(struct yuv_to_yuv_s *s, struct framebuff *source, struct yuv_to_yuv_job *job)
{
    struct framebuff *clone = NULL;
    struct yuv_arg_s *arg   = NULL;
    uint8_t           stype = 0;

    if (!source || !job || !job->output_msi || !job->output_msi->enable)
    {
        return;
    }
    stype = job->cfg.output_stype ? job->cfg.output_stype : source->stype;
    clone = fb_clone(source, F_YUV << 8 | stype, s->msi);
    if (!clone)
    {
        return;
    }
    if (job->cfg.output_x || job->cfg.output_y)
    {
        arg = STREAM_LIBC_ZALLOC(sizeof(struct yuv_arg_s));
        if (!arg)
        {
            fb_put(clone);
            return;
        }
        os_memcpy(arg, source->priv, sizeof(struct yuv_arg_s));
        arg->x = job->cfg.output_x;
        arg->y = job->cfg.output_y;
        clone->priv = arg;
        clone->rev |= YUV_TO_YUV_CLONE_PRIV;
    }
    msi_recv_fb(job->output_msi, clone);
    fb_put(clone);
}

static void yuv_to_yuv_send_group(struct yuv_to_yuv_s *s, struct framebuff *source, struct yuv_to_yuv_group *group)
{
    for (uint8_t i = 0; i < group->route_count; i++)
    {
        struct yuv_to_yuv_job *job = &s->jobs[group->route_index[i]];
        yuv_to_yuv_send_one(s, source, job);
    }
}

static void yuv_to_yuv_release_jobs(struct yuv_to_yuv_s *s)
{
    for (uint8_t i = 0; i < s->job_count; i++)
    {
        if (s->jobs[i].output_msi)
        {
            msi_put(s->jobs[i].output_msi);
            s->jobs[i].output_msi = NULL;
        }
    }
    s->job_count   = 0;
    s->group_count = 0;
    s->group_pos   = 0;
}

static void yuv_to_yuv_reset_frame(struct yuv_to_yuv_s *s)
{
    if (s->out_fb)
    {
        msi_delete_fb(NULL, s->out_fb);
        s->out_fb = NULL;
    }
    if (s->in_fb)
    {
        msi_delete_fb(NULL, s->in_fb);
        s->in_fb = NULL;
    }
    yuv_to_yuv_release_jobs(s);
    s->in_arg = NULL;
    s->busy   = 0;
    s->done   = 0;
    s->error  = 0;
    yuv_to_yuv_unlock(s);
}

static int32 yuv_to_yuv_scale_done(uint32 irq_flag, uint32 irq_data, uint32 param1)
{
    struct yuv_to_yuv_s *s = (struct yuv_to_yuv_s *)irq_data;

    (void)irq_flag;
    (void)param1;
    if (s && s->busy && !s->done)
    {
        s->done  = 1;
        s->error = 0;
        os_run_work(&s->work);
    }
    return 0;
}

static int32 yuv_to_yuv_scale_overflow(uint32 irq_flag, uint32 irq_data, uint32 param1)
{
    struct yuv_to_yuv_s *s = (struct yuv_to_yuv_s *)irq_data;

    (void)irq_flag;
    (void)param1;
    if (s && s->busy)
    {
        s->done  = 1;
        s->error = 1;
        os_printf("yuv_to_yuv: scale2 input overflow\r\n");
        os_run_work(&s->work);
    }
    return 0;
}

static int32_t yuv_to_yuv_start_scale(struct yuv_to_yuv_s *s, struct yuv_to_yuv_group *group)
{
    struct scale_cfg  cfg     = {0};
    struct yuv_arg_s *out_arg = NULL;
    uint16_t          crop_w  = 0;
    uint16_t          crop_h  = 0;
    uint8_t           stype   = 0;

    if (!s || !s->scale_dev || !s->in_fb || !s->in_arg || !group || !s->in_fb->data || !s->in_fb->priv || !s->in_arg->out_w || !s->in_arg->out_h)
    {
        return RET_ERR;
    }
    if (scale_mutex_lock(2, SCALE_LOCK_YUV_SCALE2, NULL))
    {
        _os_printf(KERN_INFO "B");
        return YUV_TO_YUV_SCALE_BUSY;
    }
    s->scale_lock = 1;

    stype = group->output_stype ? group->output_stype : s->in_fb->stype;
    s->out_fb = yuv_to_yuv_alloc_output(s, group->output_w, group->output_h, stype);
    if (!s->out_fb)
    {
        yuv_to_yuv_unlock(s);
        return RET_ERR;
    }

    crop_w          = group->crop_w ? group->crop_w : s->in_arg->out_w;
    crop_h          = group->crop_h ? group->crop_h : s->in_arg->out_h;
    cfg.scale_dev   = s->scale_dev;
    cfg.yinbuf      = s->in_arg->y_off ? s->in_arg->y_off : (uint32_t)s->in_fb->data;
    cfg.uinbuf      = s->in_arg->u_off ? s->in_arg->u_off : (uint32_t)s->in_fb->data + s->in_arg->y_size + s->in_arg->uv_off;
    cfg.vinbuf      = s->in_arg->v_off ? s->in_arg->v_off : (uint32_t)s->in_fb->data + s->in_arg->y_size + s->in_arg->y_size / 4 + s->in_arg->uv_off;
    cfg.yuvoutbuf   = (uint32_t)s->out_fb->data;
    cfg.in_w        = s->in_arg->out_w;
    cfg.in_h        = s->in_arg->out_h;
    cfg.out_w       = group->output_w;
    cfg.out_h       = group->output_h;
    cfg.start_x     = group->crop_x;
    cfg.start_y     = group->crop_y;
    cfg.tailor_w    = crop_w;
    cfg.tailor_h    = crop_h;
    cfg.stream_type = FRAME_YUV420P;
    cfg.loc_mode    = group->loc_mode ? group->loc_mode : SCALE_ALIGN_CENTER;

    s->out_fb->mtype   = F_YUV;
    s->out_fb->time    = s->in_fb->time;
    s->out_fb->srcID   = s->in_fb->srcID;
    s->out_fb->datatag = s->in_fb->datatag;
    s->out_fb->len     = YUV_TO_YUV_OUT_SIZE(group->output_w, group->output_h);

    out_arg = (struct yuv_arg_s *)s->out_fb->priv;
    os_memcpy(out_arg, s->in_arg, sizeof(struct yuv_arg_s));
    out_arg->type   = YUV_ARG_NORMAL;
    out_arg->y_size = (uint32_t)group->output_w * group->output_h;
    out_arg->y_off  = (uint32_t)s->out_fb->data;
    out_arg->u_off  = out_arg->y_off + out_arg->y_size;
    out_arg->v_off  = out_arg->u_off + out_arg->y_size / 4;
    out_arg->uv_off = 0;
    out_arg->out_w  = group->output_w;
    out_arg->out_h  = group->output_h;
    out_arg->x      = group->output_x || group->output_y ? group->output_x : s->in_arg->x;
    out_arg->y      = group->output_x || group->output_y ? group->output_y : s->in_arg->y;
    out_arg->del    = &s->del;

    scale2_config_for_msi(&cfg);

    if (scale_request_irq(s->scale_dev, FRAME_END, (scale_irq_hdl)&yuv_to_yuv_scale_done, (uint32)s) != RET_OK)
    {
        scale_close(s->scale_dev);
        msi_delete_fb(NULL, s->out_fb);
        s->out_fb = NULL;
        yuv_to_yuv_unlock(s);
        return RET_ERR;
    }
    s->irq_frame = 1;
    if (scale_request_irq(s->scale_dev, INBUF_OV, (scale_irq_hdl)&yuv_to_yuv_scale_overflow, (uint32)s) != RET_OK)
    {
        scale_close(s->scale_dev);
        yuv_to_yuv_release_scale_irq(s);
        msi_delete_fb(NULL, s->out_fb);
        s->out_fb = NULL;
        yuv_to_yuv_unlock(s);
        return RET_ERR;
    }
    s->busy  = 1;
    s->done  = 0;
    s->error = 0;
    if (scale_set_new_frame(s->scale_dev, 1) != RET_OK)
    {
        s->busy = 0;
        scale_close(s->scale_dev);
        yuv_to_yuv_release_scale_irq(s);
        msi_delete_fb(NULL, s->out_fb);
        s->out_fb = NULL;
        yuv_to_yuv_unlock(s);
        return RET_ERR;
    }
    s->start_time = os_jiffies();
    return RET_OK;
}

static void yuv_to_yuv_prepare_frame(struct yuv_to_yuv_s *s)
{
    uint8_t  group_index;
    uint16_t in_w = s->in_arg->out_w;
    uint16_t in_h = s->in_arg->out_h;

    os_mutex_lock(&s->route_lock, osWaitForever);
    for (uint8_t i = 0; i < YUV_TO_YUV_MAX_ROUTES; i++)
    {
        struct yuv_to_yuv_route *route = &s->routes[i];

        if (!route->used || !route->enable || !route->output_msi || !route->output_msi->enable || !yuv_to_yuv_match(&route->cfg, s->in_fb, s->in_arg))
        {
            continue;
        }
        if (s->job_count >= YUV_TO_YUV_MAX_ROUTES)
        {
            break;
        }
        s->jobs[s->job_count].cfg        = route->cfg;
        s->jobs[s->job_count].output_msi = route->output_msi;
        s->jobs[s->job_count].output_w     = route->cfg.output_w ? route->cfg.output_w : in_w;
        s->jobs[s->job_count].output_h     = route->cfg.output_h ? route->cfg.output_h : in_h;
        s->jobs[s->job_count].output_stype = route->cfg.output_stype ? route->cfg.output_stype : s->in_fb->stype;
        msi_get(route->output_msi);
        s->job_count++;
    }
    os_mutex_unlock(&s->route_lock);

    if (!s->job_count)
    {
        return;
    }

    yuv_to_yuv_sort_jobs(s);
    for (uint8_t i = 0; i < s->job_count; i++)
    {
        struct yuv_to_yuv_job *job = &s->jobs[i];
        uint8_t                need_scale;

        if (job->cfg.loc_mode != SCALE_MANUAL)
        {
            job->cfg.crop_x = 0;
            job->cfg.crop_y = 0;
        }
        if (!job->cfg.crop_x && !job->cfg.crop_y && job->cfg.crop_w == in_w && job->cfg.crop_h == in_h)
        {
            job->cfg.crop_w = 0;
            job->cfg.crop_h = 0;
        }
        need_scale = job->output_w != in_w || job->output_h != in_h || job->cfg.crop_x || job->cfg.crop_y ||
                     (job->cfg.crop_w && job->cfg.crop_w != in_w) || (job->cfg.crop_h && job->cfg.crop_h != in_h);
        if (!need_scale)
        {
            group_index = 0xff;
            for (uint8_t j = 0; j < s->group_count; j++)
            {
                if (s->groups[j].direct && s->groups[j].output_w == job->output_w &&
                    s->groups[j].output_h == job->output_h && s->groups[j].output_stype == job->output_stype &&
                    s->groups[j].output_x == job->cfg.output_x && s->groups[j].output_y == job->cfg.output_y)
                {
                    group_index = j;
                    break;
                }
            }
            if (group_index == 0xff)
            {
                if (s->group_count >= YUV_TO_YUV_MAX_GROUPS)
                {
                    continue;
                }
                group_index = s->group_count++;
                memset(&s->groups[group_index], 0, sizeof(s->groups[group_index]));
                s->groups[group_index].output_w     = job->output_w;
                s->groups[group_index].output_h     = job->output_h;
                s->groups[group_index].output_stype = job->output_stype;
                s->groups[group_index].output_x     = job->cfg.output_x;
                s->groups[group_index].output_y     = job->cfg.output_y;
                s->groups[group_index].priority     = job->cfg.priority;
                s->groups[group_index].direct   = 1;
            }
            if (s->groups[group_index].route_count < YUV_TO_YUV_MAX_ROUTES)
            {
                s->groups[group_index].route_index[s->groups[group_index].route_count++] = i;
            }
            continue;
        }

        group_index = 0xff;
        for (uint8_t j = 0; j < s->group_count; j++)
        {
            if (yuv_to_yuv_group_equal(&s->groups[j], job))
            {
                group_index = j;
                break;
            }
        }
        if (group_index == 0xff)
        {
            if (s->group_count >= YUV_TO_YUV_MAX_GROUPS)
            {
                continue;
            }
            group_index = s->group_count++;
            memset(&s->groups[group_index], 0, sizeof(s->groups[group_index]));
            s->groups[group_index].output_w     = job->output_w;
            s->groups[group_index].output_h     = job->output_h;
            s->groups[group_index].crop_x       = job->cfg.crop_x;
            s->groups[group_index].crop_y       = job->cfg.crop_y;
            s->groups[group_index].crop_w       = job->cfg.crop_w;
            s->groups[group_index].crop_h       = job->cfg.crop_h;
            s->groups[group_index].output_x     = job->cfg.output_x;
            s->groups[group_index].output_y     = job->cfg.output_y;
            s->groups[group_index].output_stype = job->output_stype;
            s->groups[group_index].loc_mode    = job->cfg.loc_mode;
            s->groups[group_index].priority    = job->cfg.priority;
        }
        if (s->groups[group_index].route_count < YUV_TO_YUV_MAX_ROUTES)
        {
            s->groups[group_index].route_index[s->groups[group_index].route_count++] = i;
        }
    }

    for (uint8_t i = 0; i < s->group_count; i++)
    {
        for (uint8_t j = i + 1; j < s->group_count; j++)
        {
            if (s->groups[j].priority < s->groups[i].priority)
            {
                struct yuv_to_yuv_group tmp = s->groups[i];

                s->groups[i] = s->groups[j];
                s->groups[j] = tmp;
            }
        }
    }
    s->group_pos = 0;
}

static int32 yuv_to_yuv_work(struct os_work *work)
{
    struct yuv_to_yuv_s *s = (struct yuv_to_yuv_s *)work;
    struct framebuff    *fb;
    uint16_t             delay_time = YUV_TO_YUV_TTL + 1;

    if (s->stop)
    {
        return 0;
    }

    if (s->busy)
    {
        if (!s->done)
        {
            if (os_jiffies() - s->start_time <= YUV_TO_YUV_SCALE_TIMEOUT_MS)
            {
                goto work_end;
            }
            os_printf("yuv_to_yuv: scale2 timeout\r\n");
            s->done  = 1;
            s->error = 1;
            s->busy  = 0;
            scale_close(s->scale_dev);
            yuv_to_yuv_release_scale_irq(s);
            yuv_to_yuv_unlock(s);
        }
        s->busy = 0;
        if (s->error)
        {
            scale_close(s->scale_dev);
        }
        yuv_to_yuv_release_scale_irq(s);
        yuv_to_yuv_unlock(s);
        if (s->out_fb)
        {
            if (!s->error)
            {
                if (s->group_pos < s->group_count)
                {
                    yuv_to_yuv_send_group(s, s->out_fb, &s->groups[s->group_pos]);
                }
            }
            msi_delete_fb(NULL, s->out_fb);
            s->out_fb = NULL;
        }
        s->group_pos++;
    }

    if (!s->in_fb)
    {
        fb = msi_get_fb(s->msi, 0);
        if (!fb)
        {
            goto work_end;
        }
        s->in_fb = fb;
        if (fb->mtype != F_YUV || !fb->data || !fb->priv)
        {
            yuv_to_yuv_reset_frame(s);
            goto work_end;
        }
        s->in_arg = (struct yuv_arg_s *)fb->priv;
        yuv_to_yuv_prepare_frame(s);
        if (!s->job_count)
        {
            yuv_to_yuv_reset_frame(s);
            goto work_end;
        }
    }

    while (s->group_pos < s->group_count)
    {
        int32 ret;

        if (s->groups[s->group_pos].direct)
        {
            yuv_to_yuv_send_group(s, s->in_fb, &s->groups[s->group_pos]);
            s->group_pos++;
            continue;
        }
        ret = yuv_to_yuv_start_scale(s, &s->groups[s->group_pos]);
        if (ret == YUV_TO_YUV_SCALE_BUSY)
        {
            delay_time = 1;
            goto work_end;
        }
        if (ret != RET_OK)
        {
            s->group_pos++;
            continue;
        }
        delay_time = YUV_TO_YUV_SCALE_TIMEOUT_MS + 1;
        goto work_end;
    }

    yuv_to_yuv_reset_frame(s);

work_end:
    mem_cache_gc(s->mem_info, s->mem_info_size, YUV_TO_YUV_TTL, STREAM_FREE);
    if (!s->stop)
    {
        os_run_work_delay(work, delay_time);
    }
    return 0;
}

static int32_t yuv_to_yuv_action(struct msi *msi, uint32_t cmd_id, uint32_t param1, uint32_t param2)
{
    struct yuv_to_yuv_s *s = (struct yuv_to_yuv_s *)msi->priv;

    switch (cmd_id)
    {
        case MSI_CMD_TRANS_FB:
        {
            struct framebuff *fb = (struct framebuff *)param1;

            return (!s->stop && fb && fb->mtype == F_YUV) ? RET_OK : RET_ERR;
        }
        case MSI_CMD_TRANS_FB_END:
        {
            os_run_work(&s->work);
            break;
        }
        case MSI_CMD_FREE_FB:
        {
            struct framebuff *fb = (struct framebuff *)param1;
            if (fb)
            {
                if (!fb->clone)
                {
                    if (fb->priv)
                    {
                        STREAM_LIBC_FREE(fb->priv);
                        fb->priv = NULL;
                    }
                    if (fb->data)
                    {
                        mem_cache_free(fb->data);
                        fb->data = NULL;
                    }
                }
                else if ((fb->rev & YUV_TO_YUV_CLONE_PRIV) && fb->priv)
                {
                    STREAM_LIBC_FREE(fb->priv);
                    fb->priv = NULL;
                }
            }
        }
        break;
        case MSI_CMD_PRE_DESTROY:
        {
            s->stop      = 1;
            s->signature = 0;
            s->busy      = 0;
            os_work_cancle2(&s->work, 1);
            if (s->scale_lock || s->irq_frame || s->irq_overflow)
            {
                scale_close(s->scale_dev);
                yuv_to_yuv_release_scale_irq(s);
                yuv_to_yuv_unlock(s);
            }
            if (s->out_fb)
            {
                msi_delete_fb(NULL, s->out_fb);
                s->out_fb = NULL;
            }
            if (s->in_fb)
            {
                msi_delete_fb(NULL, s->in_fb);
                s->in_fb = NULL;
            }
            yuv_to_yuv_release_jobs(s);
            if (s->input_msi)
            {
                msi_del_output(s->input_msi, NULL, msi->name);
            }
            os_mutex_del(&s->route_lock);
            break;
        }

        case MSI_CMD_POST_DESTROY:
        {
            for (uint8_t i = 0; i < YUV_TO_YUV_MAX_ROUTES; i++)
            {
                if (s->routes[i].used)
                {
                    msi_put(s->routes[i].output_msi);
                    s->routes[i].output_msi = NULL;
                }
            }
            if (s->input_msi)
            {
                msi_put(s->input_msi);
                s->input_msi = NULL;
            }
            mem_cache_destroy(s->mem_info, s->mem_info_size, STREAM_FREE);
            STREAM_LIBC_FREE(s);
            break;
        }
    }
    return RET_OK;
}

struct msi *yuv_to_yuv_msi_init(const char *name, const char *input_name, uint16_t queue_depth)
{
    uint8_t              isnew = 0;
    struct msi          *msi;
    struct yuv_to_yuv_s *s;

    if (!name || (input_name && os_strcmp(name, input_name) == 0))
    {
        return NULL;
    }
    if (!queue_depth)
    {
        queue_depth = YUV_TO_YUV_QUEUE_DEPTH;
    }
    msi = msi_new(name, queue_depth, &isnew);
    if (!msi)
    {
        return NULL;
    }
    s = (struct yuv_to_yuv_s *)msi->priv;
    if (!isnew)
    {
        if (!s || s->signature != YUV_TO_YUV_SIGNATURE)
        {
            msi_destroy(msi);
            return NULL;
        }
        if (input_name && s->input_name && os_strcmp(input_name, s->input_name) != 0)
        {
            msi_destroy(msi);
            return NULL;
        }
        if (input_name && !s->input_name)
        {
            if (msi_add_output(NULL, input_name, name) != RET_OK)
            {
                msi_destroy(msi);
                return NULL;
            }
            s->input_msi = msi_find(input_name, 0);
            if (!s->input_msi)
            {
                msi_destroy(msi);
                return NULL;
            }
            s->input_name = input_name;
        }
        return msi;
    }

    s = STREAM_LIBC_ZALLOC(sizeof(struct yuv_to_yuv_s) + sizeof(struct mem_info *) * YUV_TO_YUV_MEM_INFO_NUM);
    if (!s)
    {
        msi_destroy(msi);
        return NULL;
    }
    s->signature     = YUV_TO_YUV_SIGNATURE;
    s->msi           = msi;
    s->scale_dev     = (struct scale_device *)dev_get(HG_SCALE2_DEVID);
    s->mem_info      = (struct mem_info **)(s + 1);
    s->mem_info_size = YUV_TO_YUV_MEM_INFO_NUM;
    msi->priv        = s;
    msi->action      = yuv_to_yuv_action;
    msi->enable      = 1;
    os_mutex_init(&s->route_lock);
    OS_WORK_INIT(&s->work, yuv_to_yuv_work, 0);
    os_run_work_delay(&s->work, 1);

    if (input_name)
    {
        if (msi_add_output(NULL, input_name, name) != RET_OK)
        {
            msi_destroy(msi);
            return NULL;
        }
        s->input_msi = msi_find(input_name, 0);
        if (!s->input_msi)
        {
            msi_destroy(msi);
            return NULL;
        }
        s->input_name = input_name;
    }
    return msi;
}

int32_t yuv_to_yuv_msi_register(struct msi *route_msi, const struct yuv_to_yuv_route_cfg *cfg)
{
    struct yuv_to_yuv_s *s;
    struct msi          *output;
    int32_t              handle;

    if (!route_msi || !cfg || (!cfg->output_msi && !cfg->output_name))
    {
        return RET_ERR;
    }
    s = (struct yuv_to_yuv_s *)route_msi->priv;
    if (!s || s->signature != YUV_TO_YUV_SIGNATURE || !route_msi->action || s->stop || !route_msi->enable)
    {
        return RET_ERR;
    }
    output = cfg->output_msi;
    if (output)
    {
        if (output == route_msi || output == s->input_msi)
        {
            return RET_ERR;
        }
        msi_get(output);
    }
    else
    {
        output = msi_find(cfg->output_name, 1);
        if (!output)
        {
            return RET_ERR;
        }
    }
    if (output == route_msi || output == s->input_msi ||
        (s->input_name && output->name && os_strcmp(output->name, s->input_name) == 0) ||
        !output->fbQ.init)
    {
        msi_put(output);
        return RET_ERR;
    }

    os_mutex_lock(&s->route_lock, osWaitForever);
    for (uint8_t i = 0; i < YUV_TO_YUV_MAX_ROUTES; i++)
    {
        if (!s->routes[i].used)
        {
            memset(&s->routes[i], 0, sizeof(s->routes[i]));
            s->routes[i].used       = 1;
            s->routes[i].enable     = 1;
            s->routes[i].handle     = i + 1;
            s->routes[i].cfg        = *cfg;
            s->routes[i].cfg.enable = s->routes[i].enable;
            s->routes[i].output_msi = output;
            handle = s->routes[i].handle;
            os_mutex_unlock(&s->route_lock);
            os_run_work(&s->work);
            return handle;
        }
    }
    os_mutex_unlock(&s->route_lock);
    msi_put(output);
    return RET_ERR;
}

int32_t yuv_to_yuv_msi_unregister(struct msi *route_msi, int32_t route_handle)
{
    struct yuv_to_yuv_s *s;
    uint8_t              index;
    struct msi          *output;

    if (!route_msi || route_handle <= 0 || route_handle > YUV_TO_YUV_MAX_ROUTES)
    {
        return RET_ERR;
    }
    s = (struct yuv_to_yuv_s *)route_msi->priv;
    if (!s || s->signature != YUV_TO_YUV_SIGNATURE || s->stop)
    {
        return RET_ERR;
    }
    index = (uint8_t)(route_handle - 1);
    os_mutex_lock(&s->route_lock, osWaitForever);
    if (!s->routes[index].used)
    {
        os_mutex_unlock(&s->route_lock);
        return RET_ERR;
    }
    output = s->routes[index].output_msi;
    memset(&s->routes[index], 0, sizeof(s->routes[index]));
    os_mutex_unlock(&s->route_lock);
    msi_put(output);
    os_run_work(&s->work);
    return RET_OK;
}

int32_t yuv_to_yuv_msi_set_enable(struct msi *route_msi, int32_t route_handle, uint8_t enable)
{
    struct yuv_to_yuv_s *s;
    uint8_t              index;

    if (!route_msi || route_handle <= 0 || route_handle > YUV_TO_YUV_MAX_ROUTES)
    {
        return RET_ERR;
    }
    s = (struct yuv_to_yuv_s *)route_msi->priv;
    if (!s || s->signature != YUV_TO_YUV_SIGNATURE || s->stop)
    {
        return RET_ERR;
    }
    index = (uint8_t)(route_handle - 1);
    os_mutex_lock(&s->route_lock, osWaitForever);
    if (!s->routes[index].used)
    {
        os_mutex_unlock(&s->route_lock);
        return RET_ERR;
    }
    s->routes[index].enable     = enable ? 1 : 0;
    s->routes[index].cfg.enable = s->routes[index].enable;
    os_mutex_unlock(&s->route_lock);
    return RET_OK;
}
