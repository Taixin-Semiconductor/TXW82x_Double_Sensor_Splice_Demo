#include "basic_include.h"
#include "fatfs/osal_file.h"
#include "lib/heap/av_heap.h"
#include "lib/heap/av_psram_heap.h"
#include "lib/multimedia/msi.h"
#include "stream_define.h"
#include "audio_msi/audio_adc.h"
#include "app/video_app/file_thumb.h"
#include "app/recorder/file_process.h"
#include "app/ffavimuxer/avimuxer.h"
#include "app/record/mux_file.h"
#include "app/video_app/yuv_to_yuv_msi.h"
#include "app/video_app/record_thumb.h"

// data 申请空间函数
#define STREAM_MALLOC                       av_psram_malloc
#define STREAM_FREE                         av_psram_free
#define STREAM_ZALLOC                       av_psram_zalloc

// 结构体申请空间函数
#define STREAM_LIBC_MALLOC                  os_malloc
#define STREAM_LIBC_FREE                    os_free
#define STREAM_LIBC_ZALLOC                  os_zalloc

// 按实际音频参数计算：8kHz × 单声道 × 16bit × 帧时长
// 20ms/帧: 8000 × 1 × 2 × 0.02 = 320 字节
#ifndef AVI_AUDIO_WRITE_FRAME_NUM
#define AVI_AUDIO_WRITE_FRAME_NUM           1U // 音频N帧写入一次，N=1则直接写入
#endif
#define AVI_AUDIO_BATCH_SIZE                AVI_AUDIO_WRITE_FRAME_NUM
#define AVI_AUDIO_BATCH_TIMEOUT_MS          ((AVI_AUDIO_BATCH_SIZE * 1000U) / 50 + 20U)
#define AVI_AUDIO_BATCH_MAX_FRAME_SIZE      512U
#define AVI_AUDIO_BATCH_BUF_SIZE            (AVI_AUDIO_BATCH_SIZE * AVI_AUDIO_BATCH_MAX_FRAME_SIZE)

#define AVI_WRITE_LOCK_TIME                 500U // 写卡锁持续时间，多路写卡时使用

// 缓冲时长
#ifndef AVI_BUFFER_TIME
#define AVI_BUFFER_TIME                     2500U
#endif

#ifndef MAX_SINGLE_AVI_SIZE
#define MAX_SINGLE_AVI_SIZE                 (100 * 1024 * 1024)
#endif


enum
{
    MSI_AVI_START       = BIT(0),
    MSI_AVI_STOP        = BIT(1),
    MSI_AVI_THREAD_DEAD = BIT(2),
};

enum
{
    AVI_ENCODE_ERR_NONE,
    AVI_ENCODE_ERR_STOP,
    AVI_ENCODE_ERR_NO_SD,
};

struct avi_encode_msi_s
{
    struct msi          *msi;
    struct os_event      evt;
    struct file_process  file_process;
    uint8_t             *audio_batch_buf;      // 预分配的音频批量拼接缓冲区
    uint32_t             audio_batch_buf_size; // 缓冲区大小
    void                *fb;                   // 跨文件保留的边界帧, 作为下一个文件的首帧(与mp4_encode_msi2一致)
    uint8_t              filter_type;
    uint8_t              srcID;
    uint32_t             rec_time;
    uint32_t             rec_second;
    uint32_t             audio_encode;
    uint32_t             file_size;
    uint16_t             fps;
    uint8_t              lock;
    const char          *thumb_msi_name;
};

static uint16_t avi_get_node_size(uint8_t video_fps, uint8_t audio_en)
{
    uint16_t audio_fps = 0;
    uint16_t node_size = 0;

    // avi直接封装auadc裸帧, 音频帧率由 auadc 的帧间隔决定
    if (audio_en)
    {
        audio_fps = ((1000U + AUADC_TIME_INTERVAL - 1U) / AUADC_TIME_INTERVAL);
    }

    node_size = ((video_fps + audio_fps) * AVI_BUFFER_TIME + 1000U - 1U) / 1000U;

    return node_size;
}

static void avi_encode_audio_fb_free(struct framebuff **fb)
{
    if (fb && *fb)
    {
        msi_delete_fb(NULL, *fb);
        *fb = NULL;
    }
}

