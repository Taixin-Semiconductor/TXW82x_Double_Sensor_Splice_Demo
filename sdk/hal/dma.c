#include "typesdef.h"
#include "list.h"
#include "errno.h"
#include "dev.h"
#include "hal/dma.h"
#include "osal/string.h"

int32 dma_pause(struct dma_device *dma, uint32 ch)
{
    if (dma && ((const struct dma_hal_ops *)dma->dev.ops)->pause) {
        return ((const struct dma_hal_ops *)dma->dev.ops)->pause(dma, ch);
    }
    return RET_ERR;
}

int32 dma_resume(struct dma_device *dma, uint32 ch)
{
    if (dma && ((const struct dma_hal_ops *)dma->dev.ops)->resume) {
        return ((const struct dma_hal_ops *)dma->dev.ops)->resume(dma, ch);
    }
    return RET_ERR;
}

#pragma GCC push_options
#pragma GCC optimize ("O3")

#define SYS_DCACHE_LINE_SIZE      32UL

void dma_memcpy(struct dma_device *dma, void *dst, const void *src, uint32 n)
{
    uint8  dma_buf[SYS_DCACHE_LINE_SIZE*2];
    uint8  *s, *d;
    uint32 head_len, tail_len, dma_len;
    uint32 addr;
    struct dma_xfer_data xfer_data;

    ASSERT(dma && ((const struct dma_hal_ops *)dma->dev.ops)->xfer);

    if (n == 0) {
        return;
    }

    /* Keep xfer_data.dest 32-byte aligned. */
    head_len = ((SYS_DCACHE_LINE_SIZE) - ((uint32)dst & (SYS_DCACHE_LINE_SIZE-1))) & (SYS_DCACHE_LINE_SIZE-1);

    /* Keep xfer_data.element_num a multiple of 32 bytes. */
    dma_len = 0;
    tail_len = 0;
    if (n > head_len) {
        dma_len  = (n - head_len) & ~(SYS_DCACHE_LINE_SIZE-1);
        tail_len = n - head_len - dma_len;
    }

    if (dma_len == 0) {
        memcpy(dst, src, n);
        return;
    }

    if (head_len) {
        memcpy(dma_buf, src, head_len);
    }
    if (tail_len) {
        memcpy(dma_buf + head_len, (const uint8 *)src + head_len + dma_len, tail_len);
    }

    s = (uint8 *)src + head_len;
    d = (uint8 *)dst + head_len;

    if (head_len) {
        memcpy(dst, dma_buf, head_len);
    }
    if (tail_len) {
        memcpy((uint8 *)dst + head_len + dma_len, dma_buf + head_len, tail_len);
    }

    if (IS_PSRAM_ADDR(s)) {
        addr = (uint32)s & (~(SYS_DCACHE_LINE_SIZE-1));
        sys_dcache_clean_range((void *)addr, (int32_t)s + dma_len - (int32_t)addr);
    }

    if (IS_PSRAM_ADDR(d)) {
        sys_dcache_invalid_range((void *)d, dma_len);
    }

    xfer_data.dest              = (uint32)d;
    xfer_data.src               = (uint32)s;
    xfer_data.element_per_width = DMA_SLAVE_BUSWIDTH_1_BYTE;
    xfer_data.element_num       = dma_len;
    xfer_data.dir               = (IS_FLASH_ADDR(src) || IS_FLASH_ADDR(dst)) ? DMA_XFER_DIR_M2D : DMA_XFER_DIR_M2M;
    xfer_data.src_addr_mode     = DMA_XFER_MODE_INCREASE;
    xfer_data.dst_addr_mode     = DMA_XFER_MODE_INCREASE;
    xfer_data.dst_id            = 0;
    xfer_data.src_id            = 0;
    xfer_data.irq_hdl           = NULL;
    xfer_data.irq_data          = 0;
    xfer_data.endian            = 0;

    ((const struct dma_hal_ops *)dma->dev.ops)->xfer(dma, &xfer_data);
}

