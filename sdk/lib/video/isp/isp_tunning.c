#include "basic_include.h"
#include "hal/isp_tunning.h"
#include "hal/isp.h"
#include "hal/dual_org.h"
#include "lib/multimedia/framebuff.h"
#include "lib/multimedia/msi.h"
#include "lib/video/dvp/jpeg/jpg.h"
#include "app_iic/app_iic.h"
#include "hal/vpp.h"
#include "lib/video/vpp/vpp_dev.h"
#include "isp_net_server.h"

#if ISP_TUNNING_EN

#define ISP_TUNNING_CMD_DUMP_EN 0



struct isp_tunnning_dev *isp_tunning = NULL;

static rt_ssize_t isp_tunning_write(struct isp_tunnning_dev *p_dev,
                                     const void *buffer, uint32 size)
{
    if (!p_dev || !p_dev->write_handle || !buffer || !size)
        return -1;
    return p_dev->write_handle(p_dev->device, 0, buffer, size);
}

int isp_tunning_net_dispatch(const uint8 *request, uint32 request_len,
                             rt_device_t device,
                             rt_ssize_t (*write_handle)(rt_device_t dev,
                                                        rt_off_t pos,
                                                        const void *buffer,
                                                        rt_size_t size))
{
    uint32 payload_len;
    if (!isp_tunning || !request || request_len < 10)
        return -1;
    payload_len = ((uint32)request[6] | ((uint32)request[7] << 8)) << 2;
    if (request[0] != (uint8)(isp_tunning->tunning_head & 0xff) ||
        request[1] != (uint8)(isp_tunning->tunning_head >> 8) ||
        payload_len + 10 != request_len ||
        hw_crc(CRC_TYPE_CRC16_MODBUS, (void *)request, 8 + payload_len) !=
            ((uint16)request[8 + payload_len] |
             ((uint16)request[9 + payload_len] << 8)))
        return -1;

    /* Serialize TCP requests with USB requests and wait until the worker has
     * finished sending the complete response/data stream. */
    os_sema_down(&isp_tunning->cmd_idle, -1);
    isp_tunning->transport = ISP_TRANSPORT_NET;
    isp_tunning->write_handle = write_handle;
    isp_tunning->device = device;
    isp_tunning->cmd_num = (uint16)request[2] | ((uint16)request[3] << 8);
    isp_tunning->cmd_size = (uint16)payload_len;
    isp_tunning->cmd_channel = (uint16)request[4] | ((uint16)request[5] << 8);
    isp_tunning->p_data = (uint32 *)isp_tunning_data_malloc(payload_len);
    if (payload_len && !isp_tunning->p_data) {
        os_sema_up(&isp_tunning->cmd_idle);
        return -1;
    }
    if (payload_len)
        os_memcpy(isp_tunning->p_data, request + 8, payload_len);
    os_sema_up(&isp_tunning->usb_cmd_sema);
    os_sema_down(&isp_tunning->net_cmd_done, -1);
    return 0;
}
void isp_tunning_response(struct isp_tunnning_dev *p_dev, uint16 ret_val)
{
    uint16 crc_val   = 0;
    os_memset(p_dev->response, 0, 8);
    p_dev->response[0] = p_dev->tunning_head;
    p_dev->response[1] = p_dev->cmd_num;
    p_dev->response[2] = ret_val;    
    crc_val = hw_crc(CRC_TYPE_CRC16_MODBUS, (void *)p_dev->response, 6);
    p_dev->response[3] = crc_val;    
    p_dev->response[5] = 0x0a;    
    isp_tunning_write(p_dev, p_dev->response, sizeof(p_dev->response));
}

void isp_tunning_message_head(struct isp_tunnning_dev *p_dev, uint32 data_addr, uint32 data_len)
{
    p_dev->message_head[0] = p_dev->tunning_head;
    p_dev->message_head[1] = p_dev->cmd_num;
    p_dev->message_head[2] = (data_len >>  0) & 0xffff;
    p_dev->message_head[3] = (data_len >> 16) & 0xffff;
    p_dev->message_head[4] = hw_crc(CRC_TYPE_CRC16_MODBUS, (void *)data_addr, data_len);
    p_dev->message_head[5] = hw_crc(CRC_TYPE_CRC16_MODBUS, (void *)p_dev->message_head, TUNNING_PACKAGE_INFO_SIZE - 2 - 4);
    p_dev->message_head[6] = 0x00;
    p_dev->message_head[7] = 0x0a;
    p_dev->write_handle(p_dev->device, 0, (void *)p_dev->message_head, TUNNING_PACKAGE_INFO_SIZE);
}

uint32 isp_tunning_get_img(struct isp_tunnning_dev *p_dev)
{
    uint32           ret_val        = TUNNING_ERR_CODE_RIGHT;
    uint32           flen           = 0;
    uint32           offset         = 0;
    uint8            *img_addr      = NULL;
    struct framebuff *get_f         = NULL;
    uint8            get_max        = 10;
    uint8            get_idx        = 0;
	uint8 		     first_packet   = 0;
    while((++get_idx) <= get_max)
    {
__retry:
        get_f = msi_get_fb(p_dev->v_msi, 100);
        if (get_f)
        {
            if (abs(get_f->time - os_jiffies()) > 100)
            {
                msi_delete_fb(NULL, get_f);
                get_f = NULL;
                goto __retry;
            }
            
            flen = get_f->len;
            img_addr = get_f->data;
            p_dev->write_data.addr = os_zalloc(TUNNING_PACKET_SIZE+4);
            if (p_dev->write_data.addr)
            {
				// os_printf("%s %d addr : %08x\r\n", __func__, __LINE__, (uint32)p_dev->write_data.addr);

                isp_tunning_message_head(p_dev, (uint32)img_addr, flen);
				p_dev->write_data.addr[TUNNING_PACKET_SIZE+0] = 0x00;
				p_dev->write_data.addr[TUNNING_PACKET_SIZE+1] = 0x00;
				p_dev->write_data.addr[TUNNING_PACKET_SIZE+2] = 0x0d;
                p_dev->write_data.addr[TUNNING_PACKET_SIZE+3] = 0x0a;
                while (flen)
                {
                    offset = (flen > TUNNING_PACKET_SIZE) ? (TUNNING_PACKET_SIZE) : (flen);
                    hw_memcpy((void *)p_dev->write_data.addr, img_addr, offset);
                    img_addr += offset;
                    flen     -= offset;
					if (offset < TUNNING_PACKET_SIZE)
					{
						p_dev->write_data.addr[offset+0] = 0x00;
						p_dev->write_data.addr[offset+1] = 0x00;
						p_dev->write_data.addr[offset+2] = 0x0d;
						p_dev->write_data.addr[offset+3] = 0x0a;
					}
                    p_dev->write_handle(p_dev->device, 0, (void *)p_dev->write_data.addr, offset+4);
					if (first_packet == 0) {
						os_sleep_ms(10);
						first_packet = 1;
					}else {
						os_sleep_ms(1);
					}
                }
                os_free(p_dev->write_data.addr);
            } else {
                ret_val = TUNNING_ERR_CODE_MALLOC_ERR;
                os_printf("%s %d malloc size : %d err\r\n", __func__, __LINE__,  TUNNING_PACKET_SIZE);
                goto __err;
            }
            break;
        } 
    }
    if ((get_idx > get_max) && (get_f == NULL))
    {
        ret_val = TUNNING_ERR_CODE_GET_PARAM_ERR;
        os_printf("%s %d get frame err\r\n", __func__, __LINE__);
        goto __err;
    }
    goto __end;
__err:
    isp_tunning_response(p_dev, ret_val);
__end:
    if(get_f)
    {
        msi_delete_fb(NULL, get_f);
        p_dev->v_msi->enable = 0;
        while(1)
        {
            get_f = msi_get_fb(p_dev->v_msi, 0);
            if (get_f)
            {
                msi_delete_fb(NULL, get_f);
            } else {
                break;
            }
        }
        get_f = NULL;
    }
    return ret_val;
}

void isp_tunning_get_raw(struct isp_tunnning_dev *p_dev)
{
    uint32           ret_val        = TUNNING_ERR_CODE_RIGHT;
    uint32           flen           = 0;
    uint32           offset         = 0;
	uint8 		     first_packet   = 0;

    p_dev->backup_addr     = dual_save_cfg(p_dev->p_dual, p_dev->cmd_channel, (uint32)&flen);
    p_dev->write_data.size = TUNNING_PACKET_SIZE;
    p_dev->write_data.addr = os_zalloc(TUNNING_PACKET_SIZE+4);
    if (p_dev->write_data.addr)
    {
        // os_printf("%s %d addr : %08x src : %08x flen : %d\r\n", __func__, __LINE__, (uint32)p_dev->write_data.addr, p_dev->backup_addr, flen);
        while(!dual_save_status(p_dev->p_dual));
        sys_dcache_invalid_range((void *)p_dev->backup_addr, flen);
        isp_tunning_message_head(p_dev, p_dev->backup_addr, flen);
		p_dev->write_data.addr[TUNNING_PACKET_SIZE+0] = 0x00;
		p_dev->write_data.addr[TUNNING_PACKET_SIZE+1] = 0x00;
		p_dev->write_data.addr[TUNNING_PACKET_SIZE+2] = 0x0d;
        p_dev->write_data.addr[TUNNING_PACKET_SIZE+3] = 0x0a;
        while (flen)
        {
            // os_printf("%s %d flen : %d\r\n", __func__, __LINE__, flen);
            offset = (flen > TUNNING_PACKET_SIZE) ? (TUNNING_PACKET_SIZE) : (flen);
            hw_memcpy((void *)p_dev->write_data.addr, (void *)p_dev->backup_addr, offset);
            p_dev->backup_addr += offset;
            flen               -= offset;
            if (offset < TUNNING_PACKET_SIZE)
            {
                p_dev->write_data.addr[offset+0] = 0x00;
                p_dev->write_data.addr[offset+1] = 0x00;
                p_dev->write_data.addr[offset+2] = 0x0d;
                p_dev->write_data.addr[offset+3] = 0x0a;
            }
            p_dev->write_handle(p_dev->device, 0, (void *)p_dev->write_data.addr, offset+4);
			if (first_packet == 0) {
				os_sleep_ms(10);
				first_packet = 1;
			}else {
				os_sleep_ms(1);
			}
        }
		dual_recover_cfg(p_dev->p_dual);
        os_free(p_dev->write_data.addr);
    } else {
        os_printf("%s %d get package_size : %d err\r\n", __func__, __LINE__, TUNNING_PACKET_SIZE);
        ret_val = TUNNING_ERR_CODE_MALLOC_ERR;
        goto __err;
    }
    return;
    
__err:
    isp_tunning_response(p_dev, ret_val);
    return;
}