static uint32_t avi_encode_audio_batch_write(void *avi_msg, struct avi_encode_msi_s *avi_encode, struct framebuff **audio_batch, uint32_t *audio_batch_cnt)
{
    uint32_t total_len = 0;
    uint32_t offset    = 0;
    uint32_t res       = 0;
    uint8_t  can_batch = 1;

    if (!audio_batch_cnt || *audio_batch_cnt == 0)
    {
        return 0;
    }

    if (!avi_msg || !avi_encode)
    {
        for (uint32_t i = 0; i < *audio_batch_cnt; i++)
        {
            avi_encode_audio_fb_free(&audio_batch[i]);
        }
        *audio_batch_cnt = 0;
        return 0;
    }

    for (uint32_t i = 0; i < *audio_batch_cnt; i++)
    {
        if (!audio_batch[i] || audio_batch[i]->len == 0)
        {
            can_batch = 0;
            continue;
        }
        total_len += audio_batch[i]->len;
    }

    if (AVI_AUDIO_BATCH_SIZE <= 1U || !avi_encode->audio_batch_buf || total_len > avi_encode->audio_batch_buf_size)
    {
        can_batch = 0;
    }

    if (can_batch)
    {
        // 多帧拼接后一次写入
        for (uint32_t i = 0; i < *audio_batch_cnt; i++)
        {
            os_memcpy(avi_encode->audio_batch_buf + offset, audio_batch[i]->data, audio_batch[i]->len);
            offset += audio_batch[i]->len;
            avi_encode_audio_fb_free(&audio_batch[i]);
        }
        _os_printf(KERN_INFO "A%d", *audio_batch_cnt);
        res |= avimuxer_audio(avi_msg, avi_encode->audio_batch_buf, total_len);
    }
    else
    {
        // 单帧或总长度超出缓冲区，逐帧写入
        for (uint32_t i = 0; i < *audio_batch_cnt; i++)
        {
            if (audio_batch[i] && audio_batch[i]->len)
            {
                _os_printf(KERN_INFO "A");
                res |= avimuxer_audio(avi_msg, audio_batch[i]->data, audio_batch[i]->len);
            }
            avi_encode_audio_fb_free(&audio_batch[i]);
        }
    }

    *audio_batch_cnt = 0;
    return res;
}

static void avi_multi_record_lock(struct avi_encode_msi_s *avi_encode)
{
    if (!avi_encode->file_process.need_lock || avi_encode->lock)
    {
        return;
    }

    os_mutex_lock(&mult_record.mutex, osWaitForever);
    mult_record.start_time = os_jiffies();
    avi_encode->lock       = 1;
}

static void avi_multi_record_unlock(struct avi_encode_msi_s *avi_encode, uint32_t timeout)
{
    if (!avi_encode->lock)
    {
        return;
    }

    if (timeout && (os_jiffies() - mult_record.start_time) < timeout)
    {
        return;
    }

    mult_record.start_time = 0;
    os_mutex_unlock(&mult_record.mutex);
    avi_encode->lock = 0;
}

