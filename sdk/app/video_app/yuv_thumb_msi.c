#include "basic_include.h"
#include "lib/multimedia/msi.h"
#include "stream_frame.h"

#include "lib/heap/av_heap.h"
#include "lib/heap/av_psram_heap.h"

// data申请空间函数
#define STREAM_MALLOC av_psram_malloc
#define STREAM_FREE   av_psram_free
#define STREAM_ZALLOC av_psram_zalloc

// 结构体申请空间函数
#define STREAM_LIBC_MALLOC av_malloc
#define STREAM_LIBC_FREE   av_free
#define STREAM_LIBC_ZALLOC av_zalloc

struct yuv_thumb_s
{
    struct msi *msi;
    char        thumb_name[64];
    uint32_t    magic;
    uint8_t     filter_type;
    uint8_t     srcID;
};

static int32_t yuv_thumb_msi_action(struct msi *msi, uint32_t cmd_id, uint32_t param1, uint32_t param2)
{
    int32_t             ret       = RET_OK;
    struct yuv_thumb_s *yuv_thumb = (struct yuv_thumb_s *) msi->priv;
    switch (cmd_id)
    {
        case MSI_CMD_POST_DESTROY:
        {
            STREAM_LIBC_FREE(yuv_thumb);
        }
        break;

        // 需要关闭,则将关联的msi关闭
        case MSI_CMD_PRE_DESTROY:
        {
        }
        break;

        case MSI_CMD_TRANS_FB:
        {
            struct framebuff *fb = (struct framebuff *) param1;
            if (!fb || !yuv_thumb)
            {
                ret = RET_ERR;
                break;
            }
            // 如果是yuv,就去生成缩略图
            if (fb->mtype == F_YUV)
            {
                struct yuv_arg_s           *src_arg = (struct yuv_arg_s *) fb->priv;
                struct framebuff           *thumb_fb;
                struct takephoto_yuv_arg_s *arg;

                if (!yuv_thumb || !src_arg || !src_arg->out_w || !src_arg->out_h)
                {
                    ret = RET_ERR;
                    break;
                }
                thumb_fb = fb_alloc(fb->data, fb->len, F_YUV << 8 | fb->stype, msi);
                if (!thumb_fb)
                {
                    ret = RET_ERR;
                    break;
                }
                arg = (struct takephoto_yuv_arg_s *) STREAM_LIBC_ZALLOC(sizeof(struct takephoto_yuv_arg_s));
                if (!arg)
                {
                    msi_delete_fb(NULL, thumb_fb);
                    ret = RET_ERR;
                    break;
                }
                os_memcpy(&arg->yuv_arg, src_arg, sizeof(struct yuv_arg_s));
                arg->yuv_arg.magic = yuv_thumb->magic;
                arg->yuv_arg.type  = YUV_ARG_TAKEPHOTO;
                os_memcpy(arg->name, yuv_thumb->thumb_name, strlen(yuv_thumb->thumb_name) + 1);
                thumb_fb->priv   = arg;
                thumb_fb->time   = fb->time;
                thumb_fb->srcID  = fb->srcID;
                thumb_fb->datatag = fb->datatag;
                fb_ref(thumb_fb, fb);
                msi_output_fb(msi, thumb_fb);
                _os_printf("Y");
                msi->enable = 0;
            }
            ret = RET_ERR;
        }
        break;
        case MSI_CMD_YUV_THUMB:
        {
            uint32_t cmd_self = (uint32_t) param1;
            const char *name = (const char *) param2;
            switch (cmd_self)
            {
                case 0:
                {
                    size_t name_len;
                    if (!yuv_thumb || !name)
                    {
                        ret = RET_ERR;
                        break;
                    }
                    name_len = strlen(name);
                    if (name_len >= sizeof(yuv_thumb->thumb_name))
                    {
                        ret = RET_ERR;
                        break;
                    }
                    // arg是文件名
                    os_memcpy(yuv_thumb->thumb_name, name, name_len + 1);
                    msi->enable = 1;
                    break;
                }

                default:
                    break;
            }
        }
        break;
        case MSI_CMD_FREE_FB:
        {
            struct framebuff *fb = (struct framebuff *) param1;
            if (fb && !fb->clone && fb->priv)
            {
                STREAM_LIBC_FREE(fb->priv);
                fb->priv = NULL;
            }
        }
        break;
        default:
            break;
    }
    return ret;
}

struct msi *yuv_thumb_msi_init(const char *name, const char *output_name,uint32_t magic)
{
    if (!name || !output_name)
    {
        return NULL;
    }

    struct yuv_thumb_s *yuv_thumb = NULL;
    uint8_t             is_new    = 0;
    struct msi         *msi       = msi_new(name, 1, &is_new);
    if (!msi)
    {
        return NULL;
    }

    if (is_new)
    {
        yuv_thumb        = (struct yuv_thumb_s *) STREAM_LIBC_ZALLOC(sizeof(struct yuv_thumb_s));
        if (!yuv_thumb)
        {
            msi_destroy(msi);
            return NULL;
        }
        msi->priv        = yuv_thumb;
        yuv_thumb->msi   = msi;
        yuv_thumb->magic = magic;
        msi->action      = yuv_thumb_msi_action;
        // 给到解码然后生成缩略图
        if (msi_add_output(msi, NULL, output_name) != RET_OK)
        {
            msi_destroy(msi);
            return NULL;
        }
        msi->enable = 0;
    }
    else
    {
        yuv_thumb        = (struct yuv_thumb_s *) msi->priv;
        if (!yuv_thumb)
        {
            msi_destroy(msi);
            return NULL;
        }
        yuv_thumb->magic = magic;
    }
    return msi;
}
