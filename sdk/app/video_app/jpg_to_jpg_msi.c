/********************************************************************
这个模块主要是实现jpg进来,然后jpg输出,一般用于缩略图的生成
原理:原图mjpg->解码->yuv->编码->jpg
******************************************************************* */
#include "basic_include.h"
#include "lib/multimedia/msi.h"
#include "lib/fs/fatfs/osal_file.h"
#include "stream_define.h"
#include "video_app/file_thumb.h"
#include "user_work/user_work.h"
#include "lib/heap/av_heap.h"
#include "lib/heap/av_psram_heap.h"
#include "video_msi.h"
#include "video_app/file_common_api.h"

// 结构体申请空间函数
#define STREAM_LIBC_MALLOC av_psram_malloc
#define STREAM_LIBC_FREE   av_psram_free
#define STREAM_LIBC_ZALLOC av_psram_zalloc

extern struct msi *yuv_to_jpg_msi(const char *name, uint8_t is_scale, uint8_t which_jpg, uint8_t force_type, uint32_t magic);

struct jpg_to_jpg_s
{
    uint32_t    check;
    struct msi *msi;
    struct msi *yuv_to_jpg_msi;
    struct msi *decode_msi;
    struct msi *decode_msg_msi;
    uint32_t    magic;
    char        yuv_to_jpg_msi_name[32];
    char        decode_msg_msi_name[32];
    uint16_t    w;
    uint16_t    h;
    uint8_t     force_type;
    uint8_t     datatag;
};

static int jpg_to_jpg_action(struct msi *msi, uint32 cmd_id, uint32 param1, uint32 param2)
{
    struct jpg_to_jpg_s *jpg_to_jpg = (struct jpg_to_jpg_s *) msi->priv;
    int                  ret        = RET_OK;
    switch (cmd_id)
    {
        case MSI_CMD_POST_DESTROY:
        {
            STREAM_LIBC_FREE(jpg_to_jpg);
        }
        break;
        case MSI_CMD_PRE_DESTROY:
        {
            msi_destroy(jpg_to_jpg->yuv_to_jpg_msi);
            msi_destroy(jpg_to_jpg->decode_msi);
            msi_destroy(jpg_to_jpg->decode_msg_msi);
            break;
        }
        // 如果是对应是产生的jpg,则直接转发
        case MSI_CMD_TRANS_FB:
        {
            struct framebuff *fb = (struct framebuff *) param1;
            os_printf("mtype:%d\tstype:%d\tjpg_to_jpg->force_type:%d\tdata_tag:%d\n", fb->mtype, fb->stype, jpg_to_jpg->force_type, fb->datatag);
            // 缩略图,则直接输出
            if (fb->mtype == F_JPG && fb->stype == jpg_to_jpg->force_type)
            {
                fb_get(fb);
                msi_output_fb(msi, fb);
                ret = RET_OK + 1;
            }
            // 其他mjpeg图片,则代表需要重编码,所以直接给到decode_msg_msi
            else if (fb->mtype == F_JPG)
            {
                msi_recv_fb(jpg_to_jpg->decode_msg_msi, fb);
            }
            else
            {
                ret = RET_OK + 1;
            }
        }
        break;
        default:
            break;
    }
    return ret;
}

// 拍照数据流初始化,特定命名的规则,只要将jpg图片给到这里,自动保存jpg图片和thumb图片
// 这里是将jpg图片解码,然后重新编码为thumb图片(一般是缩小使用)
struct msi *jpg_to_jpg_msi(const char *msi_name, uint8_t which_jpg, uint16_t w, uint16_t h, uint8_t force_type)
{
    uint8_t              isnew      = 0;
    struct msi          *m          = msi_new(msi_name, 0, &isnew);
    struct jpg_to_jpg_s *jpg_to_jpg = NULL;
    struct msi          *y_to_j_msi = NULL;
    if (m && isnew)
    {
        jpg_to_jpg = (struct jpg_to_jpg_s *) STREAM_LIBC_ZALLOC(sizeof(struct jpg_to_jpg_s));
        if (!jpg_to_jpg)
        {
            goto err_end;
        }
        jpg_to_jpg->msi        = m;
        jpg_to_jpg->w          = w;
        jpg_to_jpg->h          = h;
        jpg_to_jpg->force_type = force_type;
        os_sprintf(jpg_to_jpg->yuv_to_jpg_msi_name, "%s_y", msi_name);
        y_to_j_msi = yuv_to_jpg_msi(jpg_to_jpg->yuv_to_jpg_msi_name, 0, which_jpg, force_type, 0);
        if (!y_to_j_msi)
        {
            goto err_end;
        }
        m->priv = (void *) jpg_to_jpg;

        // 编码的jpg给到当前的msi,当前msi转发出去
        msi_add_output(y_to_j_msi, NULL, m->name);

        // 以下解码数据流创建默认会成功,yuv给y_to_j_msi去编码
        jpg_to_jpg->decode_msi = jpg_decode_msi(S_JPG_DECODE);
        if (jpg_to_jpg->decode_msi)
        {
            msi_add_output(jpg_to_jpg->decode_msi, NULL, y_to_j_msi->name);
        }
        os_sprintf(jpg_to_jpg->decode_msg_msi_name, "%s_d", msi_name);
        jpg_to_jpg->decode_msg_msi = jpg_decode_msg_msi(jpg_to_jpg->decode_msg_msi_name, w, h, w, h, 0);
        if (jpg_to_jpg->decode_msg_msi)
        {
            do
            {
                jpg_to_jpg->magic = os_jiffies();
                jpg_to_jpg->magic ^= (uint32_t) jpg_to_jpg->decode_msg_msi;
            } while (!jpg_to_jpg->magic);
            msi_do_cmd(jpg_to_jpg->decode_msg_msi, MSI_CMD_DECODE_JPEG_MSG, MSI_JPEG_DECODE_MAGIC, jpg_to_jpg->magic);
            msi_add_output(jpg_to_jpg->decode_msg_msi, NULL, jpg_to_jpg->decode_msi->name);
        }
        m->action = jpg_to_jpg_action;
        m->enable = 1;
        goto end;
    }

err_end:
    if (m)
    {
        msi_destroy(m);
        m = NULL;
    }
    if (jpg_to_jpg)
    {
        STREAM_LIBC_FREE(jpg_to_jpg);
        jpg_to_jpg = NULL;
    }
end:
    return m;
}