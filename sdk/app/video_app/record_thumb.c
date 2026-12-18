/********************************************************************
 * 录卡缩略图统一模块
 * 原理:app_init时每路录卡调用一次record_thumb_msi_init预建链路(常驻),
 * 录像开始时录卡调用record_thumb_create传入缩略图文件名并启动接收,
 * 收到一帧数据自动编码成指定分辨率的jpg,通过R_FILE_MSI保存后关闭接收。
 *
 * 数据类型通过cfg->in_type在初始化时区分:
 *   RECORD_THUMB_IN_YUV:初始化yuv_to_jpg_msi编码链;输入输出分辨率
 *     不一致时才预建scale2_yuv拉伸路由(<msi_name>_s2,收到数据后才使能),
 *     分辨率一致则直接送编码;
 *   RECORD_THUMB_IN_JPG:初始化jpg_to_jpg_msi解码重编码链(which_jpg选JPG0/1)。
 *
 * 通道不使用全局链表管理:直接msi_new,若重名(非新建)则销毁旧实例重建,
 * record_thumb_create通过msi框架按名字索引通道。
 * 多路录卡:每路调用一次record_thumb_msi_init,msi_name必须唯一。
 ******************************************************************* */
#include "basic_include.h"
#include "lib/multimedia/msi.h"
#include "stream_define.h"
#include "stream_frame.h"
#include "video_msi.h"
#include "video_app/file_thumb.h"
#include "scale_msi/scale3_normal_msi.h"
#include "lib/video/dvp/jpeg/jpg.h"
#include "gen420_hardware_msi.h"
#include "lib/heap/av_heap.h"
#include "lib/heap/av_psram_heap.h"
#include "app/video_app/record_thumb.h"

// 结构体申请空间函数
#define STREAM_LIBC_MALLOC av_psram_malloc
#define STREAM_LIBC_ZALLOC av_psram_zalloc
#define STREAM_LIBC_FREE   av_psram_free

extern struct msi *jpg_to_jpg_msi(const char *msi_name, uint8_t which_jpg, uint16_t w, uint16_t h, uint8_t force_type);
extern struct msi *gen420_jpg_msi_init(const char *msi_name, uint8_t which_jpg, uint8_t recv_type, uint8_t lock_value, uint8_t queue_value, uint16_t *filter_type, gen420_filter_fn fn);

struct record_thumb_s
{
    struct msi            *msi;             // 本路主msi,接收数据并分流
    struct msi            *yuv_enc_msi;     // yuv_to_jpg编码msi(仅YUV输入)
    struct msi            *jpg_enc_msi;     // jpg_to_jpg重编码msi(仅JPG输入)
    struct msi            *route_msi;       // scale2拉伸路由msi(仅YUV输入且分辨率不一致)
    char                   route_name[40];  // 路由msi名字,每路缩略图唯一,必须放在堆上(msi框架只保存name指针,栈缓冲会失效)
    uint32_t               magic;
    char                   enc_name[40];    // 编码msi名字,必须放在堆上(msi框架只保存name指针,栈缓冲会失效)
    char                   thumb_name[64];
    uint8_t                busy;            // 正在接收生成缩略图
    uint8_t                yuv_started;     // 已触发过yuv编码,防止重复触发
    struct record_thumb    cfg;
};

// 过滤类型,因为缩略图的stype一定大于FSYPTE_INVALID
static uint8_t filter(void *f, uint8_t recv_type)
{
    struct framebuff *fb  = (struct framebuff *) f;
    uint8_t           res = 1;

    if (fb->mtype == F_JPG && fb->stype == recv_type)
    {
        res = 0;
    }

    return res;
}

