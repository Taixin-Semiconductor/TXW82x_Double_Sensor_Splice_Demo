#include "basic_include.h"
#include "lib/multimedia/msi.h"
#include "stream_frame.h"
#include "scale3_normal_msi.h"

struct msi *mp4_thumb_msi_init(const char *filename, uint8_t srcID, uint8_t filter)
{
    (void) srcID;
    (void) filter;
    struct framebuff         *fb       = NULL;
    struct scale3_fb_input_s *fb_input = NULL;
    uint32_t                  fb_size  = 0;

    struct msi *yuv_msi    = msi_find(R_YUV_THUMB, 1);
    struct msi *scale3_msi = msi_find(S_PREVIEW_SCALE3, 1);

    if (!yuv_msi || !scale3_msi)
    {
        if (yuv_msi)
        {
            msi_put(yuv_msi);
        }
        if (scale3_msi)
        {
            msi_put(scale3_msi);
        }
        return NULL;
    }

    msi_do_cmd(yuv_msi, MSI_CMD_YUV_THUMB, 0, (uint32_t)filename);

    fb_size = sizeof(struct scale3_fb_input_s) + sizeof(struct scale3_fb_data_s);
    fb      = fb_alloc(NULL, fb_size, F_YUV_CMD << 8 | FSTYPE_NONE, yuv_msi);
    if (!fb)
    {
        os_printf(KERN_ERR "%s fb_alloc failed\r\n", __FUNCTION__);
        msi_put(yuv_msi);
        msi_put(scale3_msi);
        return NULL;
    }

    os_memset(fb->data, 0, fb_size);
    fb_input                  = (struct scale3_fb_input_s *) fb->data;
    fb_input->force_type      = YUV_ARG_TAKEPHOTO;
    fb_input->count           = 1;
    fb_input->cmd             = (struct scale3_fb_data_s *) (fb_input + 1);
    fb_input->cmd->w          = 320;
#if MP4_THUMB_SPLICE_EN
    fb_input->cmd->h          = 360;
#else
    fb_input->cmd->h          = 180;
#endif
    fb_input->cmd->forward_en = 0;
    fb_input->cmd->seq        = 0;

    if (msi_recv_fb(scale3_msi, fb) != RET_OK)
    {
        os_printf(KERN_ERR "%s msi_recv_fb failed\r\n", __FUNCTION__);
        msi_delete_fb(NULL, fb);
        msi_put(yuv_msi);
        msi_put(scale3_msi);
        return NULL;
    }

    msi_delete_fb(NULL, fb);
    msi_put(yuv_msi);
    msi_put(scale3_msi);

    return NULL;
}
