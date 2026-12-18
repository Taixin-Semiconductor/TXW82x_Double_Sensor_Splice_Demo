#ifndef __YUV_TO_YUV_MSI_H__
#define __YUV_TO_YUV_MSI_H__

#include "basic_include.h"
#include "lib/multimedia/msi.h"
#include "lib/scale/scale_dev.h"

#define YUV_TO_YUV_PRIORITY_DEFAULT 128

struct yuv_to_yuv_route_cfg {
    struct msi *output_msi;
    const char *output_name;
    const char *filter_input_name;

    uint16_t filter_stype;
    uint8_t  filter_src_id;
    uint16_t filter_w;
    uint16_t filter_h;
    uint32_t filter_magic;

    uint16_t output_w;
    uint16_t output_h;
    uint8_t  output_stype;
    uint16_t output_x;
    uint16_t output_y;

    uint16_t crop_x;
    uint16_t crop_y;
    uint16_t crop_w;
    uint16_t crop_h;
    uint8_t  loc_mode;

    uint8_t  priority;
    uint8_t  enable;
};

struct msi *yuv_to_yuv_msi_init(const char *name, const char *input_name, uint16_t queue_depth);
int32_t yuv_to_yuv_msi_register(struct msi *route_msi, const struct yuv_to_yuv_route_cfg *cfg);
int32_t yuv_to_yuv_msi_unregister(struct msi *route_msi, int32_t route_handle);
int32_t yuv_to_yuv_msi_set_enable(struct msi *route_msi, int32_t route_handle, uint8_t enable);

#endif