void dma_memcpy_callback(struct dma_device *dma, void *dst, const void *src, uint32 n, dma_irq_hdl cb_hdl)
{
    uint8  dma_buf[SYS_DCACHE_LINE_SIZE*2];
    uint8  *s, *d;
    uint32 head_len, tail_len, dma_len;
    uint32 addr;
    struct dma_xfer_data xfer_data;

    if (n == 0) {
        if (cb_hdl) {
            cb_hdl(dma, (uint32)-1, DMA_IRQ_TYPE_DONE, 0);
        }
        return;
    }

    /* Keep xfer_data.dest 32-byte aligned. */
    head_len = ((SYS_DCACHE_LINE_SIZE) - ((uint32)dst & (SYS_DCACHE_LINE_SIZE-1))) & (SYS_DCACHE_LINE_SIZE-1);

    /* Keep xfer_data.element_num a multiple of 32 bytes. */
    dma_len = 0;
    tail_len = 0;
    if (n > head_len) {
        dma_len  = (n - head_len) & ~(SYS_DCACHE_LINE_SIZE-1);
        tail_len = n - head_len - dma_len;
    }

    if (dma_len == 0) {
        memcpy(dst, src, n);
        if (cb_hdl) {
            cb_hdl(dma, (uint32)-1, DMA_IRQ_TYPE_DONE, 0);
        }
        return;
    }
    
    ASSERT(dma && ((const struct dma_hal_ops *)dma->dev.ops)->xfer);

    if (head_len) {
        memcpy(dma_buf, src, head_len);
    }
    if (tail_len) {
        memcpy(dma_buf + head_len, (const uint8 *)src + head_len + dma_len, tail_len);
    }

    s = (uint8 *)src + head_len;
    d = (uint8 *)dst + head_len;

    /* Complete the non-DMA head/tail before starting the async transfer so
     * the completion callback always observes the full destination range. */
    if (head_len) {
        memcpy(dst, dma_buf, head_len);
    }
    if (tail_len) {
        memcpy((uint8 *)dst + head_len + dma_len, dma_buf + head_len, tail_len);
    }

    if (IS_PSRAM_ADDR(s)) {
        addr = (uint32)s & (~(SYS_DCACHE_LINE_SIZE-1));
        sys_dcache_clean_range((void *)addr, (int32_t)s + dma_len - (int32_t)addr);
    }

    if (IS_PSRAM_ADDR(d)) {
        sys_dcache_invalid_range((void *)d, dma_len);
    }

    xfer_data.dest              = (uint32)d;
    xfer_data.src               = (uint32)s;
    xfer_data.element_per_width = DMA_SLAVE_BUSWIDTH_1_BYTE;
    xfer_data.element_num       = dma_len;
    xfer_data.dir               = (IS_FLASH_ADDR(src) || IS_FLASH_ADDR(dst)) ? DMA_XFER_DIR_M2D : DMA_XFER_DIR_M2M;
    xfer_data.src_addr_mode     = DMA_XFER_MODE_INCREASE;
    xfer_data.dst_addr_mode     = DMA_XFER_MODE_INCREASE;
    xfer_data.dst_id            = 0;
    xfer_data.src_id            = 0;
    xfer_data.irq_hdl           = cb_hdl;
    xfer_data.irq_data          = 0;
    xfer_data.endian            = 0;

    ((const struct dma_hal_ops *)dma->dev.ops)->xfer(dma, &xfer_data);
}

void dma_memcpy_no_cache(struct dma_device *dma, void *dst, const void *src, uint32 n)
{
    //uint8  dma_buf[64];
    uint8  *s,*d;
    //uint8  *s1,*d1,*s2,*d2;
    //uint32 i = 0;
    uint32 addr;
    ASSERT(dma && ((const struct dma_hal_ops *)dma->dev.ops)->xfer);
    
    struct dma_xfer_data xfer_data;

    s = (uint8 *)src;
    d = (uint8 *)dst;

    xfer_data.dest              = (uint32)d;
    xfer_data.src               = (uint32)s;
    xfer_data.element_per_width = DMA_SLAVE_BUSWIDTH_1_BYTE;
    xfer_data.element_num       = n;
    xfer_data.dir               = (IS_FLASH_ADDR(src) || IS_FLASH_ADDR(dst)) ? DMA_XFER_DIR_M2D : DMA_XFER_DIR_M2M;
    xfer_data.src_addr_mode     = DMA_XFER_MODE_INCREASE;
    xfer_data.dst_addr_mode     = DMA_XFER_MODE_INCREASE;
    xfer_data.dst_id            = 0;
    xfer_data.src_id            = 0;
    xfer_data.irq_hdl           = NULL;
    xfer_data.endian            = 0;
    addr = (uint32)s;

    ((const struct dma_hal_ops *)dma->dev.ops)->only_hw_xfer(dma, &xfer_data);
}