void isp_tunning_dump_data(struct isp_tunnning_dev *p_dev, uint32 data_addr, uint32 data_size)
{
    uint32 ret_val       = 0;
    uint32 flen          = data_size;
    uint32 first_packet  = 0;
	uint32 offset		 = 0;
    uint32 faddr         = data_addr;

    p_dev->write_data.addr = os_malloc(TUNNING_PACKET_SIZE + 4);
    if (p_dev->write_data.addr)
    {
        isp_tunning_message_head(p_dev, faddr, flen);
        p_dev->write_data.addr[TUNNING_PACKET_SIZE+0] = 0x00;
        p_dev->write_data.addr[TUNNING_PACKET_SIZE+1] = 0x00;
        p_dev->write_data.addr[TUNNING_PACKET_SIZE+2] = 0x0d;
        p_dev->write_data.addr[TUNNING_PACKET_SIZE+3] = 0x0a;
        while (flen)
        {
            offset = (flen > TUNNING_PACKET_SIZE) ? (TUNNING_PACKET_SIZE) : (flen);
            hw_memcpy((void *)p_dev->write_data.addr, (void *)faddr, offset);
            faddr += offset;
            flen  -= offset;
            if (offset < TUNNING_PACKET_SIZE)
            {
                p_dev->write_data.addr[offset+0] = 0x00;
                p_dev->write_data.addr[offset+1] = 0x00;
                p_dev->write_data.addr[offset+2] = 0x0d;
                p_dev->write_data.addr[offset+3] = 0x0a;
            }
            p_dev->write_handle(p_dev->device, 0, (void *)p_dev->write_data.addr, offset+4);
            if (first_packet == 0) {
                os_sleep_ms(10);
                first_packet = 1;
            }else {
                os_sleep_ms(1);
            }
        }
        os_free(p_dev->write_data.addr);
    } else {
        os_printf("%s %d malloc write_data err\r\n", __func__, __LINE__);   
        goto __err;
    }

    return;
    
__err:
    isp_tunning_response(p_dev, ret_val);
    return;
}

void isp_tuning_get_yuv_data(struct isp_tunnning_dev *p_dev)
{
    uint32           ret_val      = TUNNING_ERR_CODE_RIGHT;
    uint32           flen         = 0;
    uint32           offset       = 0;
    uint8            *yuv_addr    = NULL;
    struct framebuff *get_f       = NULL;
    uint8            first_packet = 0;

    if (p_dev->yuv_msi == NULL)
    {
        ret_val = TUNNING_ERR_CODE_GET_PARAM_ERR;
        os_printf("%s %d yuv msi is null err\r\n", __func__, __LINE__);
        goto __err;
    }

    p_dev->yuv_msi->enable = 1;
    get_f = msi_get_fb(p_dev->yuv_msi, 100);
    p_dev->yuv_msi->enable = 0;

    if (get_f == NULL)
    {
        ret_val = TUNNING_ERR_CODE_GET_PARAM_ERR;
        os_printf("%s %d get yuv frame err\r\n", __func__, __LINE__);
        goto __err;
    }

    flen     = get_f->len;
    yuv_addr = get_f->data;

    p_dev->write_data.size = TUNNING_PACKET_SIZE;
    p_dev->write_data.addr = os_zalloc(TUNNING_PACKET_SIZE+4);
    if (p_dev->write_data.addr == NULL)
    {
        ret_val = TUNNING_ERR_CODE_MALLOC_ERR;
        os_printf("%s %d malloc size : %d err\r\n", __func__, __LINE__, TUNNING_PACKET_SIZE);
        goto __err;
    }

    isp_tunning_message_head(p_dev, (uint32)yuv_addr, flen);
    p_dev->write_data.addr[TUNNING_PACKET_SIZE+0] = 0x00;
    p_dev->write_data.addr[TUNNING_PACKET_SIZE+1] = 0x00;
    p_dev->write_data.addr[TUNNING_PACKET_SIZE+2] = 0x0d;
    p_dev->write_data.addr[TUNNING_PACKET_SIZE+3] = 0x0a;
    while (flen)
    {
        offset = (flen > TUNNING_PACKET_SIZE) ? (TUNNING_PACKET_SIZE) : (flen);
        hw_memcpy((void *)p_dev->write_data.addr, yuv_addr, offset);
        yuv_addr += offset;
        flen     -= offset;
        if (offset < TUNNING_PACKET_SIZE)
        {
            p_dev->write_data.addr[offset+0] = 0x00;
            p_dev->write_data.addr[offset+1] = 0x00;
            p_dev->write_data.addr[offset+2] = 0x0d;
            p_dev->write_data.addr[offset+3] = 0x0a;
        }
        p_dev->write_handle(p_dev->device, 0, (void *)p_dev->write_data.addr, offset+4);
        if (first_packet == 0) {
            os_sleep_ms(10);
            first_packet = 1;
        } else {
            os_sleep_ms(1);
        }
    }
    os_free(p_dev->write_data.addr);
    p_dev->write_data.addr = NULL;
    goto __end;

__err:
    isp_tunning_response(p_dev, ret_val);
__end:
    if (get_f)
    {
        msi_delete_fb(NULL, get_f);
        get_f = NULL;
        while (1)
        {
            get_f = msi_get_fb(p_dev->yuv_msi, 0);
            if (get_f)
            {
                msi_delete_fb(NULL, get_f);
            } else {
                break;
            }
        }
    }
    return;
}

uint8_t isp_read_sensor_reg(struct isp_device *isp,uint16_t reg_adrr,enum sensor_type type)
{
    uint8_t tablebuf[8];
    uint8_t index = 3;
    uint32_t iic_dev[3];
    isp_get_sensor_iic_dev(isp,iic_dev,type);
    uint8_t csi_iic_dev = iic_dev[0];
    uint8_t addr_len    = iic_dev[1];
    uint8_t data_len    = iic_dev[2];
    tablebuf[0] = addr_len;
    tablebuf[1] = data_len;
    // tablebuf[2] = slave_id>>1;
    if(addr_len == SENSOR_REG_WIDTH_16){
        tablebuf[index++] = (reg_adrr >> 8) & 0xFF;
        tablebuf[index++] = reg_adrr & 0xFF;
    } else if(addr_len == SENSOR_REG_WIDTH_8){
        tablebuf[index++] = reg_adrr & 0xFF;
    }  
    wake_up_iic_queue(csi_iic_dev,tablebuf,0,0,(uint8_t*)NULL);
    while(iic_devid_finish(csi_iic_dev) != 1){
        os_sleep_ms(1);
    }
    return tablebuf[index];
}

uint8_t isp_write_sensor_reg(struct isp_device *isp, uint16_t reg_adrr, uint8_t write_data,enum sensor_type type)
{
    uint8_t     tablebuf[8];
    uint8_t     index = 3;
    uint32_t    iic_dev[3];
    isp_get_sensor_iic_dev(isp,iic_dev,type);
    uint8_t csi_iic_dev  = iic_dev[0];
    uint8_t addr_len     = iic_dev[1];
    uint8_t data_len     = iic_dev[2];
    tablebuf[0] = addr_len;
    tablebuf[1] = data_len;
    // tablebuf[2] = slave_id>>1;
    if(addr_len == SENSOR_REG_WIDTH_16){
        tablebuf[index++] = (reg_adrr >> 8) & 0xFF;
        tablebuf[index++] = reg_adrr & 0xFF;
    } else if(addr_len == SENSOR_REG_WIDTH_8){
        tablebuf[index++] = reg_adrr & 0xFF;
    }  
    tablebuf[index++] = write_data;
    wake_up_iic_queue(csi_iic_dev,tablebuf,0,1,(uint8_t*)NULL);
    while(iic_devid_finish(csi_iic_dev) != 1){
        os_sleep_ms(1);
    }
    return 0;
}

static void isp_user_cmd_debug(uint32 data0, uint32 data1, uint32 data2, uint32 data3)
{
    os_printf(KERN_INFO"user cmd : %d %d %d %d\r\n", data0, data1, data2, data3);
    //上位机下发4个可调参数,可以当做at命令功能来使用,比如手动控制ir-cut,红外灯,白光灯功能	
}


#if ISP_TUNNING_CMD_DUMP_EN

/* Print each received command payload as the corresponding C structure fields. */
#define TUNING_P_U8(ptr, member) os_printf(KERN_INFO "    ." #member " = %u,\r\n", (unsigned)(ptr)->member)
#define TUNING_P_I16(ptr, member) os_printf(KERN_INFO "    ." #member " = %d,\r\n", (int)(ptr)->member)
#define TUNING_P_U16(ptr, member) os_printf(KERN_INFO "    ." #member " = %u,\r\n", (unsigned)(ptr)->member)
#define TUNING_P_U32(ptr, member) os_printf(KERN_INFO "    ." #member " = %u,\r\n", (unsigned)(ptr)->member)
#define TUNING_P_I32(ptr, member) os_printf(KERN_INFO "    ." #member " = %d,\r\n", (int)(ptr)->member)
#define TUNING_P_F32(ptr, member) os_printf(KERN_INFO "    ." #member " = %f,\r\n", (double)(ptr)->member)

static void isp_tunning_print_begin(struct isp_tunnning_dev *p_dev, const char *name)
{
    os_printf(KERN_INFO "/* Received %s */\r\n{\r\n", name);
    os_printf(KERN_INFO "    .cmd_num = %u,\r\n", (unsigned)p_dev->cmd_num);
    os_printf(KERN_INFO "    .cmd_channel = %u,\r\n", (unsigned)p_dev->cmd_channel);
    os_printf(KERN_INFO "    .cmd_size = %u,\r\n", (unsigned)p_dev->cmd_size);
}

static void isp_tunning_print_end(void)
{
    os_printf(KERN_INFO "}\r\n");
}

static void isp_tunning_print_words(struct isp_tunnning_dev *p_dev, const char *name)
{
    uint32 i;
    uint32 words;
    uint32 remain;
    uint32 value;

    isp_tunning_print_begin(p_dev, name);
    words = (p_dev->cmd_size + 3) / 4;
    if (p_dev->p_data) {
        for (i = 0; i < words; ++i) {
            remain = p_dev->cmd_size - i * 4;
            value = 0;
            if (remain >= 4) value = p_dev->p_data[i];
            else os_memcpy(&value, (uint8 *)p_dev->p_data + i * 4, remain);
            os_printf(KERN_INFO "        .data[%u] = %u,\r\n", i, value);
        }
    }
    isp_tunning_print_end();
}