// 请求模式:向input_name(如S_PREVIEW_SCALE3)发F_YUV_CMD请求一帧out_w*out_h的yuv
// scale3产出fb的priv->yuv_arg.type为YUV_ARG_TAKEPHOTO,用于与常规预览帧区分
static void record_thumb_request_frame(struct record_thumb_s *thumb)
{
    struct msi               *src_msi  = NULL;
    struct framebuff         *fb       = NULL;
    struct scale3_fb_input_s *fb_input = NULL;
    uint32_t                  fb_size  = 0;

    src_msi = msi_find(thumb->cfg.input_name, 1);
    if (!src_msi)
    {
        os_printf(KERN_ERR "%s %s not found\n", __FUNCTION__, thumb->cfg.input_name);
        return;
    }
    fb_size = sizeof(struct scale3_fb_input_s) + sizeof(struct scale3_fb_data_s);
    fb      = fb_alloc(NULL, fb_size, F_YUV_CMD << 8 | FSTYPE_NONE, thumb->msi);
    if (!fb)
    {
        os_printf(KERN_ERR "%s fb_alloc fail\n", __FUNCTION__);
        msi_put(src_msi);
        return;
    }
    os_memset(fb->data, 0, fb_size);
    fb_input                  = (struct scale3_fb_input_s *) fb->data;
    fb_input->force_type      = YUV_ARG_TAKEPHOTO;
    fb_input->count           = 1;
    fb_input->cmd             = (struct scale3_fb_data_s *) (fb_input + 1);
    fb_input->cmd->w          = thumb->cfg.in_w;
    fb_input->cmd->h          = thumb->cfg.in_h;
    fb_input->cmd->forward_en = 0;
    fb_input->cmd->seq        = 0;
    if (msi_recv_fb(src_msi, fb) != RET_OK)
    {
        os_printf(KERN_ERR "%s msi_recv_fb fail\n", __FUNCTION__);
    }
    msi_delete_fb(NULL, fb);
    msi_put(src_msi);
}

// 关闭接收:收到一帧(编码保存完成)后调用
static void record_thumb_stop(struct record_thumb_s *thumb)
{
    if (thumb->route_msi)
    {
        msi_do_cmd(thumb->route_msi, MSI_CMD_SCALE2, MSI_SCALE2_SET_ENABLE, 0);
    }
    // 关闭输入源接收(请求模式收到一帧后已解绑,这里兜底)
    if (thumb->cfg.request_en)
    {
        msi_del_output(NULL, thumb->cfg.input_name, thumb->msi->name);
    }
    thumb->msi->enable  = 0;
    thumb->busy         = 0;
    thumb->yuv_started  = 0;
}

// 将编码完成的jpg通过R_FILE_MSI保存,文件名由thumb_name生成
static void record_thumb_save(struct record_thumb_s *thumb, struct framebuff *fb)
{
    char               path[64];
    struct framebuff  *send_fb = NULL;
    struct file_msg_s *file_msg = NULL;

    gen_thumb_path(thumb->thumb_name, path, sizeof(path));
    send_fb = fb_clone(fb, F_FILE_T << 8 | fb->stype, thumb->msi);
    if (!send_fb)
    {
        os_printf(KERN_ERR "%s fb_clone fail\n", __FUNCTION__);
        return;
    }
    file_msg = (struct file_msg_s *) STREAM_LIBC_ZALLOC(sizeof(struct file_msg_s));
    if (!file_msg)
    {
        msi_delete_fb(NULL, send_fb);
        os_printf(KERN_ERR "%s file_msg alloc fail\n", __FUNCTION__);
        return;
    }
    os_memcpy(file_msg->path, path, strlen(path) + 1);
    file_msg->ishid = 1;
    send_fb->priv   = (void *) file_msg;
    msi_output_fb(thumb->msi, send_fb);
}