static int avi_encode_running(struct msi *msi, uint32_t save_time, void *fp, const char *avi_filename, uint32_t filesize)
{
    struct avi_encode_msi_s *avi_encode                        = (struct avi_encode_msi_s *) msi->priv;
    void                    *avi_msg                           = NULL;
    void                    *mux_file                          = NULL;
    file_ops_t               file_ops                          = {0};
    struct framebuff        *fb                                = avi_encode->fb; // 获取缓冲的一帧数据
    avi_encode->fb                                             = NULL;
    struct framebuff        *audio_batch[AVI_AUDIO_BATCH_SIZE] = {0};
    uint32_t                 AVI_status                        = 0;
    uint32_t                 write_start_time                  = 0;
    uint32_t                 sys_start_time                    = os_jiffies();
    uint32_t                 count_fps                         = 0;
    uint32_t                 audio_fps                         = 0;
    uint32_t                 last_syn_time                     = 0;
    uint32_t                 already_save_time                 = 0;
    uint32_t                 fbtime                            = 0;
    uint32_t                 audio_first_time                  = 0;
    uint32_t                 audio_batch_cnt                   = 0;
    uint32_t                 audio_batch_start_time            = 0;
    uint32_t                 fps                               = avi_encode->fps ? avi_encode->fps : 25;
    uint32_t                 fps_time                          = 1000 / fps;
    uint8_t                  stop_draining                     = 0;
    uint8_t                  audio_batch_lock                  = 0;
    uint8_t                  sync_lock                         = 0;
    int                      ret                               = AVI_ENCODE_ERR_NONE;
    uint32_t                 res                               = 0;

    os_printf(KERN_INFO "%s %d, avi start\n", __FUNCTION__, __LINE__);

    if (!fp)
    {
        os_sleep_ms(1);
        ret = AVI_ENCODE_ERR_NO_SD;
        goto avi_encode_running_clean_end;
    }

    mux_file = mux_file_open((F_FILE *) fp, filesize, MUX_FILE_ALIGN_EN);
    if (mux_file)
    {
        mux_file_get_ops(mux_file, &file_ops);
        avi_msg = avimuxer_init_with_file(fp, &file_ops, filesize, 1280, 720, fps, 0, avi_encode->audio_encode);
    }

    if (!avi_msg)
    {
        os_printf(KERN_ERR "%s %d, avi open init failed\n", __FUNCTION__, __LINE__);
        ret = AVI_ENCODE_ERR_NO_SD;
        goto avi_encode_running_clean_end;
    }

    if (avi_encode->thumb_msi_name)
    {
        record_thumb_create(avi_encode->thumb_msi_name, avi_filename);
    }
    
    msi->enable = 1;

    while (fp)
    {
        os_event_wait(&avi_encode->evt, MSI_AVI_STOP, &AVI_status, OS_EVENT_WMODE_OR, 0);
        // 结束写卡
        if (AVI_status & MSI_AVI_STOP)
        {
            ret           = AVI_ENCODE_ERR_STOP;
            msi->enable   = 0;
            stop_draining = 1;
        }

        if (fb == NULL)
        {
            fb = msi_get_fb(msi, 1);
            // 写卡锁控制: 仅need_lock=1时使用mutex，持有锁且缓冲区已写完时释放锁
            if (fb == NULL)
            {
                avi_multi_record_unlock(avi_encode, AVI_WRITE_LOCK_TIME);
            }
        }

        if (stop_draining && fb == NULL && audio_batch_cnt == 0)
        {
            os_printf(KERN_INFO "%s %d, avi stop\n", __FUNCTION__, __LINE__);
            goto avi_encode_running_end;
        }

        // 有数据要写时加锁，仅need_lock=1时使用mutex
        if (fb != NULL)
        {
            avi_multi_record_lock(avi_encode);
        }

        if (fb && fb->mtype == F_JPG)
        {
            if (!stop_draining && write_start_time != 0 && fb->time >= write_start_time && fb->time - write_start_time >= save_time)
            {
                avi_encode->fb = fb;
                fb             = NULL;
                os_printf(KERN_INFO "%s %d, avi stop\n", __FUNCTION__, __LINE__);
                goto avi_encode_running_end;
            }

            if (write_start_time == 0)
            {
                write_start_time = fb->time;
            }
            count_fps++;
            _os_printf(KERN_INFO "O");
            if ((fb->time - write_start_time) / fps_time > count_fps)
            {
                uint32_t insert_num = ((fb->time - write_start_time) / fps_time) - count_fps;
                for (int i = 0; i < insert_num; i++)
                {
                    res |= avimuxer_video(avi_msg, fb->data, fb->len, 1, 1);
                    count_fps++;
                }
            }
            res |= avimuxer_video(avi_msg, fb->data, fb->len, 1, 0);

            fbtime = fb->time;
            msi_delete_fb(NULL, fb);
            fb = NULL;

            if (0 != res)
            {
                os_printf(KERN_ERR "%s %d\n", __FUNCTION__, __LINE__);
                goto avi_encode_running_clean_end;
            }
        }
        else if (avi_encode->audio_encode && write_start_time && fb && fb->mtype == F_AUDIO)
        {
            if (audio_first_time == 0)
            {
                if (fb->time >= write_start_time)
                {
                    audio_first_time = fb->time;
                }
                else
                {
                    _os_printf("P");
                    // 音频时间不对,直接删除
                    msi_delete_fb(NULL, fb);
                    fb = NULL;
                    continue;
                }
            }
            audio_fps++;
            audio_batch[audio_batch_cnt++] = fb;
            fb                             = NULL;

            if (audio_batch_cnt == 1)
            {
                audio_batch_start_time = os_jiffies();
            }

            if (audio_batch_cnt >= AVI_AUDIO_BATCH_SIZE)
            {
                res |= avi_encode_audio_batch_write(avi_msg, avi_encode, audio_batch, &audio_batch_cnt);
                audio_batch_start_time = 0;
                if (0 != res)
                {
                    os_printf(KERN_ERR "%s %d\n", __FUNCTION__, __LINE__);
                    goto avi_encode_running_clean_end;
                }
            }
        }
        else if (fb)
        {
            msi_delete_fb(NULL, fb);
            fb = NULL;
        }

        // 音频批量写入超时检查: 未满batch但超时则flush
        if (audio_batch_cnt > 0 && audio_batch_start_time && (stop_draining || os_jiffies() - audio_batch_start_time >= AVI_AUDIO_BATCH_TIMEOUT_MS))
        {
            if (!avi_encode->lock)
            {
                avi_multi_record_lock(avi_encode);
                audio_batch_lock = 1;
            }
            res |= avi_encode_audio_batch_write(avi_msg, avi_encode, audio_batch, &audio_batch_cnt);
            audio_batch_start_time = 0;
            if (audio_batch_lock)
            {
                avi_multi_record_unlock(avi_encode, 0);
                audio_batch_lock = 0;
            }
            if (0 != res)
            {
                os_printf(KERN_ERR "%s %d\n", __FUNCTION__, __LINE__);
                goto avi_encode_running_clean_end;
            }
        }

        // 如果系统时间超过了30s依然没有保存完成,就直接退出
        if (!stop_draining && os_jiffies() - sys_start_time >= save_time + 30 * 1000)
        {
            os_printf(KERN_INFO "%s %d, avi stop timeout\n", __FUNCTION__, __LINE__);
            goto avi_encode_running_clean_end;
        }

        if (avi_msg && avimuxer_sync_judge(avi_msg, 1000))
        {
            if (!avi_encode->lock)
            {
                avi_multi_record_lock(avi_encode);
                sync_lock = 1;
            }
            avimuxer_sync(avi_msg);
            if (sync_lock)
            {
                avi_multi_record_unlock(avi_encode, 0);
                sync_lock = 0;
            }
        }

        if (fbtime - last_syn_time > 1000)
        {
            last_syn_time          = fbtime;
            already_save_time      = fbtime - write_start_time;
            avi_encode->rec_second = already_save_time / 1000;
            os_printf(KERN_DEBUG "avi second: %d\n", already_save_time / 1000);
        }
    }

avi_encode_running_clean_end:
    if (fb)
    {
        msi_delete_fb(NULL, fb);
        fb = NULL;
    }

    // 清空缓冲区
    msi->enable = 0;
    while (1)
    {
        fb = msi_get_fb(msi, 0);
        if (fb)
        {
            msi_delete_fb(NULL, fb);
        }
        else
        {
            break;
        }
    }

avi_encode_running_end:

    // 退出前flush剩余音频batch
    if (avi_msg && audio_batch_cnt > 0)
    {
        res |= avi_encode_audio_batch_write(avi_msg, avi_encode, audio_batch, &audio_batch_cnt);
    }

    avi_encode->rec_second = 0;

    if (avi_msg)
    {
        avimuxer_exit(avi_msg);
    }
    if (mux_file)
    {
        mux_file_close(mux_file);
        mux_file = NULL;
    }

    if (fp)
    {
        osal_fclose(fp);
        fp = NULL;
    }

    if (res)
    {
        os_printf(KERN_ERR "avi encode error: %d\n", res);
    }
    os_printf(KERN_DEBUG "avi encode end\n");
    return ret;
}

