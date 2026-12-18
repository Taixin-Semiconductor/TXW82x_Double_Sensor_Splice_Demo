
#ifndef __VIDEO_MSI_H_
#define __VIDEO_MSI_H_

#include "basic_include.h"

// 录卡缩略图通道配置,每路录卡一个,msi_name必须唯一
struct record_thumb
{
    const char *msi_name;    // 本路缩略图通道名,录卡通过record_thumb_create按它索引
    const char *input_name;  // 数据来源msi名
    uint8_t     in_type;     // 输入数据类型 enum record_thumb_in_type
    uint16_t    srcID;       // yuv数据srcID过滤
    uint16_t    filter;      // yuv数据stype过滤
    uint16_t    in_w;        // 输入分辨率
    uint16_t    in_h;
    uint16_t    out_w;       // 缩略图输出分辨率
    uint16_t    out_h;
    uint8_t     which_jpg;   // jpg输入时选择JPG0/JPG1
    uint8_t     request_en;  // YUV输入时1:录像时向input_name发F_YUV_CMD请求单帧(如S_PREVIEW_SCALE3),0:被动接收input_name的yuv流
    uint8_t     gen420_queue; // gen420硬件队列id(enum GEN420_QUEUE_ENUM),每路必须不同,冲突时后注册的帧会被丢弃
};
void record_thumb_msi_init(struct record_thumb *thumb_cfg);
int32_t record_thumb_create(const char *msi_name, const char *thumb_name);

#endif //__VIDEO_MSI_H_