static void isp_tunning_print_ce(const _Sensor_BV2COLENH *p){    uint32 i;    const _Sensor_COLENH *ce = &p->sensor_ce;    os_printf(KERN_INFO "    .sensor_ce = {\r\n");
    os_printf(KERN_INFO "        .yuv_range = %u,\r\n", (unsigned)ce->yuv_range);
    os_printf(KERN_INFO "        .luma = %u,\r\n", (unsigned)ce->luma);
    os_printf(KERN_INFO "        .contrast = %u,\r\n", (unsigned)ce->contrast);
    os_printf(KERN_INFO "        .saturation = %u,\r\n", (unsigned)ce->saturation);
    os_printf(KERN_INFO "        .hue = %d,\r\n", (int)ce->hue);
    os_printf(KERN_INFO "        .ce_in_ofs_y = %d,\r\n", (int)ce->ce_in_ofs_y);
    os_printf(KERN_INFO "        .ce_in_ofs_cb = %d,\r\n", (int)ce->ce_in_ofs_cb);
    os_printf(KERN_INFO "        .ce_in_ofs_cr = %d,\r\n", (int)ce->ce_in_ofs_cr);
    os_printf(KERN_INFO "        .ce_out_ofs_y = %d,\r\n", (int)ce->ce_out_ofs_y);
    os_printf(KERN_INFO "        .ce_out_ofs_cb = %d,\r\n", (int)ce->ce_out_ofs_cb);
    os_printf(KERN_INFO "        .ce_out_ofs_cr = %d,\r\n", (int)ce->ce_out_ofs_cr);
    os_printf(KERN_INFO "        .adj_by_bv_en = %u,\r\n", (unsigned)ce->adj_by_bv_en);
    os_printf(KERN_INFO "    },\r\n");
    os_printf(KERN_INFO "    .bv2colenh_map = {\r\n");
        for (i = 0; i < BV2COLENH_ARRAY_NUM; ++i) {         const _Sensor_COLENH_BV *m = &p->bv2colenh_map[i];    os_printf(KERN_INFO "         {.bv = %f, .hue = %d, .luma = %u, .contrast = %u, .saturation = %u},\r\n", (double)m->bv, (int)m->hue, (unsigned)m->luma, (unsigned)m->contrast, (unsigned)m->saturation);
        }    os_printf(KERN_INFO "    },\r\n");
}
static void isp_tunning_print_sharp(const _Sensor_SHARP *p)
{
//    uint32 i;
    TUNING_P_U32(p, filt_alpha);
    TUNING_P_U32(p, shrink_thr);
    TUNING_P_U32(p, filt_clip_hi);
    TUNING_P_U32(p, filt_clip_lo);
    TUNING_P_U32(p, sp_thr2);
    TUNING_P_U32(p, sp_thr1);
    TUNING_P_U32(p, enha_clip_hi);
    TUNING_P_U32(p, enha_clip_lo);
    TUNING_P_U32(p, e1);
    TUNING_P_U32(p, e2);
    TUNING_P_U32(p, e3);
    TUNING_P_U32(p, k0);
    TUNING_P_U32(p, k1);
    TUNING_P_U32(p, k2);
    TUNING_P_U32(p, k3);
    TUNING_P_U32(p, y1);
    TUNING_P_U32(p, y2);
    TUNING_P_U32(p, y3);
    TUNING_P_I32(p, filt_w11);
    TUNING_P_I32(p, filt_w12);
    TUNING_P_I32(p, filt_w13);
    TUNING_P_I32(p, filt_w21);
    TUNING_P_I32(p, filt_w22);
    TUNING_P_I32(p, filt_w23);
    TUNING_P_I32(p, filt_w31);
    TUNING_P_I32(p, filt_w32);
    TUNING_P_I32(p, filt_w33);
    TUNING_P_U32(p, filt_type);
    TUNING_P_U32(p, filt_sbit);
    TUNING_P_U32(p, lpf_scale);
    os_printf(KERN_INFO "    .strength_lut = {%u, %u},\r\n", (unsigned)p->strength_lut[0], (unsigned)p->strength_lut[1]);
    os_printf(KERN_INFO "    .strength_bv_lut = {%f, %f},\r\n", (double)p->strength_bv_lut[0], (double)p->strength_bv_lut[1]);
}

static void isp_tunning_print_ae(const TYPE_HGISP_CFG_AE *p)
{
//    uint32 i;
    const _Sensor_AE *ae = &p->sensor_ae;
    TUNING_P_U32(p, luma_target);
    TUNING_P_U32(p, luma_weight_sum);
    os_printf(KERN_INFO "    .luma_weight = {\r\n");
    os_printf(KERN_INFO "        %u, %u, %u, %u, %u,\r\n", (unsigned)p->luma_weight[0], (unsigned)p->luma_weight[1], (unsigned)p->luma_weight[2], (unsigned)p->luma_weight[3], (unsigned)p->luma_weight[4]);
    os_printf(KERN_INFO "        %u, %u, %u, %u, %u,\r\n", (unsigned)p->luma_weight[5], (unsigned)p->luma_weight[6], (unsigned)p->luma_weight[7], (unsigned)p->luma_weight[8], (unsigned)p->luma_weight[9]);
    os_printf(KERN_INFO "        %u, %u, %u, %u, %u,\r\n", (unsigned)p->luma_weight[10], (unsigned)p->luma_weight[11], (unsigned)p->luma_weight[12], (unsigned)p->luma_weight[13], (unsigned)p->luma_weight[14]);
    os_printf(KERN_INFO "        %u, %u, %u, %u, %u,\r\n", (unsigned)p->luma_weight[15], (unsigned)p->luma_weight[16], (unsigned)p->luma_weight[17], (unsigned)p->luma_weight[18], (unsigned)p->luma_weight[19]);
    os_printf(KERN_INFO "        %u, %u, %u, %u, %u,\r\n", (unsigned)p->luma_weight[20], (unsigned)p->luma_weight[21], (unsigned)p->luma_weight[22], (unsigned)p->luma_weight[23], (unsigned)p->luma_weight[24]);
    os_printf(KERN_INFO "    },\r\n");
    TUNING_P_U8(p, exposure_alpha);
    TUNING_P_U8(p, ae_unlock_tolerance);
    TUNING_P_U32(p, ae_lock_cnt);
    TUNING_P_U32(p, ae_lock_tolerance);
    TUNING_P_U32(p, ae_manual_en);
    TUNING_P_U32(p, reduce_fps_en);
    TUNING_P_U32(p, lowlight_lsb_gain_en);
    TUNING_P_U32(p, lowlight_lsb_gain_4hi_fps);
    TUNING_P_U32(p, lowlight_lsb_gain_4lo_fps);
    TUNING_P_U32(p, hist_hs_bin_thr);
    TUNING_P_F32(p, hist_upper_hs_pixel_ratio);
    TUNING_P_F32(p, hist_upper_pixel_ratio);
    TUNING_P_F32(p, hist_lower_pixel_ratio);
    TUNING_P_U8(p, abl_luma_target_max);
    TUNING_P_U8(p, dark_pos_thr_max);
    os_printf(KERN_INFO "    .abl_hist_thr = {%u, %u},\r\n", (unsigned)p->abl_hist_thr[0], (unsigned)p->abl_hist_thr[1]);
    TUNING_P_F32(p, abl_diff_ratio);
    TUNING_P_U32(p, abl_dark_pos_diff_thr);
    TUNING_P_U32(p, abl_bright_pos_diff_thr);
    TUNING_P_F32(p, bright_pixel_high_ratio);
    TUNING_P_F32(p, bright_pixel_sub_ratio);
    TUNING_P_F32(p, dark_pixel_low_ratio);
    TUNING_P_F32(p, dark_pixel_high_ratio);
    TUNING_P_U32(p, abl_dark_pos_low_wthr);
    TUNING_P_U32(p, abl_dark_pos_add_wthr);
    TUNING_P_F32(p, bright_pos_adjust_ratio);
    TUNING_P_U32(p, aoe_bright_pos_wthr);
    TUNING_P_U32(p, aoe_dark_pos_wthr);
    TUNING_P_U32(p, abl_bv_gain_sel);
    TUNING_P_F32(p, abl_expo_line_low_ratio);
    TUNING_P_F32(p, abl_expo_line_high_ratio);
    TUNING_P_U32(p, abl_expo_gain_low_thr);
    TUNING_P_U32(p, abl_expo_gain_high_thr);
    os_printf(KERN_INFO "    .abl_bv_thr = {%f, %f},\r\n", (double)p->abl_bv_thr[0], (double)p->abl_bv_thr[1]);
    os_printf(KERN_INFO "    .aoe_bv_thr = {%f, %f},\r\n", (double)p->aoe_bv_thr[0], (double)p->aoe_bv_thr[1]);
    os_printf(KERN_INFO "    .aoe_expo_gain_thr = {%u, %u},\r\n", (unsigned)p->aoe_expo_gain_thr[0], (unsigned)p->aoe_expo_gain_thr[1]);
    TUNING_P_U32(p, stg_mode);
    TUNING_P_U32(p, stg_max_offset);
    TUNING_P_U32(p, stg_ratio_slope);
    TUNING_P_U32(p, ae_crop_start_v);
    TUNING_P_U32(p, ae_crop_start_h);
    TUNING_P_U32(p, ae_crop_size_v);
    TUNING_P_U32(p, ae_crop_size_h);
    TUNING_P_U32(p, hist_crop_start_v);
    TUNING_P_U32(p, hist_crop_start_h);
    TUNING_P_U32(p, hist_crop_end_v);
    TUNING_P_U32(p, hist_crop_end_h);
    TUNING_P_U32(p, flicker_gain_th);
    TUNING_P_U32(p, flicker_freq);
    TUNING_P_U32(p, anti_flicker_en);
       os_printf(KERN_INFO "    .sensor_ae = {\r\n");
    os_printf(KERN_INFO "        .row_time_us = %f,\r\n", (double)ae->row_time_us);
    os_printf(KERN_INFO "        .max_analog_gain = %u,\r\n", (unsigned)ae->max_analog_gain);
    os_printf(KERN_INFO "        .min_analog_gain = %u,\r\n", (unsigned)ae->min_analog_gain);
    os_printf(KERN_INFO "        .max_exposure_line = %u,\r\n", (unsigned)ae->max_exposure_line);
    os_printf(KERN_INFO "        .min_exposure_line = %u,\r\n", (unsigned)ae->min_exposure_line);
    os_printf(KERN_INFO "        .default_exposure_line = %u,\r\n", (unsigned)ae->default_exposure_line);
    os_printf(KERN_INFO "        .expo_frame_interval = %u,\r\n", (unsigned)ae->expo_frame_interval);
    os_printf(KERN_INFO "        .min_frame_vb = %u,\r\n", (unsigned)ae->min_frame_vb);
    os_printf(KERN_INFO "        .to_day_bv = %f,\r\n", (double)ae->to_day_bv);
    os_printf(KERN_INFO "        .to_night_bv = %f,\r\n", (double)ae->to_night_bv);
    os_printf(KERN_INFO "        .dark_scene_target_lut = {%u, %u},\r\n", (unsigned)ae->dark_scene_target_lut[0], (unsigned)ae->dark_scene_target_lut[1]);
    os_printf(KERN_INFO "        .hs_scene_limit_lut = {%u, %u},\r\n", (unsigned)ae->hs_scene_limit_lut[0], (unsigned)ae->hs_scene_limit_lut[1]);
    os_printf(KERN_INFO "        .dark_scene_bv_lut = {%f, %f},\r\n", (double)ae->dark_scene_bv_lut[0], (double)ae->dark_scene_bv_lut[1]);
    os_printf(KERN_INFO "        .hs_scene_bv_lut = {%f, %f},\r\n", (double)ae->hs_scene_bv_lut[0], (double)ae->hs_scene_bv_lut[1]);
    os_printf(KERN_INFO "        .lowlight_lsb_bv_lut = {%f, %f, %f, %f, %f, %f, %f, %f},\r\n", (double)ae->lowlight_lsb_bv_lut[0], (double)ae->lowlight_lsb_bv_lut[1], (double)ae->lowlight_lsb_bv_lut[2], (double)ae->lowlight_lsb_bv_lut[3], (double)ae->lowlight_lsb_bv_lut[4], (double)ae->lowlight_lsb_bv_lut[5], (double)ae->lowlight_lsb_bv_lut[6], (double)ae->lowlight_lsb_bv_lut[7]);
    os_printf(KERN_INFO "        .lowlight_lsb_gain_lut = {%u, %u, %u, %u, %u, %u, %u, %u},\r\n", (unsigned)ae->lowlight_lsb_gain_lut[0], (unsigned)ae->lowlight_lsb_gain_lut[1], (unsigned)ae->lowlight_lsb_gain_lut[2], (unsigned)ae->lowlight_lsb_gain_lut[3], (unsigned)ae->lowlight_lsb_gain_lut[4], (unsigned)ae->lowlight_lsb_gain_lut[5], (unsigned)ae->lowlight_lsb_gain_lut[6], (unsigned)ae->lowlight_lsb_gain_lut[7]);
    os_printf(KERN_INFO "        .curr_fps = %u,\r\n", (unsigned)ae->curr_fps);
    os_printf(KERN_INFO "        .max_frame_length = %u,\r\n", (unsigned)ae->max_frame_length);
    os_printf(KERN_INFO "    },\r\n");
}