static int32_t record_thumb_action(struct msi *msi, uint32_t cmd_id, uint32_t param1, uint32_t param2)
{
    int32_t                ret   = RET_OK;
    struct record_thumb_s *thumb = (struct record_thumb_s *) msi->priv;
    switch (cmd_id)
    {
        case MSI_CMD_POST_DESTROY:
        {
            if (thumb && thumb->route_msi)
            {
                msi_del_output(NULL, thumb->cfg.input_name, thumb->route_name);
                msi_destroy(thumb->route_msi);
            }
            STREAM_LIBC_FREE(thumb);
            msi->priv = NULL;
        }
        break;

        case MSI_CMD_FREE_FB:
        {
            struct framebuff *fb = (struct framebuff *) param1;
            // file_msg由内部管理,保存完成后释放
            if (fb && fb->mtype == F_FILE_T && fb->priv)
            {
                STREAM_LIBC_FREE(fb->priv);
                fb->priv = NULL;
            }
        }
        break;

        case MSI_CMD_TRANS_FB:
        {
            struct framebuff *fb = (struct framebuff *) param1;
            if (!fb || !thumb)
            {
                ret = RET_ERR;
                break;
            }
            if (fb->mtype == F_JPG)
            {
                if (fb->stype == FSTYPE_MJPG_THUMB && thumb->busy)
                {
                    // 本路编码完成的缩略图,保存后关闭接收
                    record_thumb_save(thumb, fb);
                    record_thumb_stop(thumb);
                }
                else if (thumb->jpg_enc_msi && thumb->busy)
                {
                    msi_recv_fb(thumb->jpg_enc_msi, fb);
                }
            }
            else if (fb->mtype == F_YUV && thumb->yuv_enc_msi && thumb->busy && !thumb->yuv_started)
            {
                // 请求模式下,只接受向scale3请求产出的帧(priv type为YUV_ARG_TAKEPHOTO),忽略常规预览帧
                struct takephoto_yuv_arg_s *arg = (struct takephoto_yuv_arg_s *) fb->priv;
                if ((thumb->cfg.srcID && fb->srcID != thumb->cfg.srcID) || (thumb->cfg.filter && fb->stype != thumb->cfg.filter))
                {
                    // srcID或stype不匹配,忽略
                    os_printf("%s %d\r\n", msi->name, __LINE__);
                }
                else if (thumb->cfg.request_en && (!arg || arg->yuv_arg.type != YUV_ARG_TAKEPHOTO))
                {
                    // 不是请求产出的帧,忽略
                    os_printf("%s %d\r\n", msi->name, __LINE__);
                }
                else
                {
                    thumb->yuv_started = 1;
                    // 收到一帧后立即关闭输入源,后续预览帧不再接收
                    // 注意:编码完成的jpg仍由本通道接收保存,所以enable要等保存完成(record_thumb_stop)才能关闭
                    if (thumb->cfg.request_en)
                    {
                        msi_del_output(NULL, thumb->cfg.input_name, msi->name);
                    }
                    if (thumb->route_msi)
                    {
                        // 输入输出分辨率不一致,启用路由拉伸到目标分辨率
                        msi_do_cmd(thumb->route_msi, MSI_CMD_SCALE2, MSI_SCALE2_SET_ENABLE, 1);
                    }
                    else
                    {
                        // 分辨率一致,直接送编码
                        struct framebuff *clone = fb_clone(fb, fb->mtype << 8 | fb->stype, msi);
                        if (clone)
                        {
                            msi_recv_fb(thumb->yuv_enc_msi, clone);
                            msi_delete_fb(NULL, clone);
                        }
                    }
                }
            }
            ret = RET_OK + 1;
        }
        break;

        default:
        break;
    }
    return ret;
}