static void avi_encode_thread(void *d)
{
    int                      ret          = 0;
    uint32_t                 avi_status   = 0;
    struct msi              *msi          = (struct msi *) d;
    struct avi_encode_msi_s *avi_encode   = (struct avi_encode_msi_s *) msi->priv;
    struct file_process     *file_process = &avi_encode->file_process;
    void                    *fp           = NULL;
    uint32_t                 filesize     = 0;
    char                     filename[64];
    char                     filepath[64];
    uint32_t                 start        = 0;

    msi_get(msi);
    os_event_wait(&avi_encode->evt, MSI_AVI_START | MSI_AVI_STOP, &avi_status, OS_EVENT_WMODE_OR | OS_EVENT_WMODE_CLEAR, -1);
    if (avi_status & MSI_AVI_STOP)
    {
        goto avi_encode_thread_end;
    }

    while (msi)
    {
        filesize = ((avi_encode->rec_time / 60) + (avi_encode->rec_time % 60 ? 1 : 0)) * avi_encode->file_size;
        if (file_process->create_file)
        {
            if (avi_encode->fb)
            {
                struct framebuff *fb     = avi_encode->fb;
                file_process->frame_time = fb->time + 1;
            }

            start = os_jiffies();
            fp = file_process->create_file(file_process, filename, filepath, filesize);
            os_printf("avi create file time: %dms\r\n", os_jiffies() - start);
        }

        ret = avi_encode_running(msi, avi_encode->rec_time * 1000, fp, filename, filesize);

        file_process->frame_time = 0;

        if (file_process->lock_file && ret != AVI_ENCODE_ERR_NO_SD)
        {
            // 改名/加只读属性同样是写卡操作
            avi_multi_record_lock(avi_encode);
            file_process->lock_file(filename, filepath);
            avi_multi_record_unlock(avi_encode, 0);
        }

        if (ret)
        {
            if (file_process->loop_free)
            {
                file_process->loop_free(&file_process->loop);
            }
            // 如果是sd异常,延迟1s然后重新尝试重新录像(同时检测是否要停止)
            if (ret == AVI_ENCODE_ERR_NO_SD)
            {
                avi_status = 0;
                os_event_wait(&avi_encode->evt, MSI_AVI_STOP, &avi_status, OS_EVENT_WMODE_OR, 1000);
                if (avi_status & MSI_AVI_STOP)
                {
                    break;
                }
            }
            else
            {
                break;
            }
        }
        os_printf(KERN_DEBUG "%s %d end, ret: %d\n", __FUNCTION__, __LINE__, ret);
    }

avi_encode_thread_end:
    os_event_set(&avi_encode->evt, MSI_AVI_THREAD_DEAD, NULL);
    msi_put(msi);
    os_printf(KERN_DEBUG "%s %d end\n", __FUNCTION__, __LINE__);
}