static void isp_tunning_print_awb(const TYPE_HGISP_CFG_AWB *p)
{
//    uint32 i;
    const _Sensor_AWB *awb = &p->sensor_awb;
    TUNING_P_U32(p, cr_target); TUNING_P_U32(p, cb_target);
    TUNING_P_U32(p, front_cr_val); TUNING_P_U32(p, back_cr_val);
    TUNING_P_U32(p, cons_cr_max); TUNING_P_U32(p, cons_cr_min);
    TUNING_P_U32(p, front_cb_val); TUNING_P_U32(p, back_cb_val);
    TUNING_P_U32(p, cons_cb_max); TUNING_P_U32(p, cons_cb_min);
    TUNING_P_U32(p, front_uv_sum); TUNING_P_U32(p, back_uv_sum);
    TUNING_P_U32(p, cons_uv_max); TUNING_P_U32(p, cons_uv_min);
    TUNING_P_U32(p, back_cb_max); TUNING_P_U32(p, back_cr_max); TUNING_P_U32(p, back_uv_max);
    TUNING_P_U32(p, back_cb_min); TUNING_P_U32(p, back_cr_min); TUNING_P_U32(p, back_uv_min);
    TUNING_P_I32(p, lock_hi_thr); TUNING_P_I32(p, lock_lo_thr); TUNING_P_U32(p, coarse_scale);
    TUNING_P_U32(p, green_optimize); TUNING_P_U32(p, coarse_thr);
    TUNING_P_U32(p, green_guard_hold_lock); TUNING_P_U32(p, cyan_green_guard_hold_lock);
    TUNING_P_U32(p, cbcr_thr); TUNING_P_U32(p, stable_thr);
    TUNING_P_U32(p, awb_back_cons_en); TUNING_P_U32(p, fine_step);
    TUNING_P_U32(p, awb_auto_en); TUNING_P_U32(p, awb_optimize);
    TUNING_P_U32(p, awb_fine_cons_en); TUNING_P_U32(p, awb_meas_mode);
    TUNING_P_U32(p, awb_gain_type); TUNING_P_U32(p, awb_formula);
    TUNING_P_U32(p, awb_wp_max); TUNING_P_U32(p, awb_wp_min);
    TUNING_P_U32(p, awb_r_max); TUNING_P_U32(p, awb_g_max); TUNING_P_U32(p, awb_b_max);
    TUNING_P_U32(p, awb_precision); TUNING_P_U32(p, awb_coarse_cons_en);
    os_printf(KERN_INFO "    .manual_gain = {%u, %u, %u, %u},\r\n", (unsigned)p->manual_gain[0], (unsigned)p->manual_gain[1], (unsigned)p->manual_gain[2], (unsigned)p->manual_gain[3]);
    TUNING_P_F32(p, awb_back_wp_min_ratio);
    TUNING_P_U32(p, awb_crop_pixel_start_v); TUNING_P_U32(p, awb_crop_pixel_start_h);
    TUNING_P_U32(p, awb_crop_pixel_end_v); TUNING_P_U32(p, awb_crop_pixel_end_h);
    TUNING_P_U32(p, awb_cct_proj_en);
        os_printf(KERN_INFO "    .sensor_awb = {\r\n");
    os_printf(KERN_INFO "        .default_gain = {%u, %u, %u, %u},\r\n", (unsigned)awb->default_gain[0], (unsigned)awb->default_gain[1], (unsigned)awb->default_gain[2], (unsigned)awb->default_gain[3]);
    os_printf(KERN_INFO "        .awb_min_gain = {%u, %u, %u, %u},\r\n", (unsigned)awb->awb_min_gain[0], (unsigned)awb->awb_min_gain[1], (unsigned)awb->awb_min_gain[2], (unsigned)awb->awb_min_gain[3]);
    os_printf(KERN_INFO "        .awb_max_gain = {%u, %u, %u, %u},\r\n", (unsigned)awb->awb_max_gain[0], (unsigned)awb->awb_max_gain[1], (unsigned)awb->awb_max_gain[2], (unsigned)awb->awb_max_gain[3]);
    os_printf(KERN_INFO "        .coarse_constraint = {\r\n");
    os_printf(KERN_INFO "            .coarse_min_bg = %f,\r\n", (double)awb->coarse_constraint.coarse_min_bg);
    os_printf(KERN_INFO "            .coarse_lb_bg = %f,\r\n", (double)awb->coarse_constraint.coarse_lb_bg);
    os_printf(KERN_INFO "            .coarse_rt_bg = %f,\r\n", (double)awb->coarse_constraint.coarse_rt_bg);
    os_printf(KERN_INFO "            .coarse_max_bg = %f,\r\n", (double)awb->coarse_constraint.coarse_max_bg);
    os_printf(KERN_INFO "            .coarse_min_rg = %f,\r\n", (double)awb->coarse_constraint.coarse_min_rg);
    os_printf(KERN_INFO "            .coarse_lb_rg = %f,\r\n", (double)awb->coarse_constraint.coarse_lb_rg);
    os_printf(KERN_INFO "            .coarse_rt_rg = %f,\r\n", (double)awb->coarse_constraint.coarse_rt_rg);
    os_printf(KERN_INFO "            .coarse_max_rg = %f,\r\n", (double)awb->coarse_constraint.coarse_max_rg);
    os_printf(KERN_INFO "        },\r\n");
    os_printf(KERN_INFO "        .constraint = {\r\n");
    os_printf(KERN_INFO "            .section_num = %u,\r\n", (unsigned)awb->constraint.section_num);
    os_printf(KERN_INFO "            .color_temp = {%u, %u, %u, %u, %u, %u, %u, %u},\r\n", (unsigned)awb->constraint.color_temp[0], (unsigned)awb->constraint.color_temp[1], (unsigned)awb->constraint.color_temp[2], (unsigned)awb->constraint.color_temp[3], (unsigned)awb->constraint.color_temp[4], (unsigned)awb->constraint.color_temp[5], (unsigned)awb->constraint.color_temp[6], (unsigned)awb->constraint.color_temp[7]);
    os_printf(KERN_INFO "            .sec_line_slope = {%f, %f, %f, %f, %f, %f, %f, %f},\r\n", (double)awb->constraint.sec_line_slope[0], (double)awb->constraint.sec_line_slope[1], (double)awb->constraint.sec_line_slope[2], (double)awb->constraint.sec_line_slope[3], (double)awb->constraint.sec_line_slope[4], (double)awb->constraint.sec_line_slope[5], (double)awb->constraint.sec_line_slope[6], (double)awb->constraint.sec_line_slope[7]);
    os_printf(KERN_INFO "            .sec_line_offset = {%f, %f, %f, %f, %f, %f, %f, %f},\r\n", (double)awb->constraint.sec_line_offset[0], (double)awb->constraint.sec_line_offset[1], (double)awb->constraint.sec_line_offset[2], (double)awb->constraint.sec_line_offset[3], (double)awb->constraint.sec_line_offset[4], (double)awb->constraint.sec_line_offset[5], (double)awb->constraint.sec_line_offset[6], (double)awb->constraint.sec_line_offset[7]);
    os_printf(KERN_INFO "            .sec_line_sqrtk2add1 = {%f, %f, %f, %f, %f, %f, %f, %f},\r\n", (double)awb->constraint.sec_line_sqrtk2add1[0], (double)awb->constraint.sec_line_sqrtk2add1[1], (double)awb->constraint.sec_line_sqrtk2add1[2], (double)awb->constraint.sec_line_sqrtk2add1[3], (double)awb->constraint.sec_line_sqrtk2add1[4], (double)awb->constraint.sec_line_sqrtk2add1[5], (double)awb->constraint.sec_line_sqrtk2add1[6], (double)awb->constraint.sec_line_sqrtk2add1[7]);
    os_printf(KERN_INFO "            .center_line_slope = {%f, %f, %f, %f, %f, %f, %f},\r\n", (double)awb->constraint.center_line_slope[0], (double)awb->constraint.center_line_slope[1], (double)awb->constraint.center_line_slope[2], (double)awb->constraint.center_line_slope[3], (double)awb->constraint.center_line_slope[4], (double)awb->constraint.center_line_slope[5], (double)awb->constraint.center_line_slope[6]);
    os_printf(KERN_INFO "            .center_line_offset = {%f, %f, %f, %f, %f, %f, %f},\r\n", (double)awb->constraint.center_line_offset[0], (double)awb->constraint.center_line_offset[1], (double)awb->constraint.center_line_offset[2], (double)awb->constraint.center_line_offset[3], (double)awb->constraint.center_line_offset[4], (double)awb->constraint.center_line_offset[5], (double)awb->constraint.center_line_offset[6]);
    os_printf(KERN_INFO "            .lower_line_slope = {%f, %f, %f, %f, %f, %f, %f},\r\n", (double)awb->constraint.lower_line_slope[0], (double)awb->constraint.lower_line_slope[1], (double)awb->constraint.lower_line_slope[2], (double)awb->constraint.lower_line_slope[3], (double)awb->constraint.lower_line_slope[4], (double)awb->constraint.lower_line_slope[5], (double)awb->constraint.lower_line_slope[6]);
    os_printf(KERN_INFO "            .lower_line_offset = {%f, %f, %f, %f, %f, %f, %f},\r\n", (double)awb->constraint.lower_line_offset[0], (double)awb->constraint.lower_line_offset[1], (double)awb->constraint.lower_line_offset[2], (double)awb->constraint.lower_line_offset[3], (double)awb->constraint.lower_line_offset[4], (double)awb->constraint.lower_line_offset[5], (double)awb->constraint.lower_line_offset[6]);
    os_printf(KERN_INFO "            .upper_line_slope = {%f, %f, %f, %f, %f, %f, %f},\r\n", (double)awb->constraint.upper_line_slope[0], (double)awb->constraint.upper_line_slope[1], (double)awb->constraint.upper_line_slope[2], (double)awb->constraint.upper_line_slope[3], (double)awb->constraint.upper_line_slope[4], (double)awb->constraint.upper_line_slope[5], (double)awb->constraint.upper_line_slope[6]);
    os_printf(KERN_INFO "            .upper_line_offset = {%f, %f, %f, %f, %f, %f, %f},\r\n", (double)awb->constraint.upper_line_offset[0], (double)awb->constraint.upper_line_offset[1], (double)awb->constraint.upper_line_offset[2], (double)awb->constraint.upper_line_offset[3], (double)awb->constraint.upper_line_offset[4], (double)awb->constraint.upper_line_offset[5], (double)awb->constraint.upper_line_offset[6]);
    os_printf(KERN_INFO "            .corner_limit = {%f, %f, %f, %f, %f, %f, %f, %f},\r\n", (double)awb->constraint.corner_limit[0], (double)awb->constraint.corner_limit[1], (double)awb->constraint.corner_limit[2], (double)awb->constraint.corner_limit[3], (double)awb->constraint.corner_limit[4], (double)awb->constraint.corner_limit[5], (double)awb->constraint.corner_limit[6], (double)awb->constraint.corner_limit[7]);
    os_printf(KERN_INFO "            .cct_prj_lower_thr = {%f, %f, %f, %f, %f, %f, %f, %f},\r\n", (double)awb->constraint.cct_prj_lower_thr[0], (double)awb->constraint.cct_prj_lower_thr[1], (double)awb->constraint.cct_prj_lower_thr[2], (double)awb->constraint.cct_prj_lower_thr[3], (double)awb->constraint.cct_prj_lower_thr[4], (double)awb->constraint.cct_prj_lower_thr[5], (double)awb->constraint.cct_prj_lower_thr[6], (double)awb->constraint.cct_prj_lower_thr[7]);
    os_printf(KERN_INFO "            .cct_prj_upper_thr = {%f, %f, %f, %f, %f, %f, %f, %f},\r\n", (double)awb->constraint.cct_prj_upper_thr[0], (double)awb->constraint.cct_prj_upper_thr[1], (double)awb->constraint.cct_prj_upper_thr[2], (double)awb->constraint.cct_prj_upper_thr[3], (double)awb->constraint.cct_prj_upper_thr[4], (double)awb->constraint.cct_prj_upper_thr[5], (double)awb->constraint.cct_prj_upper_thr[6], (double)awb->constraint.cct_prj_upper_thr[7]);
    os_printf(KERN_INFO "        },\r\n");
    os_printf(KERN_INFO "    },\r\n");


}

