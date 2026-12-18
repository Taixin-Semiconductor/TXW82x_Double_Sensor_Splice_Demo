#include "basic_include.h"
#include "lib/multimedia/msi.h"
#include "stream_frame.h"
#include "lib/video/dvp/jpeg/jpg.h"
#include "lib/heap/av_heap.h"
#include "lib/heap/av_psram_heap.h"
#include "app/video_app/gen420_hardware_msi.h"
#include "app/video_app/video_msi.h"

// data申请空间函数
#define STREAM_MALLOC av_psram_malloc
#define STREAM_FREE   av_psram_free
#define STREAM_ZALLOC av_psram_zalloc

// 结构体申请空间函数
#define STREAM_LIBC_MALLOC av_malloc
#define STREAM_LIBC_FREE   av_free
#define STREAM_LIBC_ZALLOC av_zalloc

struct avi_thumb_s
{
    struct msi *msi;
    const char *source_msi_name;
    uint8_t     thumb_name[64];
    uint8_t     filter_type;
    uint8_t     srcID;
    uint8_t     src_bind;
};

int32_t avi_thumb_msi_action(struct msi *msi, uint32_t cmd_id, uint32_t param1, uint32_t param2)
{
    int32_t             ret       = RET_OK;
    struct avi_thumb_s *avi_thumb = (struct avi_thumb_s *) msi->priv;
    switch (cmd_id)
    {
        case MSI_CMD_POST_DESTROY:
        {
            if (avi_thumb->src_bind)
            {
                msi_del_output(NULL, avi_thumb->source_msi_name, avi_thumb->msi->name);
                avi_thumb->src_bind = 0;
            }
            STREAM_LIBC_FREE(avi_thumb);
        }
        break;

        // 需要关闭,则将关联的msi关闭
        case MSI_CMD_PRE_DESTROY:
        {
            if (avi_thumb->src_bind)
            {
                msi_del_output(NULL, avi_thumb->source_msi_name, avi_thumb->msi->name);
                avi_thumb->src_bind = 0;
            }
        }
        break;

        // 接收到数据,唤醒workqueue,去组图,理论有图都要重新组,然后通过output的时候过滤类型,这里也可以先过滤部分类型
        case MSI_CMD_TRANS_FB:
        {
            struct framebuff *fb = (struct framebuff *) param1;

            if (fb->mtype == F_JPG && avi_thumb->srcID == fb->srcID && (!avi_thumb->filter_type || avi_thumb->filter_type == fb->stype))
            {
                struct framebuff *c_fb = fb_clone(fb, F_THUMB_JPG << 8 | fb->stype, msi);
                if (c_fb)
                {
                    c_fb->priv = avi_thumb->thumb_name;
                    msi_output_fb(msi, c_fb);
                    msi->enable = 0;
                    if (avi_thumb->src_bind)
                    {
                        msi_del_output(NULL, avi_thumb->source_msi_name, avi_thumb->msi->name);
                        avi_thumb->src_bind = 0;
                    }
                }
            }
            ret = RET_OK + 1;
        }
        break;
        case MSI_CMD_FREE_FB:
        {
        }
        break;
        default:
            break;
    }
    return ret;
}

struct msi *avi_thumb_msi_init(const char *filename, uint8_t srcID, uint8_t filter)
{
    uint8_t     is_new;
    struct msi *msi = msi_new(SR_AVI_THUMB, 0, &is_new);

    struct avi_thumb_s *avi_thumb = NULL;

    if (is_new)
    {
        avi_thumb = (struct avi_thumb_s *) STREAM_LIBC_ZALLOC(sizeof(struct avi_thumb_s));
        os_memcpy(avi_thumb->thumb_name, filename, strlen(filename) + 1);
        msi->priv              = avi_thumb;
        avi_thumb->msi         = msi;
        avi_thumb->source_msi_name = R_GEN420_JPG_RECODE;
        avi_thumb->filter_type = filter;
        avi_thumb->srcID       = srcID;
        msi->action            = avi_thumb_msi_action;
        // 给到解码然后生成缩略图
        msi_add_output(msi, NULL, R_THUMB_USB);
        // msi_add_output(NULL, ROUTE_USB, SR_AVI_THUMB); // avi缩略图?
    }
    else
    {
        avi_thumb = (struct avi_thumb_s *) msi->priv;
        os_memcpy(avi_thumb->thumb_name, filename, strlen(filename) + 1);
        avi_thumb->filter_type = filter;
        avi_thumb->srcID       = srcID;
    }

    if (!avi_thumb->src_bind && msi_add_output(NULL, avi_thumb->source_msi_name, avi_thumb->msi->name) == RET_OK)
    {
        avi_thumb->src_bind = 1;
    }
    msi->enable = 1;

    return msi;
}

static uint8_t filter(void *f, uint8_t recv_type)
{
    struct framebuff *fb  = (struct framebuff *) f;
    uint8_t           res = 1;

    if ((fb->mtype == F_JPG || fb->mtype == F_JPG_NODE) && fb->stype == recv_type)
    {
        res = 0;
    }

    return res;
}

struct msi *gen_avi_thumb_init(const char *thumb_msi_name, uint32_t *magic, uint8_t jpg_num)
{
    uint32_t    thumb_magic = 0;
    struct msi *gen420_jpg_msi;
    struct msi *thumb_msi;

    gen420_jpg_msi = gen420_jpg_msi_init(R_GEN420_AVI_THUMB_JPG, jpg_num, FSTYPE_OVER_AVI_THUMB_JPG, JPG_LOCK_GEN420_AVI_THUMB_ENCODE, GEN420_QUEUE_THUMB_JPEG_AVI, NULL, filter);
    if (!gen420_jpg_msi)
    {
        return NULL;
    }
    msi_do_cmd(gen420_jpg_msi, MSI_CMD_JPG_RECODE, MSI_JPG_RECODE_DEL_OUTPUT, 1);    // 每次删除输出
    do
    {
        thumb_magic ^= os_jiffies();
        thumb_magic ^= (uint32_t) gen420_jpg_msi;
    } while (!thumb_magic);

    thumb_msi = thumb_over_dpi_msi_init(thumb_msi_name, 0, FSTYPE_OVER_AVI_THUMB_JPG, thumb_magic);
    if (!thumb_msi)
    {
        msi_put(gen420_jpg_msi);
        return NULL;
    }

    msi_do_cmd(gen420_jpg_msi, MSI_CMD_JPG_RECODE, MSI_JPG_RECODE_MAGIC, thumb_magic);
    msi_do_cmd(gen420_jpg_msi, MSI_CMD_JPG_RECODE, MSI_JPG_RECODE_FORCE_TYPE, FSTYPE_OVER_AVI_THUMB_JPG);
    msi_add_output(gen420_jpg_msi, NULL, thumb_msi->name);
    msi_add_output(thumb_msi, NULL, gen420_jpg_msi->name);
    msi_add_output(thumb_msi, NULL, R_FILE_MSI);

    if (magic)
    {
        *magic = thumb_magic;
    }
    msi_put(gen420_jpg_msi);
    return thumb_msi;
}

struct msi *avi_thumb_msi_init2(const char *filename, uint8_t srcID, uint8_t filter)
{
    (void) srcID;
    (void) filter;

    struct msi *yuv_msi = msi_find(R_YUV_THUMB_AVI, 1);
    if (yuv_msi)
    {
        msi_do_cmd(yuv_msi, MSI_CMD_YUV_THUMB, 0, (uint32_t)filename);
        msi_put(yuv_msi);
    }
    
    return NULL;
}
