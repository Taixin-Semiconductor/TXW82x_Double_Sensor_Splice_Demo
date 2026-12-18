#include "basic_include.h"
#include "lib/multimedia/msi.h"
#include "stream_define.h"
#include "gen420_hardware_msi.h"
#include "lib/video/dvp/jpeg/jpg.h"
#include "video_msi.h"
#include "lib/heap/av_psram_heap.h"

// data申请空间函数
#define STREAM_MALLOC av_psram_malloc
#define STREAM_FREE   av_psram_free
#define STREAM_ZALLOC av_psram_zalloc
struct yuv_to_jpg_msi_s
{
    struct msi *encode_msi;
    uint32_t    magic;
    uint8_t     is_gen420_or_scale1; // 0:gen420, 1:scale1_jpg
};

static int32_t yuv_to_jpg_action(struct msi *msi, uint32_t cmd_id, uint32_t param1, uint32_t param2)
{
    int32_t                  ret        = RET_OK;
    struct yuv_to_jpg_msi_s *n_msi_priv = (struct yuv_to_jpg_msi_s *) msi->priv;
    switch (cmd_id)
    {
        case MSI_CMD_POST_DESTROY:
        {
            if (n_msi_priv->encode_msi)
            {
                msi_destroy(n_msi_priv->encode_msi);
                n_msi_priv->encode_msi = NULL;
            }
            STREAM_FREE(n_msi_priv);
            msi->priv = NULL;
            break;
        }
        // 这里需要特殊处理,分别是yuv数据给到gen420编码,jpg发送到output
        // 所以这里只是接收两个数据,yuv和jpg,主要不要随便给数据,否则编码会出问题
        case MSI_CMD_TRANS_FB:
        {
            struct framebuff           *fb                = (struct framebuff *) param1;
            struct takephoto_yuv_arg_s *takephoto_yuv_arg = NULL;

            if (fb && fb->mtype == F_YUV)
            {
                takephoto_yuv_arg = (struct takephoto_yuv_arg_s *) fb->priv;
                // magic不匹配,则直接退出
                if (!takephoto_yuv_arg || (n_msi_priv->magic && takephoto_yuv_arg->yuv_arg.magic != n_msi_priv->magic))
                {
                }
                else
                {
                    os_printf("encode_w:%d\tencode_h:%d\n",takephoto_yuv_arg->target_encode_w,takephoto_yuv_arg->target_encode_h);
                    // 判断,如果是插值,则要判断对应对应参数是否匹配成功,不匹配则直接退出
                    if (n_msi_priv->is_gen420_or_scale1 && (!takephoto_yuv_arg->target_encode_w || !takephoto_yuv_arg->target_encode_h))
                    {
                    }
                    else
                    {
                        struct framebuff *send_fb = fb_clone(fb, fb->mtype << 8 | fb->stype, msi);
                        // 特殊处理,利用fb多余字段来作为标记
                        if (send_fb)
                        {
                            // 特殊处理,利用fb多余字段来作为标记
                            send_fb->rev = 1;
                            if (send_fb)
                            {
                                // 克隆后给到后级编码,不会修改原始fb
                                msi_recv_fb(n_msi_priv->encode_msi, send_fb);
                                msi_delete_fb(NULL, send_fb);
                            }
                        }
                    }
                }

                ret = RET_OK + 1;
            }
            break;
        }
        case MSI_CMD_FREE_FB:
        {
            break;
        }
        default:
            break;
    }
    return ret;
}

// 强行输出特殊类型,主要用于识别是否为自己要的类型图片
struct msi *yuv_to_jpg_msi(const char *name, uint8_t is_scale, uint8_t which_jpg, uint8_t force_type, uint32_t magic)
{
    uint8_t                  isnew      = 0;
    struct msi              *n_msi      = NULL;
    struct yuv_to_jpg_msi_s *n_msi_priv = NULL;
    n_msi                               = msi_new(name, 0, &isnew);
    if (n_msi && isnew)
    {
        n_msi_priv = (struct yuv_to_jpg_msi_s *) STREAM_ZALLOC(sizeof(struct yuv_to_jpg_msi_s));
        if (!n_msi_priv)
        {
            goto err_end;
        }
        if (is_scale)
        {
            n_msi_priv->encode_msi          = scale1_jpg_msi_init(R_COMMON_SCALE1, which_jpg, 0, JPG_LOCK_SCALE1_COMMON, force_type, NULL, 1);
            n_msi_priv->is_gen420_or_scale1 = 1;
        }
        else
        {
            n_msi_priv->encode_msi          = gen420_jpg_msi_init(R_COMMON_GEN420, which_jpg, 0, JPG_LOCK_GEN420_COMMON, GEN420_QUEUE_COMMON_JPEG, NULL, NULL);
            n_msi_priv->is_gen420_or_scale1 = 0;
        }

        if (!n_msi_priv->encode_msi)
        {
            goto err_end;
        }
        msi_do_cmd(n_msi_priv->encode_msi, MSI_CMD_JPG_RECODE, MSI_JPG_RECODE_FORCE_TYPE, force_type);
        if (msi_add_output(n_msi_priv->encode_msi, NULL, n_msi->name) != RET_OK)
        {
            goto err_end;
        }
        n_msi_priv->magic = magic;
        n_msi->priv       = (void *) n_msi_priv;
        n_msi->action     = yuv_to_jpg_action;
        n_msi->enable     = 1;
        goto end;
    }
err_end:

    if (n_msi_priv)
    {
        if (n_msi_priv->encode_msi)
        {
            msi_destroy(n_msi_priv->encode_msi);
            n_msi_priv->encode_msi = NULL;
        }
        STREAM_FREE(n_msi_priv);
    }
    if (n_msi)
    {
        msi_destroy(n_msi);
        n_msi = NULL;
    }
end:
    return n_msi;
}