static void isp_tunning_print_nr(const _Sensor_NR *p)
{
    uint32 i;
    TUNING_P_U32(p, bv3dnr); TUNING_P_U32(p, change);
    os_printf(KERN_INFO "    .bv2rawnr_map = {\r\n");
    for (i = 0; i < BV2RAWNR_ARRAY_NUM; ++i) {
        const _Sensor_BV2NR *m = &p->bv2rawnr_map[i];
        os_printf(KERN_INFO "        { .bv = %f, .bnr_range_weight_index = %u, .bnr_invksigma = %u, .bnr_intensity_threshold = %u, .yuvnr_idx = %u, .csupp_idx = %u, .h264_3dnr_lev = %u, .h264_3dnr_en = %u },\r\n",
            (double)m->bv, (unsigned)m->bnr_range_weight_index, (unsigned)m->bnr_invksigma,
            (unsigned)m->bnr_intensity_threshold, (unsigned)m->yuvnr_idx, (unsigned)m->csupp_idx,
            (unsigned)m->h264_3dnr_lev, (unsigned)m->h264_3dnr_en);
    }
    os_printf(KERN_INFO "    },\r\n");
    os_printf(KERN_INFO "    .bv2yuvnr_map = {\r\n");
    for (i = 0; i < BV2YUVNR_ARRAY_NUM; ++i) {
        const _Sensor_YUVNR *m = &p->bv2yuvnr_map[i];
        os_printf(KERN_INFO "        { .y_thr_tal0 = %u, .y_thr_tal1 = %u, .y_thr_tal2 = %u, .y_thr_tal3 = %u, .y_thr_tal4 = %u, .y_thr_tal5 = %u, .y_thr_tal6 = %u, .y_thr_tal7 = %u, .y_alfa = %u, .c_alfa = %u, .y_win_size = %u },\r\n",
            (unsigned)m->y_thr_tal0, (unsigned)m->y_thr_tal1, (unsigned)m->y_thr_tal2, (unsigned)m->y_thr_tal3,
            (unsigned)m->y_thr_tal4, (unsigned)m->y_thr_tal5, (unsigned)m->y_thr_tal6, (unsigned)m->y_thr_tal7,
            (unsigned)m->y_alfa, (unsigned)m->c_alfa, (unsigned)m->y_win_size);
    }
    os_printf(KERN_INFO "    },\r\n");
    os_printf(KERN_INFO "    .bv2csupp_map = {\r\n");
    for (i = 0; i < BV2CSUPP_ARRAY_NUM; ++i) {
        const _Sensor_CSUPP *m = &p->bv2csupp_map[i];
        os_printf(KERN_INFO "        { %u, %u, %u, %u, %u, %u, %u, %u, %u, %u, %u, %u, %u, %u, %u, %u, %u, %u, %u, %u },\r\n",
            (unsigned)m->U_luma_thr_lo, (unsigned)m->U_luma_slop_lo, (unsigned)m->U_luma_shfb_lo, (unsigned)m->U_luma_gmin_lo,
            (unsigned)m->U_luma_thr_hi, (unsigned)m->U_luma_slop_hi, (unsigned)m->U_luma_shfb_hi, (unsigned)m->U_luma_gmin_hi,
            (unsigned)m->V_luma_thr_lo, (unsigned)m->V_luma_slop_lo, (unsigned)m->V_luma_shfb_lo, (unsigned)m->V_luma_gmin_lo,
            (unsigned)m->V_luma_thr_hi, (unsigned)m->V_luma_slop_hi, (unsigned)m->V_luma_shfb_hi, (unsigned)m->V_luma_gmin_hi,
            (unsigned)m->chroma_thr_lo, (unsigned)m->chroma_slop_lo, (unsigned)m->chroma_shfb_lo, (unsigned)m->chroma_gmin_lo);
    }
    os_printf(KERN_INFO "    },\r\n");
}