void dma_memcpy_no_cache_callback(struct dma_device *dma, void *dst, const void *src, uint32 n, dma_irq_hdl cb_hdl)
{
    //uint8  dma_buf[64];
    uint8  *s,*d;
    //uint8  *s1,*d1,*s2,*d2;
    //uint32 i = 0;
    uint32 addr;
    
    struct dma_xfer_data xfer_data;
    
    if (n == 0) {
        if (cb_hdl) {
            cb_hdl(dma, (uint32)-1, DMA_IRQ_TYPE_DONE, 0);
        }
        return;
    }
    ASSERT(dma && ((const struct dma_hal_ops *)dma->dev.ops)->xfer);

    s = (uint8 *)src;
    d = (uint8 *)dst;

    xfer_data.dest              = (uint32)d;
    xfer_data.src               = (uint32)s;
    xfer_data.element_per_width = DMA_SLAVE_BUSWIDTH_1_BYTE;
    xfer_data.element_num       = n;
    xfer_data.dir               = (IS_FLASH_ADDR(src) || IS_FLASH_ADDR(dst)) ? DMA_XFER_DIR_M2D : DMA_XFER_DIR_M2M;
    xfer_data.src_addr_mode     = DMA_XFER_MODE_INCREASE;
    xfer_data.dst_addr_mode     = DMA_XFER_MODE_INCREASE;
    xfer_data.dst_id            = 0;
    xfer_data.src_id            = 0;
    xfer_data.irq_hdl           = cb_hdl;
    xfer_data.endian            = 0;
    addr = (uint32)s;

    ((const struct dma_hal_ops *)dma->dev.ops)->only_hw_xfer(dma, &xfer_data);
}

void dma_memset_word(struct dma_device *dma, void *dst, uint32 c, uint32 n)
{
    uint32 val = c;
    uint8 *d, *d1 = (uint8 *)dst, *d2;
    uint32 i = 0;
    uint32 size  = 0;
    uint32 head_len, tail_len, dma_len;
    struct dma_xfer_data xfer_data;

    ASSERT(dma && ((const struct dma_hal_ops *)dma->dev.ops)->xfer);

    if (n == 0) {
        return;
    }

    /* Keep xfer_data.dest 32-byte aligned. */
    head_len = ((SYS_DCACHE_LINE_SIZE) - ((uint32)dst & (SYS_DCACHE_LINE_SIZE-1))) & (SYS_DCACHE_LINE_SIZE-1);

    /* Keep xfer_data.element_num a multiple of 32 bytes. */
    dma_len = 0;
    tail_len = 0;
    if (n > head_len) {
        dma_len  = (n - head_len) & ~(SYS_DCACHE_LINE_SIZE-1);
        tail_len = n - head_len - dma_len;
    }

    if (dma_len == 0) {
        i    = (uint32)dst % 4;
        size = i + n;
        for (; i < size; i++) {
            *d1++ = (val >> ((i % 4) << 3));
        }
        return;
    }

    d  = (uint8 *)dst + head_len;
    d2 = (uint8 *)dst + head_len + dma_len;

    if (IS_PSRAM_ADDR(d)) {
        sys_dcache_invalid_range((void *)d, dma_len);
    }

    xfer_data.dest              = (uint32)d;
    xfer_data.src               = (uint32)&val;
    xfer_data.element_per_width = DMA_SLAVE_BUSWIDTH_1_BYTE;
    xfer_data.element_num       = dma_len;
    xfer_data.dir               = DMA_XFER_DIR_M2M;
    xfer_data.src_addr_mode     = DMA_XFER_MODE_RECYCLE;
    xfer_data.dst_addr_mode     = DMA_XFER_MODE_INCREASE;
    xfer_data.dst_id            = 0;
    xfer_data.src_id            = 0;
    xfer_data.irq_hdl           = NULL;
    xfer_data.irq_data          = 0;
    xfer_data.endian            = 0;

    ((const struct dma_hal_ops *)dma->dev.ops)->xfer(dma, &xfer_data);

    i    = (uint32)dst % 4;
    size = i + head_len;
    for (; i < size; i++) {
        *d1++ = (val >> ((i % 4) << 3));
    }

    i    = (uint32)d2 % 4;
    size = i + tail_len;
    for (; i < size; i++) {
        *d2++ = (val >> ((i % 4) << 3));
    }
}