// 录卡缩略图通道初始化,app_init时每路录卡调用一次,常驻不销毁
// 直接msi_new,若重名(非新建)则销毁旧实例后重建
void record_thumb_msi_init(struct record_thumb *thumb_cfg)
{
    uint8_t                isnew  = 0;
    struct msi            *m      = NULL;
    struct record_thumb_s *thumb  = NULL;

    if (!thumb_cfg || !thumb_cfg->msi_name || !thumb_cfg->input_name || !thumb_cfg->out_w || !thumb_cfg->out_h)
    {
        os_printf(KERN_ERR "%s cfg err\n", __FUNCTION__);
        return;
    }

    if (thumb_cfg->in_type != F_YUV && thumb_cfg->in_type != F_JPG)
    {
        os_printf(KERN_ERR "%s in_type %d err\n", __FUNCTION__, thumb_cfg->in_type);
        return;
    }

    m = msi_new(thumb_cfg->msi_name, 2, &isnew);
    if (m && !isnew)
    {
        // 重名,销毁旧实例后重建
        msi_destroy(m);
        m = msi_new(thumb_cfg->msi_name, 2, &isnew);
    }
    if (!m || !isnew)
    {
        if (m)
        {
            msi_destroy(m);
        }
        os_printf(KERN_ERR "%s %s new fail\n", __FUNCTION__, thumb_cfg->msi_name);
        return;
    }
    thumb = (struct record_thumb_s *) STREAM_LIBC_ZALLOC(sizeof(struct record_thumb_s));
    if (!thumb)
    {
        msi_destroy(m);
        os_printf(KERN_ERR "%s alloc fail\n", __FUNCTION__);
        return;
    }
    thumb->msi = m;
    m->priv    = (void *) thumb;
    os_memcpy(&thumb->cfg, thumb_cfg, sizeof(struct record_thumb));
    // 生成magic
    do
    {
        thumb->magic = os_jiffies();
        thumb->magic ^= (uint32_t) thumb;
    } while (!thumb->magic);

    if (thumb_cfg->in_type == F_YUV)
    {
        os_sprintf(thumb->enc_name, "%s_y", thumb_cfg->msi_name);
        os_printf("name: %s\r\n", thumb->enc_name);
        thumb->yuv_enc_msi = gen420_jpg_msi_init(thumb->enc_name, thumb_cfg->which_jpg, FSTYPE_MJPG_THUMB, JPG_LOCK_GEN420_COMMON, thumb_cfg->gen420_queue, NULL, filter);
        if (!thumb->yuv_enc_msi)
        {
            goto err_end;
        }
        msi_do_cmd(thumb->yuv_enc_msi, MSI_CMD_JPG_RECODE, MSI_JPG_RECODE_FORCE_TYPE, FSTYPE_MJPG_THUMB);
        if (msi_add_output(thumb->yuv_enc_msi, NULL, m->name) != RET_OK)
        {
            goto err_end;
        }
        // 输入输出分辨率不一致时,预建scale2拉伸路由,收到数据后才使能
        if (thumb_cfg->in_w != thumb_cfg->out_w || thumb_cfg->in_h != thumb_cfg->out_h)
        {
            // 路由名由缩略图通道名派生,每路缩略图唯一,避免多路录卡共用同名路由
            os_sprintf(thumb->route_name, "%s_s2", thumb_cfg->msi_name);
            thumb->route_msi = scale2_yuv_msi_init(thumb->route_name, thumb_cfg->filter, thumb_cfg->out_w, thumb_cfg->out_h, 0, 0);
            if (thumb->route_msi)
            {
                // 绑定输入源
                if (msi_add_output(NULL, thumb_cfg->input_name, thumb->route_name) != RET_OK)
                {
                    os_printf(KERN_ERR "%s %s bind %s fail\n", __FUNCTION__, thumb->route_name, thumb_cfg->input_name);
                    msi_destroy(thumb->route_msi);
                    thumb->route_msi = NULL;
                }
                else
                {
                    // 拉伸后送编码
                    if (msi_add_output(thumb->route_msi, NULL, thumb->yuv_enc_msi->name) != RET_OK)
                    {
                        os_printf(KERN_ERR "%s %s bind %s fail\n", __FUNCTION__, thumb->route_name, thumb->enc_name);
                        msi_del_output(NULL, thumb_cfg->input_name, thumb->route_name);
                        msi_destroy(thumb->route_msi);
                        thumb->route_msi = NULL;
                    }
                    else
                    {
                        // 待命,收到数据后才使能
                        msi_do_cmd(thumb->route_msi, MSI_CMD_SCALE2, MSI_SCALE2_SET_ENABLE, 0);
                    }
                }
                if (!thumb->route_msi)
                {
                    os_printf(KERN_ERR "%s %s init fail\n", __FUNCTION__, thumb->route_name);
                }
            }
            else
            {
                os_printf(KERN_ERR "%s %s init fail\n", __FUNCTION__, thumb->route_name);
            }
        }
    }
    else if (thumb_cfg->in_type == F_JPG)
    {
        os_sprintf(thumb->enc_name, "%s_j", thumb_cfg->msi_name);
        thumb->jpg_enc_msi = jpg_to_jpg_msi(thumb->enc_name, thumb_cfg->which_jpg, thumb_cfg->out_w, thumb_cfg->out_h, FSTYPE_MJPG_THUMB);
        if (!thumb->jpg_enc_msi || msi_add_output(thumb->jpg_enc_msi, NULL, m->name) != RET_OK)
        {
            goto err_end;
        }
    }

    // 输入源绑定到本路主msi
    if (msi_add_output(NULL, thumb_cfg->input_name, m->name) != RET_OK)
    {
        os_printf(KERN_ERR "%s bind %s fail\n", __FUNCTION__, thumb_cfg->input_name);
    }
    // 编码完成的缩略图通过R_FILE_MSI保存
    if (msi_add_output(m, NULL, R_FILE_MSI) != RET_OK)
    {
        goto err_end;
    }
    m->action = record_thumb_action;
    m->enable = 0;
    os_printf(KERN_INFO "%s %s ok, route:%s\n", __FUNCTION__, thumb_cfg->msi_name, thumb->route_msi ? thumb->route_name : "none");
    return;

err_end:
    os_printf(KERN_ERR "%s %s init fail\n", __FUNCTION__, thumb_cfg->msi_name);
    if (thumb->route_msi)
    {
        msi_del_output(NULL, thumb_cfg->input_name, thumb->route_name);
        msi_destroy(thumb->route_msi);
    }
    if (thumb->yuv_enc_msi)
    {
        msi_destroy(thumb->yuv_enc_msi);
    }
    if (thumb->jpg_enc_msi)
    {
        msi_destroy(thumb->jpg_enc_msi);
    }
    msi_destroy(m);
    STREAM_LIBC_FREE(thumb);
}