static void isp_tunning_print_wdr(const TYPE_HGISP_CFG_WDR *p){    os_printf(KERN_INFO "    .auto_noise_floor_out = %u,\r\n", (unsigned)p->auto_noise_floor_out);
    os_printf(KERN_INFO "    .wdr_en = %u,\r\n", (unsigned)p->wdr_en);
    os_printf(KERN_INFO "    .wdr_opt = %u,\r\n", (unsigned)p->wdr_opt);
    os_printf(KERN_INFO "    .dynamic_gamma_en = %u,\r\n", (unsigned)p->dynamic_gamma_en);
    os_printf(KERN_INFO "    .y_gamma_opt = %u,\r\n", (unsigned)p->y_gamma_opt);
    os_printf(KERN_INFO "    .temporal_smooth_alpha = %f,\r\n", (double)p->temporal_smooth_alpha);
    os_printf(KERN_INFO "    .noise_floor = %u,\r\n", (unsigned)p->noise_floor);
    os_printf(KERN_INFO "    .noise_floor_out = %u,\r\n", (unsigned)p->noise_floor_out);
    os_printf(KERN_INFO "    .shadow_boost_target = %u,\r\n", (unsigned)p->shadow_boost_target);
    os_printf(KERN_INFO "    .highlight_compress_target = %u,\r\n", (unsigned)p->highlight_compress_target);
    os_printf(KERN_INFO "    .min_ns_percentile = %f,\r\n", (double)p->min_ns_percentile);
    os_printf(KERN_INFO "    .max_ns_percentile = %f,\r\n", (double)p->max_ns_percentile);
    os_printf(KERN_INFO "    .sensor_wdr = {\r\n");
    os_printf(KERN_INFO "        .wdr_bv = {%f, %f, %f, %f, %f, %f, %f, %f},\r\n", (double)p->sensor_wdr.wdr_bv[0], (double)p->sensor_wdr.wdr_bv[1], (double)p->sensor_wdr.wdr_bv[2], (double)p->sensor_wdr.wdr_bv[3], (double)p->sensor_wdr.wdr_bv[4], (double)p->sensor_wdr.wdr_bv[5], (double)p->sensor_wdr.wdr_bv[6], (double)p->sensor_wdr.wdr_bv[7]);
    os_printf(KERN_INFO "        .max_ns_slope = {%f, %f, %f, %f, %f, %f, %f, %f},\r\n", (double)p->sensor_wdr.max_ns_slope[0], (double)p->sensor_wdr.max_ns_slope[1], (double)p->sensor_wdr.max_ns_slope[2], (double)p->sensor_wdr.max_ns_slope[3], (double)p->sensor_wdr.max_ns_slope[4], (double)p->sensor_wdr.max_ns_slope[5], (double)p->sensor_wdr.max_ns_slope[6], (double)p->sensor_wdr.max_ns_slope[7]);
    os_printf(KERN_INFO "        .max_shadow_slope = {%f, %f, %f, %f, %f, %f, %f, %f},\r\n", (double)p->sensor_wdr.max_shadow_slope[0], (double)p->sensor_wdr.max_shadow_slope[1], (double)p->sensor_wdr.max_shadow_slope[2], (double)p->sensor_wdr.max_shadow_slope[3], (double)p->sensor_wdr.max_shadow_slope[4], (double)p->sensor_wdr.max_shadow_slope[5], (double)p->sensor_wdr.max_shadow_slope[6], (double)p->sensor_wdr.max_shadow_slope[7]);
    os_printf(KERN_INFO "    },\r\n");
}
static void isp_tunning_print_gamma(const _Sensor_GAMMA_BV *p){    os_printf(KERN_INFO "    .gamma_param = {\r\n");
    os_printf(KERN_INFO "        .adj_by_bv = %u,\r\n", (unsigned)p->adj_by_bv);
    os_printf(KERN_INFO "        .bv = {%f, %f, %f, %f, %f, %f, %f, %f},\r\n", (double)p->bv[0], (double)p->bv[1], (double)p->bv[2], (double)p->bv[3], (double)p->bv[4], (double)p->bv[5], (double)p->bv[6], (double)p->bv[7]);
    os_printf(KERN_INFO "        .y_alpha = {%u, %u, %u, %u, %u, %u, %u, %u},\r\n", (unsigned)p->y_alpha[0], (unsigned)p->y_alpha[1], (unsigned)p->y_alpha[2], (unsigned)p->y_alpha[3], (unsigned)p->y_alpha[4], (unsigned)p->y_alpha[5], (unsigned)p->y_alpha[6], (unsigned)p->y_alpha[7]);
    os_printf(KERN_INFO "        .rgb_alpha = {%u, %u, %u, %u, %u, %u, %u, %u},\r\n", (unsigned)p->rgb_alpha[0], (unsigned)p->rgb_alpha[1], (unsigned)p->rgb_alpha[2], (unsigned)p->rgb_alpha[3], (unsigned)p->rgb_alpha[4], (unsigned)p->rgb_alpha[5], (unsigned)p->rgb_alpha[6], (unsigned)p->rgb_alpha[7]);
    os_printf(KERN_INFO "    },\r\n");
}
static void isp_tunning_print_ccm(const _Sensor_CCM *p)
{
    os_printf(KERN_INFO "    .c00 = %d, .c01 = %d, .c02 = %d,\r\n",
        (int)p->c00, (int)p->c01, (int)p->c02);
    os_printf(KERN_INFO "    .c10 = %d, .c11 = %d, .c12 = %d,\r\n",
        (int)p->c10, (int)p->c11, (int)p->c12);
    os_printf(KERN_INFO "    .c20 = %d, .c21 = %d, .c22 = %d,\r\n",
        (int)p->c20, (int)p->c21, (int)p->c22);
    os_printf(KERN_INFO "    .c30 = %d, .c31 = %d, .c32 = %d,\r\n",
        (int)p->c30, (int)p->c31, (int)p->c32);
}

static void isp_tunning_print_blc(const _Sensor_BLC *p)
{
    TUNING_P_U16(p, gr); TUNING_P_U16(p, gb); TUNING_P_U16(p, r); TUNING_P_U16(p, b);
}

static void isp_tunning_print_csc(const _Sensor_CSC *p)
{
    TUNING_P_U32(p, rgb2yuv_gamut); TUNING_P_U32(p, yuv2rgb_in_gamut);
    TUNING_P_U32(p, yuv2rgb_out_gamut); TUNING_P_U32(p, rgb2yuv_range);
    TUNING_P_U32(p, yuv2rgb_in_range); TUNING_P_U32(p, yuv2rgb_out_range);
    TUNING_P_U32(p, y_gamma_alpha); TUNING_P_U32(p, rgb_gamma_alpha);
}

static void isp_tunning_print_dpc(const _Sensor_DPC *p)
{
    TUNING_P_U32(p, static_psram_addr);
    TUNING_P_U32(p, white_threshold); TUNING_P_U32(p, black_threshold);
    TUNING_P_U32(p, sensitivity_value); TUNING_P_U32(p, white_threshold_min);
    TUNING_P_U32(p, black_threshold_min); TUNING_P_U32(p, dynamic_white_strength);
    TUNING_P_U32(p, dynamic_black_strength);
}

static void isp_tunning_print_gic(const _Sensor_GIC *p)
{
    TUNING_P_U8(p, w_thres); TUNING_P_U8(p, w_slope); TUNING_P_U8(p, w_str);
    TUNING_P_U8(p, mu_thres); TUNING_P_U8(p, mu_slope);
}

static void isp_tunning_print_func_enable(const struct isp_func_cfg *p)
{
    TUNING_P_U32(p, test_pattern_en); TUNING_P_U32(p, dma_flush_en);
    TUNING_P_U32(p, ifa_table_en); TUNING_P_U32(p, blc_en); TUNING_P_U32(p, lsc_en);
    TUNING_P_U32(p, af_en); TUNING_P_U32(p, dehaze_en); TUNING_P_U32(p, dpc_en);
    TUNING_P_U32(p, bnr_en); TUNING_P_U32(p, gic_en); TUNING_P_U32(p, awb_en);
    TUNING_P_U32(p, ccm_en); TUNING_P_U32(p, y_gamma_en); TUNING_P_U32(p, rgb_gamma_en);
    TUNING_P_U32(p, sharpen_en); TUNING_P_U32(p, ynr_en); TUNING_P_U32(p, cnr_en);
    TUNING_P_U32(p, ae_en); TUNING_P_U32(p, hist_en); TUNING_P_U32(p, ce_en);
    TUNING_P_U32(p, md_en); TUNING_P_U32(p, csupp_en); TUNING_P_U32(p, luma_ca_en);
    TUNING_P_U32(p, adj_hue_en); TUNING_P_U32(p, lsc_tab_en); TUNING_P_U32(p, input_format);
}

static void isp_tunning_print_y_gamma(const _Sensor_YGAMMA_MAP *p){    uint32 curve;    uint32 i;    os_printf(KERN_INFO "    .y_gamma = {\r\n");
    os_printf(KERN_INFO "        .local_ygamma_map = {\r\n");
        for (curve = 0; curve < NUM_CURVES; ++curve) {    os_printf(KERN_INFO "            {.bv = %f,\r\n", (double)p->local_ygamma_map[curve].bv);
    os_printf(KERN_INFO "             .packed_lut = {\r\n");
             for (i = 0; i < LUT_SIZE; i += 8) {    os_printf(KERN_INFO "                0x%08X, 0x%08X, 0x%08X, 0x%08X, 0x%08X, 0x%08X, 0x%08X, 0x%08X,\r\n", (unsigned)p->local_ygamma_map[curve].packed_lut[i + 0], (unsigned)p->local_ygamma_map[curve].packed_lut[i + 1], (unsigned)p->local_ygamma_map[curve].packed_lut[i + 2], (unsigned)p->local_ygamma_map[curve].packed_lut[i + 3], (unsigned)p->local_ygamma_map[curve].packed_lut[i + 4], (unsigned)p->local_ygamma_map[curve].packed_lut[i + 5], (unsigned)p->local_ygamma_map[curve].packed_lut[i + 6], (unsigned)p->local_ygamma_map[curve].packed_lut[i + 7]);
             }    os_printf(KERN_INFO "             }},\r\n");
        }    os_printf(KERN_INFO "        },\r\n");
    os_printf(KERN_INFO "    },\r\n");
}
static void isp_tunning_print_rgb_gamma(const uint32 *p, uint32 size){    uint32 i;    uint32 count = size / 4;    os_printf(KERN_INFO "    .rgb_gamma = {\r\n");
    for (i = 0; i + 7 < count; i += 8) {    os_printf(KERN_INFO "        0x%08X, 0x%08X, 0x%08X, 0x%08X, 0x%08X, 0x%08X, 0x%08X, 0x%08X,\r\n", (unsigned)p[i + 0], (unsigned)p[i + 1], (unsigned)p[i + 2], (unsigned)p[i + 3], (unsigned)p[i + 4], (unsigned)p[i + 5], (unsigned)p[i + 6], (unsigned)p[i + 7]);
    }    for (; i < count; ++i) {    os_printf(KERN_INFO "        0x%08X,\r\n", (unsigned)p[i]);
    }    os_printf(KERN_INFO "    },\r\n");
}
static void isp_tunning_print_lhs(const uint32 *data, uint32 size){    uint32 i;    uint32 count = data[0];    uint32 max_count = (size > 8) ? (size - 8) / sizeof(_Sensor_LHS) : 0;    if (count > max_count) count = max_count;    os_printf(KERN_INFO "    .lhs_param = {\r\n");
    os_printf(KERN_INFO "        .local_hue_sat_map = {\r\n");
    for (i = 0; i < count; ++i) {        const _Sensor_LHS *m = &((const _Sensor_LHS *)&data[2])[i];    os_printf(KERN_INFO "            {.region_lower = %u, .region_center = %u, .region_upper = %u, .hue_value = %u, .sat_value = %u},\r\n", (unsigned)m->region_lower, (unsigned)m->region_center, (unsigned)m->region_upper, (unsigned)m->hue_value, (unsigned)m->sat_value);
    }    os_printf(KERN_INFO "        },\r\n");
    os_printf(KERN_INFO "    },\r\n");
}
static void isp_tunning_print_lsc(const uint32 *p, uint32 size){    uint32 group;    uint32 i;    uint32 count = size / 4;    const uint32 group_words = 153;    uint32 group_start;    uint32 group_end;    os_printf(KERN_INFO "    .lsc_tbl = {\r\n");
    for (group = 0; group * group_words < count; ++group) {        group_start = group * group_words;        group_end = group_start + group_words;        if (group_end > count) group_end = count;    os_printf(KERN_INFO "        /* lsc_tbl group %u */\r\n", (unsigned)(group + 1));
        for (i = group_start; i + 7 < group_end; i += 8) {    os_printf(KERN_INFO "            0x%08X, 0x%08X, 0x%08X, 0x%08X, 0x%08X, 0x%08X, 0x%08X, 0x%08X,\r\n", (unsigned)p[i + 0], (unsigned)p[i + 1], (unsigned)p[i + 2], (unsigned)p[i + 3], (unsigned)p[i + 4], (unsigned)p[i + 5], (unsigned)p[i + 6], (unsigned)p[i + 7]);
        }        for (; i < group_end; ++i) {    os_printf(KERN_INFO "            0x%08X,\r\n", (unsigned)p[i]);
        }    }    os_printf(KERN_INFO "    },\r\n");
}