void dma_memset(struct dma_device *dma, void *dst, uint8 c, uint32 n)
{
    uint32 val = c | (c<<8) | (c<<16) | (c<<24);
    dma_memset_word(dma, dst, val, n);
}

#pragma GCC pop_options
static int32 dma_memcpy_endian_cpu(void *dst, const void *src, uint32 n, enum dma_endian_type type)
{
    uint32 i;
    uint8 *d = (uint8 *)dst;
    const uint8 *s = (const uint8 *)src;

    switch (type)
    {
        case DMA_ENDIAN_TYPE_NO_OVERTURN:
            memcpy(dst, src, n);
            return RET_OK;

        case DMA_ENDIAN_TYPE_16BIT_OVERTURN:
            if (n % 2 != 0) {
                os_printf("dma memcpy size : %d endian: %d err\r\n", n, type);
                return RET_ERR;
            }
            for (i = 0; i < n; i += 2) {
                uint8 b0 = s[i];
                uint8 b1 = s[i + 1];
                d[i]     = b1;
                d[i + 1] = b0;
            }
            return RET_OK;

        case DMA_ENDIAN_TYPE_32BIT_OVERTURN:
            if (n % 4 != 0) {
                os_printf("dma memcpy size : %d endian: %d err\r\n", n, type);
                return RET_ERR;
            }
            for (i = 0; i < n; i += 4) {
                uint8 b0 = s[i];
                uint8 b1 = s[i + 1];
                uint8 b2 = s[i + 2];
                uint8 b3 = s[i + 3];
                d[i]     = b3;
                d[i + 1] = b2;
                d[i + 2] = b1;
                d[i + 3] = b0;
            }
            return RET_OK;

        default:
            os_printf("dma memcpy endian type err!");
            return RET_ERR;
    }
}