// 录像开始时由录卡调用,传入缩略图文件名并启动接收,收到一帧数据后自动关闭
int32_t record_thumb_create(const char *msi_name, const char *thumb_name)
{
    struct msi            *m     = NULL;
    struct record_thumb_s *thumb = NULL;
    int32_t                ret   = RET_ERR;
    if (!msi_name || !thumb_name)
    {
        os_printf(KERN_ERR "%s arg err\n", __FUNCTION__);
        return RET_ERR;
    }
    m = msi_find(msi_name, 1);
    if (!m)
    {
        os_printf(KERN_ERR "%s %s not found\n", __FUNCTION__, msi_name);
        return RET_ERR;
    }
    thumb = (struct record_thumb_s *) m->priv;
    do
    {
        if (!thumb)
        {
            os_printf(KERN_ERR "%s %s priv err\n", __FUNCTION__, msi_name);
            break;
        }
        if (thumb->busy)
        {
            os_printf(KERN_ERR "%s %s busy, reset\n", __FUNCTION__, msi_name);
            record_thumb_stop(thumb);
        }
        if (os_strlen(thumb_name) >= sizeof(thumb->thumb_name))
        {
            os_printf(KERN_ERR "%s name too long\n", __FUNCTION__);
            break;
        }
        os_memcpy(thumb->thumb_name, thumb_name, os_strlen(thumb_name) + 1);
        thumb->busy        = 1;
        thumb->yuv_started = 0;
        // 重新绑定输入源(收到一帧后已解绑,msi_bind重复绑定是安全的)
        if (thumb->cfg.request_en)
        {
            if (msi_add_output(NULL, thumb->cfg.input_name, m->name) != RET_OK)
            {
                os_printf(KERN_ERR "%s bind %s fail\n", __FUNCTION__, thumb->cfg.input_name);
            }
        }
        thumb->msi->enable = 1;
        // 请求模式:主动向input_name请求一帧指定分辨率的yuv
        if (thumb->cfg.in_type == F_YUV && thumb->cfg.request_en)
        {
            record_thumb_request_frame(thumb);
        }
        ret = RET_OK;
    } while (0);
    msi_put(m);
    return ret;
}