static void isp_tunning_dump_command_data(struct isp_tunnning_dev *p_dev)
{
    if (!p_dev)
        return;
    switch (p_dev->cmd_num)
    {
    case ISP_IOCTL_CMD_SET_AE_BLOCK:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(TYPE_HGISP_CFG_AE))
        {
            isp_tunning_print_begin(p_dev, "TYPE_HGISP_CFG_AE");
            isp_tunning_print_ae((const TYPE_HGISP_CFG_AE *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "TYPE_HGISP_CFG_AE short payload");
        break;
    case ISP_IOCTL_CMD_SET_AWB_BLOCK:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(TYPE_HGISP_CFG_AWB))
        {
            isp_tunning_print_begin(p_dev, "TYPE_HGISP_CFG_AWB");
            isp_tunning_print_awb((const TYPE_HGISP_CFG_AWB *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "TYPE_HGISP_CFG_AWB short payload");
        break;
    case ISP_IOCTL_CMD_SET_CE_BLOCK:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(_Sensor_BV2COLENH))
        {
            isp_tunning_print_begin(p_dev, "_Sensor_BV2COLENH");
            isp_tunning_print_ce((const _Sensor_BV2COLENH *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "_Sensor_BV2COLENH short payload");
        break;
    case ISP_IOCTL_CMD_SET_NR_BLOCK:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(_Sensor_NR))
        {
            isp_tunning_print_begin(p_dev, "_Sensor_NR");
            isp_tunning_print_nr((const _Sensor_NR *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "_Sensor_NR short payload");
        break;
    case ISP_IOCTL_CMD_SHARP_PARAM:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(_Sensor_SHARP))
        {
            isp_tunning_print_begin(p_dev, "_Sensor_SHARP");
            isp_tunning_print_sharp((const _Sensor_SHARP *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "_Sensor_SHARP short payload");
        break;
    case ISP_IOCTL_CMD_WDR_TUNNING:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(TYPE_HGISP_CFG_WDR))
        {
            isp_tunning_print_begin(p_dev, "TYPE_HGISP_CFG_WDR");
            isp_tunning_print_wdr((const TYPE_HGISP_CFG_WDR *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "TYPE_HGISP_CFG_WDR short payload");
        break;
    case ISP_IOCTL_CMD_GAMMA_BY_BV_PARAM:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(_Sensor_GAMMA_BV))
        {
            isp_tunning_print_begin(p_dev, "_Sensor_GAMMA_BV");
            isp_tunning_print_gamma((const _Sensor_GAMMA_BV *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "_Sensor_GAMMA_BV short payload");
        break;
    case ISP_IOCTL_CMD_CCM_ARRAY:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(_Sensor_CCM))
        {
            isp_tunning_print_begin(p_dev, "_Sensor_CCM");
            isp_tunning_print_ccm((const _Sensor_CCM *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "_Sensor_CCM short payload");
        break;
    case ISP_IOCTL_CMD_BLC_PARAM:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(_Sensor_BLC))
        {
            isp_tunning_print_begin(p_dev, "_Sensor_BLC");
            isp_tunning_print_blc((const _Sensor_BLC *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "_Sensor_BLC short payload");
        break;
    case ISP_IOCTL_CMD_CSC_PARAM:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(_Sensor_CSC))
        {
            isp_tunning_print_begin(p_dev, "_Sensor_CSC");
            isp_tunning_print_csc((const _Sensor_CSC *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "_Sensor_CSC short payload");
        break;
    case ISP_IOCTL_CMD_DPC_PARAM:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(_Sensor_DPC))
        {
            isp_tunning_print_begin(p_dev, "_Sensor_DPC");
            isp_tunning_print_dpc((const _Sensor_DPC *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "_Sensor_DPC short payload");
        break;
    case ISP_IOCTL_CMD_GIC_PARAM:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(_Sensor_GIC))
        {
            isp_tunning_print_begin(p_dev, "_Sensor_GIC");
            isp_tunning_print_gic((const _Sensor_GIC *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "_Sensor_GIC short payload");
        break;
    case ISP_IOCTL_CMD_LHS_MAP:
        if (p_dev->p_data && p_dev->cmd_size >= 8)
        {
            isp_tunning_print_begin(p_dev, "lhs_param");
            isp_tunning_print_lhs(p_dev->p_data, p_dev->cmd_size);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "LHS short payload");
        break;
    case ISP_IOCTL_CMD_FUNC_ENABLE:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(struct isp_func_cfg))
        {
            isp_tunning_print_begin(p_dev, "struct isp_func_cfg");
            isp_tunning_print_func_enable((const struct isp_func_cfg *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "struct isp_func_cfg short payload");
        break;
    case ISP_IOCTL_CMD_IMG_MIRROR:
        isp_tunning_print_begin(p_dev, "image mirror");
        os_printf(KERN_INFO "    .enable = %u,\r\n", (unsigned)p_dev->p_data[0]);
        isp_tunning_print_end();
        break;
    case ISP_IOCTL_CMD_IMG_REVERSE:
        isp_tunning_print_begin(p_dev, "image reverse");
        os_printf(KERN_INFO "    .enable = %u,\r\n", (unsigned)p_dev->p_data[0]);
        isp_tunning_print_end();
        break;
    case ISP_IOCTL_CMD_FPS_OPT:
        isp_tunning_print_begin(p_dev, "fps option");
        os_printf(KERN_INFO "    .fps = %f,\r\n", (double)*(float *)p_dev->p_data);
        isp_tunning_print_end();
        break;
    case ISP_IOCTL_CMD_SETTING_BAYER_PATTEN:
        isp_tunning_print_begin(p_dev, "bayer pattern");
        os_printf(KERN_INFO "    .bayer_pattern = %u,\r\n", (unsigned)p_dev->p_data[0]);
        isp_tunning_print_end();
        break;
    case ISP_IOCTL_CMD_SET_SENSOR_REG:
        isp_tunning_print_begin(p_dev, "sensor register");
        os_printf(KERN_INFO "    .reg = %u,\r\n", (unsigned)p_dev->p_data[0]);
        os_printf(KERN_INFO "    .value = %u,\r\n", (unsigned)p_dev->p_data[1]);
        isp_tunning_print_end();
        break;
    case ISP_IOCTL_CMD_USER_CMD:
        isp_tunning_print_begin(p_dev, "user command");
        os_printf(KERN_INFO "    .data0 = %u,\r\n", (unsigned)p_dev->p_data[0]);
        os_printf(KERN_INFO "    .data1 = %u,\r\n", (unsigned)p_dev->p_data[1]);
        os_printf(KERN_INFO "    .data2 = %u,\r\n", (unsigned)p_dev->p_data[2]);
        os_printf(KERN_INFO "    .data3 = %u,\r\n", (unsigned)p_dev->p_data[3]);
        isp_tunning_print_end();
        break;
    case ISP_IOCTL_CMD_Y_GAMMA_TUNNING:
        if (p_dev->p_data && p_dev->cmd_size >= sizeof(_Sensor_YGAMMA_MAP))
        {
            isp_tunning_print_begin(p_dev, "y_gamma");
            isp_tunning_print_y_gamma((const _Sensor_YGAMMA_MAP *)p_dev->p_data);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "Y Gamma short payload");
        break;
    case ISP_IOCTL_CMD_RGB_GAMMA_TUNNING:
        if (p_dev->p_data && p_dev->cmd_size >= 8)
        {
            isp_tunning_print_begin(p_dev, "rgb_gamma");
            isp_tunning_print_rgb_gamma(p_dev->p_data, p_dev->cmd_size);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "RGB Gamma short payload");
        break;
    case ISP_IOCTL_CMD_LSC_TUNNING:
        if (p_dev->p_data && p_dev->cmd_size >= 4)
        {
            isp_tunning_print_begin(p_dev, "lsc_tbl");
            isp_tunning_print_lsc(p_dev->p_data, p_dev->cmd_size);
            isp_tunning_print_end();
        }
        else
            isp_tunning_print_words(p_dev, "LSC short payload");
        break;
    case ISP_IOCTL_CMD_GET_Y_GAMMA:
    case ISP_IOCTL_CMD_GET_SENSOR_YGAMMA:
    case ISP_IOCTL_CMD_GET_RGB_GAMMA:
    case ISP_IOCTL_CMD_GET_LSC:
    case ISP_IOCTL_CMD_DUMP_SRAM_PARAM:
    case ISP_IOCTL_CMD_DUMP_REG_PARAM:
    case ISP_IOCTL_CMD_GET_IMG:
    case ISP_IOCTL_CMD_GET_SENSOR_RAW:
    case ISP_IOCTL_CMD_GET_YUV_DATA:
    case ISP_IOCTL_CMD_GET_ISP_STATUS_INFO:
    case ISP_IOCTL_CMD_GET_AWB_GAIN:
    case ISP_IOCTL_CMD_GET_SENSOR_REG:
        isp_tunning_print_begin(p_dev, "read request");
        os_printf(KERN_INFO "    .command = %u,\r\n", (unsigned)p_dev->cmd_num);
        os_printf(KERN_INFO "    .channel = %u,\r\n", (unsigned)p_dev->cmd_channel);
        isp_tunning_print_end();
        break;
    default:
        isp_tunning_print_words(p_dev, "raw command data");
        break;
    }
}

#endif

void isp_tunning_thread(void *dev)
{
    uint32       ret_val       = 0;
    uint8        response_flag = 1;
    scatter_data dump_data;
    struct isp_tunnning_dev *p_dev    = (struct isp_tunnning_dev *)dev;

    os_memset(&dump_data, 0, sizeof(scatter_data));
    while(1)
    {
        response_flag = 1;
        os_sema_down((void *)&p_dev->usb_cmd_sema, -1);
        
#if ISP_TUNNING_CMD_DUMP_EN
        isp_tunning_dump_command_data(p_dev);
#endif
        switch (p_dev->cmd_num)
        {

            case ISP_IOCTL_CMD_SET_AE_BLOCK:
                ret_val = isp_ae_block_config(p_dev->p_isp, p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_SET_AWB_BLOCK:
                ret_val = isp_awb_block_config(p_dev->p_isp, p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_SET_CE_BLOCK:
                ret_val = isp_ce_block_config(p_dev->p_isp, p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_SET_NR_BLOCK:
                ret_val = isp_nr_block_config(p_dev->p_isp, p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_CCM_ARRAY:
                isp_ccm_config(p_dev->p_isp, (void *)p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_BLC_PARAM:
                isp_blc_config(p_dev->p_isp, (void *)p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_CSC_PARAM:
                isp_csc_config(p_dev->p_isp, (void *)p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_DPC_PARAM:
                isp_dpc_config(p_dev->p_isp, (void *)p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_SHARP_PARAM:
                isp_sharp_param(p_dev->p_isp, (uint32)p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_GIC_PARAM:
                isp_gic_init(p_dev->p_isp, (uint32)p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_LHS_MAP:
                isp_lhs_map(p_dev->p_isp, p_dev->p_data[0], p_dev->p_data[1], (uint32)&p_dev->p_data[2], p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_WDR_TUNNING:
                isp_wdr_tunning(p_dev->p_isp, (uint32)p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_GAMMA_BY_BV_PARAM:
                isp_gamma_by_bv_param(p_dev->p_isp, (uint32)p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_FUNC_ENABLE:
                ret_val = isp_sensor_func_enable(p_dev->p_isp, p_dev->cmd_channel, (uint32)p_dev->p_data[0]);
                break;

            case ISP_IOCTL_CMD_CONFIG_SRAM_PARAM:
                isp_sensor_sram_param_config(p_dev->p_isp, p_dev->cmd_channel, (uint32)p_dev->p_data);
                break;

            case ISP_IOCTL_CMD_Y_GAMMA_TUNNING:
                isp_y_gamma_tunning(p_dev->p_isp, (uint32)p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_RGB_GAMMA_TUNNING:
                isp_rgb_gamma_tunning(p_dev->p_isp, (uint32)p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_LSC_TUNNING:
                isp_lsc_tunning(p_dev->p_isp, (uint32)p_dev->p_data, p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_IMG_MIRROR:
                isp_mirror_enable(p_dev->p_isp, p_dev->p_data[0], p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_IMG_REVERSE:
                isp_reverse_enable(p_dev->p_isp, p_dev->p_data[0], p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_FPS_OPT:
                {
                    float value = *(float *)p_dev->p_data;
                    isp_sensor_fps_opt(p_dev->p_isp, value, p_dev->cmd_channel);
                }
                break;

            case ISP_IOCTL_CMD_SETTING_BAYER_PATTEN:
                isp_setting_bayer_patten(p_dev->p_isp, p_dev->p_data[0], p_dev->cmd_channel);
                break;

            case ISP_IOCTL_CMD_GET_Y_GAMMA:
            case ISP_IOCTL_CMD_GET_SENSOR_YGAMMA:
            case ISP_IOCTL_CMD_GET_RGB_GAMMA:
            case ISP_IOCTL_CMD_GET_LSC:
            case ISP_IOCTL_CMD_DUMP_SRAM_PARAM:
            case ISP_IOCTL_CMD_DUMP_REG_PARAM:
                ret_val = isp_ioctl(p_dev->p_isp, p_dev->cmd_num, p_dev->cmd_channel, (uint32)&dump_data);
                //os_printf("%s %d dump addr :%08x dump_data : %08x\r\n", __func__, __LINE__, (uint32)dump_data.addr, dump_data.size);
                if (!ret_val)       isp_tunning_dump_data(p_dev, (uint32)dump_data.addr, dump_data.size);
                response_flag = 0;
                break;

            case ISP_IOCTL_CMD_GET_IMG:
                p_dev->v_msi->enable = 1;
                ret_val = isp_tunning_get_img(p_dev);
                response_flag = 0;
                break;

            case ISP_IOCTL_CMD_GET_SENSOR_RAW:
                isp_tunning_get_raw(p_dev);
                response_flag = 0;
                break;

            case ISP_IOCTL_CMD_GET_YUV_DATA:
                isp_tuning_get_yuv_data(p_dev);
                response_flag = 0;
                break;

            case ISP_IOCTL_CMD_GET_ISP_STATUS_INFO:
            {
                ISP_STATUS_INFO p_ch_info = {0};
                isp_get_isp_status_info(p_dev->p_isp,&p_ch_info,p_dev->cmd_channel);
                isp_tunning_dump_data(p_dev, (uint32)&p_ch_info, sizeof(ISP_STATUS_INFO));
                response_flag = 0;
                break;
            }

            case ISP_IOCTL_CMD_GET_AWB_GAIN:
            {
                uint32 awb_gain[2] = {0};
                isp_get_awb_rb_gain(p_dev->p_isp, awb_gain, p_dev->cmd_channel);
                isp_tunning_dump_data(p_dev, (uint32)awb_gain, sizeof(awb_gain));
                response_flag = 0;
                break;
            }

            /* sensor i2c 寄存器读写 */
            case ISP_IOCTL_CMD_GET_SENSOR_REG:
            {
                uint8 ret = isp_read_sensor_reg(p_dev->p_isp,p_dev->p_data[0],p_dev->cmd_channel);
                isp_tunning_dump_data(p_dev, (uint32)&ret, SENSOR_REG_WIDTH_8);
                response_flag = 0;
                break;
            }

            case ISP_IOCTL_CMD_SET_SENSOR_REG:
                isp_write_sensor_reg(p_dev->p_isp, p_dev->p_data[0], p_dev->p_data[1],p_dev->cmd_channel);
                break;

            /* 上位机自定义命令（AT 风格） */
            case ISP_IOCTL_CMD_USER_CMD:
                if (p_dev->p_data)
                    isp_user_cmd_debug(p_dev->p_data[0], p_dev->p_data[1], p_dev->p_data[2], p_dev->p_data[3]);
                break;

            default:
                os_printf("tunning get cmd type : %d err type : %d!\r\n", p_dev->cmd_num, ret_val);
                break;
        }
        if (p_dev->p_data) {
            isp_tunning_data_free(p_dev->p_data);
            p_dev->p_data = NULL;
        }
        if (response_flag)
            isp_tunning_response(p_dev, ret_val);
        if (p_dev->transport == ISP_TRANSPORT_NET) {
            os_sema_up(&p_dev->net_cmd_done);
        }
        os_sema_up(&p_dev->cmd_idle);
    }
}

void isp_tunning_get_img_msi_create(struct isp_tunnning_dev *p_dev, enum tunning_img_type type)
{
    if (type)
    {
        p_dev->video_msi =  msi_find("auto-h264", 1);
    } else {
        p_dev->video_msi = msi_find("auto-jpg", 1);
    }

    if (p_dev->video_msi)
    {
        p_dev->v_msi = msi_new(TUNNING_IMG_MSI,1,NULL);
        if (p_dev->v_msi)
        {
            // p_dev->v_msi->enable = 1;
            msi_add_output(p_dev->video_msi, NULL, TUNNING_IMG_MSI);
        } else {
            p_dev->video_msi = NULL;
            p_dev->v_msi     = NULL;
        }
    } else {
        p_dev->video_msi = NULL;
        p_dev->v_msi     = NULL;
    }
}

/* YUV 数据源取自 scale3 预览 msi(preview_scale3), 单独给 tunning 挂一个消费者 msi */
void isp_tunning_yuv_msi_create(struct isp_tunnning_dev *p_dev)
{
    p_dev->yuv_msi_src = msi_find("preview_scale3", 1);
    if (p_dev->yuv_msi_src)
    {
        p_dev->yuv_msi = msi_new(TUNNING_YUV_MSI, 1, NULL);
        if (p_dev->yuv_msi)
        {
            msi_add_output(p_dev->yuv_msi_src, NULL, TUNNING_YUV_MSI);
        } else {
            p_dev->yuv_msi_src = NULL;
        }
    } else {
        p_dev->yuv_msi = NULL;
    }
}

void isp_tunning_init(uint32 img_w, uint32 img_h)
{
    rt_ssize_t cdc_usb_write(rt_device_t dev, rt_off_t pos, const void *buffer, rt_size_t size);
    isp_tunning = os_zalloc(sizeof(struct isp_tunnning_dev));
    if (isp_tunning == NULL)
    {
        os_printf(KERN_ERR"%s %d isp_tunning_dev malloc err\r\n", __func__, __LINE__);
        return;
    }
    os_sema_init(&isp_tunning->usb_write_sema, 0);
    os_sema_init(&isp_tunning->usb_cmd_sema  , 0);
    os_sema_init(&isp_tunning->cmd_idle      , 1);
    os_sema_init(&isp_tunning->net_cmd_done  , 0);
    os_mutex_init(&isp_tunning->cmd_mutex);
    isp_tunning->tunning_head = 0xb103;
    isp_tunning->tunning_succ = 0x55aa;
    isp_tunning->tunning_err  = 0x5a5a;
    isp_tunning->p_isp        = (struct isp_device  *)dev_get(HG_ISP_DEVID);
    isp_tunning->p_dual       = (struct dual_device *)dev_get(HG_DUALORG_DEVID);
    isp_tunning->p_vpp        = (struct vpp_device *) dev_get(HG_VPP_DEVID);
#if ISP_TUNNING_USE_CDC
    isp_tunning->write_handle = cdc_usb_write;
#else
    isp_tunning->write_handle = NULL;
#endif

    isp_tunning_get_img_msi_create(isp_tunning, TUNNING_IMG_JPEG);

    if ((isp_tunning->p_isp == NULL) || (isp_tunning->p_dual == NULL) || (isp_tunning->video_msi == NULL))
    {
        os_printf(KERN_ERR"%s %d get device isp:%08x dual:%08x msi:%08x err\r\n", __func__, __LINE__, (uint32)isp_tunning->p_isp, (uint32)isp_tunning->p_dual, (uint32)isp_tunning->video_msi);
        os_free(isp_tunning);
        isp_tunning = NULL;
        return;
    }

    isp_tunning_yuv_msi_create(isp_tunning);
    if (isp_tunning->yuv_msi == NULL)
    {
        os_printf(KERN_ERR"isp tuning get yuv data unsupport\r\n");
    }
    os_task_create("isp_tunning_demo", isp_tunning_thread, (void *)isp_tunning, OS_TASK_PRIORITY_NORMAL, 0, NULL, 1024);
#if ISP_TUNNING_USE_NET
    if (isp_net_server_start(9000) < 0)
        os_printf("isp network server start failed\r\n");
    else
        os_printf("isp network server started on TCP port 9000\r\n");
#endif

}
#endif