static int32_t avi_encode_msi_action(struct msi *msi, uint32_t cmd_id, uint32_t param1, uint32_t param2)
{
    int32_t                  ret        = RET_OK;
    struct avi_encode_msi_s *avi_encode = (struct avi_encode_msi_s *) msi->priv;
    switch (cmd_id)
    {
        case MSI_CMD_POST_DESTROY:
        {
            os_event_wait(&avi_encode->evt, MSI_AVI_THREAD_DEAD, NULL, OS_EVENT_WMODE_OR | OS_EVENT_WMODE_CLEAR, -1);
            if (avi_encode->fb)
            {
                msi_delete_fb(NULL, (struct framebuff *) avi_encode->fb);
                avi_encode->fb = NULL;
            }
            if (avi_encode->audio_batch_buf)
            {
                STREAM_FREE(avi_encode->audio_batch_buf);
                avi_encode->audio_batch_buf = NULL;
            }
            os_event_del(&avi_encode->evt);
            STREAM_LIBC_FREE(avi_encode);
            // 引用计数减少，最后一个实例销毁时释放mutex
            {
                uint32_t irq_flag  = disable_irq();
                uint8_t  mutex_del = 0;
                if (mult_record.count > 0)
                {
                    mult_record.count--;
                    if (mult_record.count == 0 && mult_record.init)
                    {
                        mult_record.init = 0;
                        mutex_del        = 1;
                    }
                }
                enable_irq(irq_flag);
                if (mutex_del)
                {
                    os_mutex_del(&mult_record.mutex);
                }
            }
        }
        break;
        case MSI_CMD_PRE_DESTROY:
        {
            os_event_set(&avi_encode->evt, MSI_AVI_STOP, NULL);
        }
        break;

        case MSI_CMD_TRANS_FB:
        {
            struct framebuff *fb = (struct framebuff *) param1;

            // 暂时接收所有的音频
            if (fb->mtype == F_JPG && avi_encode->filter_type != (uint8_t) ~0)
            {
                ret = RET_ERR;
                if (avi_encode->filter_type == fb->stype)
                {
                    ret = RET_OK;
                }
            }
        }
        break;

        case MSI_CMD_GET_RUNNING:
        {
            uint32_t rflags = 0;
            os_event_wait(&avi_encode->evt, MSI_AVI_THREAD_DEAD | MSI_AVI_STOP, &rflags, OS_EVENT_WMODE_OR, 0);
            if (param1)
            {
                *(uint32_t *) param1 = (rflags & (MSI_AVI_THREAD_DEAD | MSI_AVI_STOP)) ? 0 : 1;
            }
        }
        break;
        case MSI_CMD_MEDIA_CTRL:
        {
            uint32_t cmd_self = (uint32_t) param1;
            uint32_t arg      = (uint32_t) param2;
            switch (cmd_self)
            {
                case MSI_MEDIA_CTRL_GET_RECTIME:
                {
                    *(uint32_t *) arg = avi_encode->rec_second;
                }
                break;
                case MSI_MEDIA_CTRL_RECORD_START:
                {
                    os_event_set(&avi_encode->evt, MSI_AVI_START, NULL);
                }
                break;
                case MSI_MEDIA_CTRL_SET_RECORD_SIZE:
                {
                    avi_encode->file_size = arg;
                }
                break;
                case MSI_MEDIA_CTRL_SET_RECORD_SEC:
                {
                    avi_encode->rec_time = arg;
                }
                break;
            }
        }
        break;
    }
    return ret;
}