void dma_memcpy_endian(struct dma_device *dma, void *dst, const void *src, uint32 n, enum dma_endian_type type)
{
    uint32 dma_buf[16];
    uint8  *s, *d;
    uint32 addr, head_len, tail_len, dma_len;
    struct dma_xfer_data xfer_data;
    ASSERT(dma && ((const struct dma_hal_ops *)dma->dev.ops)->xfer);

    if (n == 0) {
        return;
    }

    switch (type)
    {
        case DMA_ENDIAN_TYPE_NO_OVERTURN:
            dma_memcpy(dma, dst, src, n);
            return;

        case DMA_ENDIAN_TYPE_16BIT_OVERTURN:
            if (n % 2 != 0) {
                os_printf("dma memcpy size : %d endian: %d err\r\n", n, type);
                return;
            }
            break;

        case DMA_ENDIAN_TYPE_32BIT_OVERTURN:
            if (n % 4 != 0) {
                os_printf("dma memcpy size : %d endian: %d err\r\n", n, type);
                return;
            }
            break;

        default:
            os_printf("dma memcpy endian type err!");
            return;
    }

    /* Keep xfer_data.dest 32-byte aligned. */
    head_len = ((SYS_DCACHE_LINE_SIZE) - ((uint32)dst & (SYS_DCACHE_LINE_SIZE-1))) & (SYS_DCACHE_LINE_SIZE-1);

    /* Keep xfer_data.element_num a multiple of 32 bytes. */
    dma_len = 0;
    tail_len = 0;
    if (n > head_len) {
        dma_len  = (n - head_len) & ~(SYS_DCACHE_LINE_SIZE-1);
        tail_len = n - head_len - dma_len;
    }

    if (dma_len == 0) {
        dma_memcpy_endian_cpu(dst, src, n, type);
        return;
    }

    /* Keep both endpoint and endpoint length on endian element boundaries. */
    if (((type == DMA_ENDIAN_TYPE_16BIT_OVERTURN) &&
         ((((uint32)src & 0x1) != 0) || (head_len & 1))) ||
        ((type == DMA_ENDIAN_TYPE_32BIT_OVERTURN) &&
         ((((uint32)src & 0x3) != 0) || (head_len & 3)))) {
        dma_memcpy_endian_cpu(dst, src, n, type);
        return;
    }

    if ((head_len && (dma_memcpy_endian_cpu(dma_buf, src, head_len, type) != RET_OK)) ||
        (tail_len && (dma_memcpy_endian_cpu(dma_buf + head_len,
                                            (const uint8 *)src + head_len + dma_len,
                                            tail_len, type) != RET_OK))) {
        dma_memcpy_endian_cpu(dst, src, n, type);
        return;
    }

    s = (uint8 *)src + head_len;
    d = (uint8 *)dst + head_len;

    if (IS_PSRAM_ADDR(s)) {
        addr = (uint32)s & (~(SYS_DCACHE_LINE_SIZE-1));
        sys_dcache_clean_range((void *)addr, (int32_t)s + dma_len - (int32_t)addr);
    }

    if (IS_PSRAM_ADDR(d)) {
        sys_dcache_invalid_range((void *)d, dma_len);
    }

    xfer_data.dest              = (uint32)d;
    xfer_data.src               = (uint32)s;
    xfer_data.element_per_width = DMA_SLAVE_BUSWIDTH_1_BYTE;
    xfer_data.element_num       = dma_len;
    xfer_data.dir               = (IS_FLASH_ADDR(src) || IS_FLASH_ADDR(dst)) ? DMA_XFER_DIR_M2D : DMA_XFER_DIR_M2M;
    xfer_data.src_addr_mode     = DMA_XFER_MODE_INCREASE;
    xfer_data.dst_addr_mode     = DMA_XFER_MODE_INCREASE;
    xfer_data.dst_id            = 0;
    xfer_data.src_id            = 0;
    xfer_data.irq_hdl           = NULL;
    xfer_data.irq_data          = 0;
    xfer_data.endian            = type;

    ((const struct dma_hal_ops *)dma->dev.ops)->xfer(dma, &xfer_data);

    if (head_len) {
        memcpy(dst, dma_buf, head_len);
    }
    if (tail_len) {
        memcpy((uint8 *)dst + head_len + dma_len, dma_buf + head_len, tail_len);
    }
}

int32 dma_xfer(struct dma_device *dma, struct dma_xfer_data *data)
{
    if (dma && ((const struct dma_hal_ops *)dma->dev.ops)->xfer) {
        return ((const struct dma_hal_ops *)dma->dev.ops)->xfer(dma, data);
    }
    return RET_ERR;
}

int32 dma_status(struct dma_device *dma, uint32 ch)
{
    if (dma && ((const struct dma_hal_ops *)dma->dev.ops)->get_status) {
        return ((const struct dma_hal_ops *)dma->dev.ops)->get_status(dma, ch);
    }
    return RET_ERR;
}

int32 dma_stop(struct dma_device *dma, uint32 ch)
{
    if (dma && ((const struct dma_hal_ops *)dma->dev.ops)->stop) {
        return ((const struct dma_hal_ops *)dma->dev.ops)->stop(dma, ch);
    }
    return RET_ERR;
}

int32 dma_ioctl(struct dma_device *dma, uint32 cmd, int32 param1, int32 param2)
{
    if (dma && ((const struct dma_hal_ops *)dma->dev.ops)->ioctl) {
        return ((const struct dma_hal_ops *)dma->dev.ops)->ioctl(dma, cmd, param1, param2);
    }
    return RET_ERR;
}