struct msi *avi_encode_msi2_init(const char *avi_msi_name, uint8_t srcID, uint8_t filter_type, uint8_t rec_time,
                                 uint32_t audio_encode, struct file_process *file_process, uint8_t mode)
{
    uint16_t                 video_fps  = 25;
    uint16_t                 node_size  = avi_get_node_size(video_fps, audio_encode ? 1 : 0);
    uint8_t                  is_new     = 0;
    struct msi              *msi        = msi_new(avi_msi_name, node_size, &is_new);
    struct avi_encode_msi_s *avi_encode = NULL;

    (void) mode;
    if (is_new)
    {
        avi_encode = (struct avi_encode_msi_s *) STREAM_LIBC_ZALLOC(sizeof(struct avi_encode_msi_s));
        ASSERT(avi_encode);
        avi_encode->filter_type = filter_type;
        avi_encode->srcID       = srcID;
        avi_encode->rec_time    = (uint32_t) rec_time * 60U;
        avi_encode->file_size   = MAX_SINGLE_AVI_SIZE;
        avi_encode->fps         = video_fps;
        if (file_process == NULL)
        {
            // 配置默认值
            avi_encode->file_process.rec_path    = REC_PATH;
            avi_encode->file_process.ext_name    = AVI_EXTENSION_NAME;
            avi_encode->file_process.create_file = rec_create_file;
            avi_encode->file_process.loop_free   = rec_loop_free;
        }
        else
        {
            os_memcpy(&avi_encode->file_process, file_process, sizeof(struct file_process));
        }
        // 缩略图通道名优先用recorder配置的,未配置则用默认
        avi_encode->thumb_msi_name = avi_encode->file_process.thumb_msi_name ? avi_encode->file_process.thumb_msi_name : SR_AVI_THUMB;

        avi_encode->audio_encode         = audio_encode;
        avi_encode->audio_batch_buf_size = (avi_encode->audio_encode && AVI_AUDIO_BATCH_SIZE > 1U) ? AVI_AUDIO_BATCH_BUF_SIZE : 0;
        if (avi_encode->audio_batch_buf_size > 0)
        {
            avi_encode->audio_batch_buf = (uint8_t *) STREAM_MALLOC(avi_encode->audio_batch_buf_size);
            if (!avi_encode->audio_batch_buf)
            {
                avi_encode->audio_batch_buf_size = 0;
            }
        }

        os_event_init(&avi_encode->evt);
        avi_encode->msi = msi;
        msi->priv       = avi_encode;
        msi->action     = avi_encode_msi_action;
    }
    else
    {
        // 不要重复打开,同一个名称需要等待上一次写入完成后并且关闭后才可以重新打开
        // 因为这里new了一次,所以要destroy一次(new和destroy要配对,实际msi的destroy是在另一个地方)
        if (msi)
        {
            msi_destroy(msi);
            msi = NULL;
        }
        goto avi_encode_msi_init_end;
    }

    if (avi_encode->file_process.need_lock && !mult_record.init)
    {
        os_mutex_init(&mult_record.mutex);
        mult_record.init = 1;
    }
    mult_record.count++;

    void *avi_hdl = os_task_create("avi_encode", avi_encode_thread, msi, OS_TASK_PRIORITY_ABOVE_NORMAL, 0, NULL, 2048);
    os_printf(KERN_DEBUG "avi_hdl: %p\n", avi_hdl);
    if (!avi_hdl && avi_encode)
    {
        os_event_set(&avi_encode->evt, MSI_AVI_THREAD_DEAD, NULL);
    }
avi_encode_msi_init_end:
    return msi;
}
