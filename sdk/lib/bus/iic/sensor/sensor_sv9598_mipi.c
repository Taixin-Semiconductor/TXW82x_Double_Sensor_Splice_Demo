#include "sys_config.h"
#include "typesdef.h"
#include "lib/video/dvp/cmos_sensor/csi.h"
#include "tx_platform.h"
#include "list.h"
#include "dev.h"
#include "hal/isp.h"


#if DEV_SENSOR_SV9598


SENSOR_INIT_SECTION const unsigned char SV9598InitTable[CMOS_INIT_LEN]=
{

	//SV9598 top registers  
	0x01,0x00, 
	0x02,0x00, 
	0x02,0x00,
	0x07,0x84, 
	0x08,0x40,
	0x0C,0x0E,  //PLL PRE		Fref=Xclk/0x0c[3:0]
	0x0D,0x9D,  //PLL LOOP low bits
	0x0E,0x17,  //Bit[0],PLL LOOP high bits		FPLL=Fref*[0x0e：0x0D]
	0x0F,0x1B, 
	0x11,0x30,
	0x20,0x81,
	0x21,0x7F,
	0x22,0xF0,
	0x23,0x02,
	0x24,0xEE,
	0x25,0x02,
	0x26,0xA0,
	0x27,0x03,
	0x30,0x07,
	0x31,0x38,
	0x32,0x07,
	0x33,0x14,
	0x34,0x07,
	0x35,0x38,
	0x36,0x06,
	0x37,0x38,
	0x38,0x06,
	0x39,0x38,
	0x3A,0x06,
	0x3B,0x02,
	0x3C,0x1D,
	0x3D,0x5D,
	0x3E,0xC6,
	0x3F,0x04,  
	0x40,0x07,
	0x41,0x01,
	0x42,0x20,
	0x43,0x04,
	0x44,0x03,
	0x45,0x01,
	0x46,0xA5,
	0x47,0x39,
	0x48,0x46,
	0x49,0xAA,
	0x4A,0xB7,
	0x4B,0x00,
	0x4C,0x01,
	0x4D,0x02,
	0x4E,0x04,
	0x4F,0x10,
	0x50,0x1D,
	0x51,0x1E,
	0x52,0x20,
	0x53,0x2C,
	0x54,0x02,
	0x55,0x05,
	0x56,0x0F,
	0x57,0x11,
	0x58,0x1B,
	0x59,0x21,
	0x5A,0x2B,
	0x5B,0x2D,
	0x5C,0x37,
	0x5D,0x5A,
	0x5E,0x50,
	0x5F,0x5A,
	0x60,0x50,
	0x61,0xA3,
	0x62,0xA7,
	0x63,0xA9,
	0x64,0xA5,
	0x65,0xE4,
	0x66,0xE5,
	0x67,0x70,
	0x68,0xD0,
	0x69,0x08,
	0x6A,0x01,
	0x6B,0x33,
	0x6C,0x51,  
	0x6D,0x68,
	0x6E,0xC4,  
	0x77,0x18, 
	0x80,0x00,
	0x8F,0x8A,  
	0x90,0x01,  
	0xB0,0x06,
	0xB1,0x05,
	0xB2,0x50,
	0xB3,0x0A,
	0xB4,0xD9,
	0xB5,0x20,
	0xB8,0x04,
	0xB9,0xAE,
	0xA1,0x00,    
	0xD0,0xC1,    
	0xDD,0x13,   
	0xEA,0x05,   //Bit[0]=1'b1, Non-Continuous Mode
	0xEC,0x03,
	0xED,0x00,
	0x9A,0x01,  
    0xff,0xff,
};

const _Sensor_CCM sv9598_ccm_init = {
    // 5000k gamma2.2
    480,  -95,  -64,
   -208,  456, -200,
    -16, -105,  520,
      0,    0,    0,
};

const _Sensor_BLC sv9598_blc_init =
{
    256, 256, 256, 256,
};

const _Sensor_AWB sv9598_awb_init = 
{
    .default_gain   = {427,256,256,447},
    .awb_min_gain   = {260,256,256,360},
    .awb_max_gain   = {551,256,256,768},
 
    .coarse_constraint = {
        .coarse_min_bg =  60,
        .coarse_lb_bg  = 110,
        .coarse_rt_bg  = 120,
        .coarse_max_bg = 200,
        .coarse_min_rg = 100,
        .coarse_lb_rg  = 160,
        .coarse_rt_rg  = 160,
        .coarse_max_rg = 270,   
    },

    .constraint = {
	    .section_num = 4,
	    .color_temp = {6500, 5000, 4000, 2856, 0, 0, 0, 0},
	    .sec_line_slope = {1.08194, 1.15231, 1.23336, 1.91622, 0.00000, 0.00000, 0.00000, 0.00000},
	    .sec_line_offset = {-5.79396, -47.53352, -90.15641, -292.44451, 0.00000, 0.00000, 0.00000, 0.00000},
	    .sec_line_sqrtk2add1 = {0.67875, 0.65543, 0.62979, 0.46265, 0.00000, 0.00000, 0.00000, 0.00000},
	    .center_line_slope = {-1.24897, -0.68832, -0.49319},
	    .center_line_offset = {311.47437, 227.71198, 195.41089},
	    .lower_line_slope = {-1.93149, -1.16951, -0.48092},
	    .lower_line_offset = {385.85931, 278.77203, 173.04832},
	    .upper_line_slope = {-0.81472, -0.52933, -0.40626},
	    .upper_line_offset = {272.37680, 225.96126, 203.89114},
	    .corner_limit = {118.50169, 117.20277, 145.33812, 154.13153, 201.83589, 69.19538, 212.42921, 118.67992},
	    .cct_prj_lower_thr = {2, 2, 4, 2, 0, 0, 0},
	    .cct_prj_upper_thr = {4, 4, 4, 4, 0, 0, 0},
    },
};

const _Sensor_AE sv9598_ae_init = 
{
//    .max_frame_length      = 2160,               //default value, Automatically read the frame length
//    .curr_fps              = (uint32)(15*256),   //default value, During initialization, calculate the frame rate
//    .default_exposure_line = 2150,               //default value, Equal to max_frame_length - min_frame_vb
//    .max_exposure_line     = 2150,               //default value, Equal to max_frame_length - min_frame_vb
//    .to_day_bv             = 1528,               //not use
//    .to_night_bv           = 369,                //not use

    .min_frame_vb          = 16,
    .max_analog_gain       = (16<<8),
    .min_analog_gain       = 1<<8,
    .min_exposure_line     = 16,
    .row_time_us           = 52.43,
    .expo_frame_interval   = 2,    
    .dark_scene_target_lut = {50, 55},
    .dark_scene_bv_lut     = {47, 363},
    .hs_scene_limit_lut    = {55, 75},
    .hs_scene_bv_lut       = {363, 3022},
    .lowlight_lsb_bv_lut   = {47, 94, 195, 381, 781, 1636, 3225, 1e30},
    .lowlight_lsb_gain_lut = {16, 16,  16,  16,  16,   16,   16,   16},  // u7.4
};

const _Sensor_DPC sv9598_dpc_init = 
{
    .static_psram_addr      = (uint32)0,
    .white_threshold        = 115,
    .black_threshold        = 115,
    .white_threshold_min    = 30,
    .black_threshold_min    = 30,
    .sensitivity_value      = 128,
    .dynamic_white_strength = 4,
    .dynamic_black_strength = 4,
};

const _Sensor_GAMMA_BV sv9598_gamma_map = 
{
    .adj_by_bv = 1,

    .bv = {
        29491, 3534, 1599, 347, 222, 115, 57, 34,
    },

    .y_alpha = {
        255,  255, 192, 192, 128, 128, 64, 64,                         
    },

    .rgb_alpha = {
        255,  255, 192, 192, 128, 128, 64, 64,     
    },
};

const _Sensor_CSC sv9598_csc_init = 
{
    .rgb2yuv_gamut         = ISP_YUV_GAMUT_BT709,
    .rgb2yuv_range         = ISP_YUV_RANGE_NARROW,
    .yuv2rgb_in_gamut      = ISP_YUV_GAMUT_BT709,
    .yuv2rgb_in_range      = ISP_YUV_RANGE_NARROW,
    .yuv2rgb_out_gamut     = ISP_YUV_GAMUT_BT709,
    .yuv2rgb_out_range     = ISP_YUV_RANGE_NARROW,
    .y_gamma_alpha         = 0xff,
    .rgb_gamma_alpha       = 0xff,
    .gamma_alpha_map       = (void *)&sv9598_gamma_map,
};

const _Sensor_GIC sv9598_gic_init = 
{
    .w_thres  = 14,
    .w_slope  = 16,
    .w_str    = 127,
    .mu_thres = 5,
    .mu_slope = 16,
};

const _Sensor_CSUPP sv9598_csupp_init = {
// uint8  U_luma_thr_lo, U_luma_slop_lo, U_luma_shfb_lo, U_luma_gmin_lo,
// uint8  U_luma_thr_hi, U_luma_slop_hi, U_luma_shfb_hi, U_luma_gmin_hi,
// uint8  V_luma_thr_lo, V_luma_slop_lo, V_luma_shfb_lo, V_luma_gmin_lo,
// uint8  V_luma_thr_hi, V_luma_slop_hi, V_luma_shfb_hi, V_luma_gmin_hi,
// uint8  chroma_thr_lo, chroma_slop_lo, chroma_shfb_lo, chroma_gmin_lo,
     31,   4,   0,   0,
    209,   4,   0,   0,
     31,   4,   0,   0,
    209,   4,   0,   0,
     31,   4,   0,   0,
};

const _Sensor_SHARP sv9598_sharp_init = {
    .filt_alpha      = 128,
    .shrink_thr      = 0  ,
    .filt_clip_hi    = 127,
    .filt_clip_lo    = 127,
    .sp_thr2 		 = 10 ,
    .sp_thr1 	 	 = 5  ,
    .enha_clip_hi 	 = 127,
    .enha_clip_lo	 = 127, 
    .e1				 = 5 ,
	.e2				 = 10,
	.e3				 = 15,	
    .k0				 = 0,
	.k1				 = 128,
	.k2				 = 128,
	.k3				 = 128,  
    .y1				 = 0,
	.y2				 = 20,
	.y3				 = 40,
    .filt_w11		 = 7,
	.filt_w12        = 9,
	.filt_w13        = 10,
    .filt_w21        = 9,
	.filt_w22        = 12,
	.filt_w23        = 13,
    .filt_w31        = 10,
	.filt_w32        = 13,
	.filt_w33        = 16,
    .filt_type       = 1,
    .filt_sbit       = 8,
    .lpf_scale		 = 1,
    .strength_lut    = { 64, 128},
    .strength_bv_lut = {369,1528},
};

const _Sensor_YUVNR sv9598_yuvnr_init = {
	.y_thr_tal0 = 0,
	.y_thr_tal1 = 0,
	.y_thr_tal2 = 0,
	.y_thr_tal3 = 0,
	.y_thr_tal4 = 0,
	.y_thr_tal5 = 0,
	.y_thr_tal6 = 0,
	.y_thr_tal7 = 0,
	.y_alfa     = 0,
	.c_alfa     = 0,
	.y_win_size = 0,
};

const _Sensor_COLENH_BV sv9598_ce_map[BV2COLENH_ARRAY_NUM] = {
    {.bv = 29491, .hue = 0, .luma = 50, .contrast = 56, .saturation = 57},
    {.bv =  3534, .hue = 0, .luma = 50, .contrast = 56, .saturation = 57},
    {.bv =  1599, .hue = 0, .luma = 50, .contrast = 56, .saturation = 57},
    {.bv =   347, .hue = 0, .luma = 50, .contrast = 56, .saturation = 50},
    {.bv =   222, .hue = 0, .luma = 50, .contrast = 56, .saturation = 50},
    {.bv =   115, .hue = 0, .luma = 50, .contrast = 56, .saturation = 50},
    {.bv =    57, .hue = 0, .luma = 50, .contrast = 56, .saturation = 50},
    {.bv =    34, .hue = 0, .luma = 50, .contrast = 56, .saturation = 50},
};

const _Sensor_COLENH sv9598_colenh_init = {
    .yuv_range     = 0,    // 0: narrow range, 1: full range
    .luma          = 50,   // range: 0 ~ 100
    .contrast      = 56,   // range: 0 ~ 100
    .saturation    = 55,   // range: 0 ~ 100
    .hue           = 0,    // range: -180 ~ 180
    .ce_in_ofs_y   = 128,
    .ce_in_ofs_cb  = 128,
    .ce_in_ofs_cr  = 128, // range: -128 ~ 128
    .ce_out_ofs_y  = 128, 
    .ce_out_ofs_cb = 128, 
    .ce_out_ofs_cr = 128, // range: -128 ~ 128
    .adj_by_bv_en  = 1,
    .bv2colenh_map = (void *)sv9598_ce_map,
};


const _Sensor_BV2NR sv9598_bv2nr_init[BV2RAWNR_ARRAY_NUM] = {
    //           ev, bnr_range_weight_index, bnr_invksigma, bnr_intensity_threshold, yuvnr_idx, csupp_idx
    {    29491,                     6 ,           511,                      63,         0,         0,             0,             0},    // 320lux
    {     3534,                     8 ,           460,                      63,         0,         0,             1,             1},    // 40lux
    {     1599,                     8 ,           350,                      63,         1,         0,             1,             1},    // 20lux
    {      791,                     16,           271,                      63,         1,         1,             2,             1},    // 10lux
    {      222,                     16,           165,                      63,         2,         1,             2,             1},    // 5p03lux
    {      115,                     16,           135,                      63,         2,         1,             2,             1},    // 2p5lux
    {       57,                     20,           101,                      63,         3,         1,             2,             1},    // 1p25lux
    {       34,                     24,            62,                      63,         4,         2,             2,             1},    // 0p62lux
    {       26,                     26,            50,                      63,         4,         2,             2,             1},    // 0p31lux
    {       21,                     28,            40,                      63,         5,         2,             2,             1},    // 0p1lux
    {       16,                     31,            25,                      63,         5,         2,             2,             1},    // 0p01lux
};

const uint32 sv9598_lsc_tbl[] = {
//R channel
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
//GR channel
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
//GB channel
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
//B channel
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,0x00040100,
};

const _Sensor_LSC          sv9598_lsc_init = {
    .p_lsc_tbl = (uint32 *)sv9598_lsc_tbl,
};

const _Sensor_LHS sv9598_lhs_map[9] = {
    // region defination: lower -> center -> upper(direction: anticlockwise)
    // region_lower, region_center, region_upper, hue adjust value, saturation adjust value
    //   (9 bits)      (9 bits)       (9 bits)          (9 bits)           (8 bits)
    {            24,            52,           80,                0,                       0},  // magenta,          range: 28
    {            80,           109,          138,                0,                       0},  // red,              range: 29
    {           140,           171,          202,               +0,                     +00},  // yellow,           range: 31
    {           204,           232,          260,              + 0,                       0},  // green,            range: 28
    {           261,           289,          317,                0,                       0},  // cyan,             range: 28
    {           320,           351,           22,                0,                       0},  // blue,             range: 31
    {           109,           132,          156,                0,                       0},  // skin enhance,     range:
    {           160,           203,          247,               +00,                      0},  // green enhance(plants),    range:
    {           296,           318,          340,                0,                       00}   // blue enhance,     range:
};


// 预设的Gamma曲线和对应的BV值
const _Sensor_YGAMMA sv9598_ygamma_tbl[NUM_CURVES] = {
    {
     .bv = 200,
     .packed_lut = {
        0x01002000, 0x02006010, 0x0300A020, 0x0400E030, 0x05012040, 0x06016050, 0x0701A060, 0x0801E070, 
        0x09022080, 0x0A026090, 0x0B02A0A0, 0x0C02E0B0, 0x0D0320C0, 0x0E0360D0, 0x0F03A0E0, 0x1003E0F0, 
        0x11042100, 0x12046110, 0x1304A120, 0x1404E130, 0x15052140, 0x16056150, 0x1705A160, 0x1805E170, 
        0x19062180, 0x1A066190, 0x1B06A1A0, 0x1C06E1B0, 0x1D0721C0, 0x1E0761D0, 0x1F07A1E0, 0x2007E1F0, 
        0x21082200, 0x22086210, 0x2308A220, 0x2408E230, 0x25092240, 0x26096250, 0x2709A260, 0x2809E270, 
        0x290A2280, 0x2A0A6290, 0x2B0AA2A0, 0x2C0AE2B0, 0x2D0B22C0, 0x2E0B62D0, 0x2F0BA2E0, 0x300BE2F0, 
        0x310C2300, 0x320C6310, 0x330CA320, 0x340CE330, 0x350D2340, 0x360D6350, 0x370DA360, 0x380DE370, 
        0x390E2380, 0x3A0E6390, 0x3B0EA3A0, 0x3C0EE3B0, 0x3D0F23C0, 0x3E0F63D0, 0x3F0FA3E0, 0x3FFFE3F0,}},
    {
     .bv = 500,
     .packed_lut = {
        0x01002000, 0x02006010, 0x0300A020, 0x0400E030, 0x05012040, 0x06016050, 0x0701A060, 0x0801E070, 
        0x09022080, 0x0A026090, 0x0B02A0A0, 0x0C02E0B0, 0x0D0320C0, 0x0E0360D0, 0x0F03A0E0, 0x1003E0F0, 
        0x11042100, 0x12046110, 0x1304A120, 0x1404E130, 0x15052140, 0x16056150, 0x1705A160, 0x1805E170, 
        0x19062180, 0x1A066190, 0x1B06A1A0, 0x1C06E1B0, 0x1D0721C0, 0x1E0761D0, 0x1F07A1E0, 0x2007E1F0, 
        0x21082200, 0x22086210, 0x2308A220, 0x2408E230, 0x25092240, 0x26096250, 0x2709A260, 0x2809E270, 
        0x290A2280, 0x2A0A6290, 0x2B0AA2A0, 0x2C0AE2B0, 0x2D0B22C0, 0x2E0B62D0, 0x2F0BA2E0, 0x300BE2F0, 
        0x310C2300, 0x320C6310, 0x330CA320, 0x340CE330, 0x350D2340, 0x360D6350, 0x370DA360, 0x380DE370, 
        0x390E2380, 0x3A0E6390, 0x3B0EA3A0, 0x3C0EE3B0, 0x3D0F23C0, 0x3E0F63D0, 0x3F0FA3E0, 0x3FFFE3F0,}},
    {
     .bv = 1000,
     .packed_lut = {
        0x01002000, 0x02006010, 0x0300A020, 0x0400E030, 0x05012040, 0x06016050, 0x0701A060, 0x0801E070, 
        0x09022080, 0x0A026090, 0x0B02A0A0, 0x0C02E0B0, 0x0D0320C0, 0x0E0360D0, 0x0F03A0E0, 0x1003E0F0, 
        0x11042100, 0x12046110, 0x1304A120, 0x1404E130, 0x15052140, 0x16056150, 0x1705A160, 0x1805E170, 
        0x19062180, 0x1A066190, 0x1B06A1A0, 0x1C06E1B0, 0x1D0721C0, 0x1E0761D0, 0x1F07A1E0, 0x2007E1F0, 
        0x21082200, 0x22086210, 0x2308A220, 0x2408E230, 0x25092240, 0x26096250, 0x2709A260, 0x2809E270, 
        0x290A2280, 0x2A0A6290, 0x2B0AA2A0, 0x2C0AE2B0, 0x2D0B22C0, 0x2E0B62D0, 0x2F0BA2E0, 0x300BE2F0, 
        0x310C2300, 0x320C6310, 0x330CA320, 0x340CE330, 0x350D2340, 0x360D6350, 0x370DA360, 0x380DE370, 
        0x390E2380, 0x3A0E6390, 0x3B0EA3A0, 0x3C0EE3B0, 0x3D0F23C0, 0x3E0F63D0, 0x3F0FA3E0, 0x3FFFE3F0,}},
    {
     .bv = 1500,
     .packed_lut = {
        0x01002000, 0x02006010, 0x0300A020, 0x0400E030, 0x05012040, 0x06016050, 0x0701A060, 0x0801E070, 
        0x09022080, 0x0A026090, 0x0B02A0A0, 0x0C02E0B0, 0x0D0320C0, 0x0E0360D0, 0x0F03A0E0, 0x1003E0F0, 
        0x11042100, 0x12046110, 0x1304A120, 0x1404E130, 0x15052140, 0x16056150, 0x1705A160, 0x1805E170, 
        0x19062180, 0x1A066190, 0x1B06A1A0, 0x1C06E1B0, 0x1D0721C0, 0x1E0761D0, 0x1F07A1E0, 0x2007E1F0, 
        0x21082200, 0x22086210, 0x2308A220, 0x2408E230, 0x25092240, 0x26096250, 0x2709A260, 0x2809E270, 
        0x290A2280, 0x2A0A6290, 0x2B0AA2A0, 0x2C0AE2B0, 0x2D0B22C0, 0x2E0B62D0, 0x2F0BA2E0, 0x300BE2F0, 
        0x310C2300, 0x320C6310, 0x330CA320, 0x340CE330, 0x350D2340, 0x360D6350, 0x370DA360, 0x380DE370, 
        0x390E2380, 0x3A0E6390, 0x3B0EA3A0, 0x3C0EE3B0, 0x3D0F23C0, 0x3E0F63D0, 0x3F0FA3E0, 0x3FFFE3F0, }},
    {// 线性曲线，BV=500
     .bv = 2000,
     .packed_lut = {
        0x01002000, 0x02006010, 0x0300A020, 0x0400E030, 0x05012040, 0x06016050, 0x0701A060, 0x0801E070, 
        0x09022080, 0x0A026090, 0x0B02A0A0, 0x0C02E0B0, 0x0D0320C0, 0x0E0360D0, 0x0F03A0E0, 0x1003E0F0, 
        0x11042100, 0x12046110, 0x1304A120, 0x1404E130, 0x15052140, 0x16056150, 0x1705A160, 0x1805E170, 
        0x19062180, 0x1A066190, 0x1B06A1A0, 0x1C06E1B0, 0x1D0721C0, 0x1E0761D0, 0x1F07A1E0, 0x2007E1F0, 
        0x21082200, 0x22086210, 0x2308A220, 0x2408E230, 0x25092240, 0x26096250, 0x2709A260, 0x2809E270, 
        0x290A2280, 0x2A0A6290, 0x2B0AA2A0, 0x2C0AE2B0, 0x2D0B22C0, 0x2E0B62D0, 0x2F0BA2E0, 0x300BE2F0, 
        0x310C2300, 0x320C6310, 0x330CA320, 0x340CE330, 0x350D2340, 0x360D6350, 0x370DA360, 0x380DE370, 
        0x390E2380, 0x3A0E6390, 0x3B0EA3A0, 0x3C0EE3B0, 0x3D0F23C0, 0x3E0F63D0, 0x3F0FA3E0, 0x3FFFE3F0,}}
};





const _Sensor_WDR sv9598_wdr_init = {
    .wdr_bv           = {791, 1599, 3534,  7000, 10000, 14000, 28000, 56000},
    .max_ns_slope     = {1.0,  1.0,  1.0,   1.0,  1.25,   1.5,   2.0,   3.0},
    .max_shadow_slope = {1.0,  1.0,  1.0,   1.0,   1.0,  1.25,   1.5,   1.5},
};

void sv9598_ae_adjust(struct isp_exposure_opt *p_cfg)
{

    uint32 index = 0;
    uint32 gain  = p_cfg->analog_gain;      /* 256 = 1x, 范围 256 ~ 4096 */
    uint32 gain_reg;
    uint8 *addr  = (uint8 *)p_cfg->data.addr;

    /* 0x21: Gain = 0x21[7:4] + 0x21[3:0]/16, step = 1/16
     * ISP 单位 256 = 1x, 故 reg = gain / 16 = gain >> 4
     * 1x -> 0x10, 16x -> 0x100 (溢出), 饱和到 0xFF */
    if (gain < 256u) {
        gain = 256u;
    } else if (gain > 4096u) {
        gain = 4096u;
    }

    gain_reg = gain >> 4;                   /* 整数截断,误差 < 1/16 档 */
    if (gain_reg > 0xFFu) {
        gain_reg = 0xFFu;                   /* 0xFF = 15.9375x, 寄存器上限 */
    }

    addr[index++] = 0x21;
    addr[index++] = (uint8)gain_reg;

    /* 先写高字节再写低字节:低字节写完后得到完整 16bit 曝光值 */
    addr[index++] = 0x23;
    addr[index++] = (uint8)(p_cfg->exposure_line >> 8);
    addr[index++] = 0x22;
    addr[index++] = (uint8)(p_cfg->exposure_line & 0xff);

    p_cfg->data.size = index;               /* 6 字节 */
    p_cfg->cmd_len   = 1 + 1;               /* 1 字节寄存器地址 + 1 字节数据 */
}

void sv9598_img_opt(struct isp_sensor_opt *p_opt)
{
    uint8 *addr  = (uint8 *)p_opt->data.addr;
    uint8 index  = 0;
    uint8 mode   = (uint8)((p_opt->mirror_en << 1) | p_opt->reverse_en ); /* 10=Vflip, 01=Hflip */

    /* 0x20[6:5]: flip ctrl, 0x81 是默认值,保留 bit7 / bit0 */
    addr[index++] = 0x20;
    addr[index++] = (uint8)(0x81 | ((mode & 0x03) << 5));

    p_opt->data.size = index;
    p_opt->cmd_len   = 2;   /* 1 字节地址 + 1 字节数据 */
}

void sv9598_fps_opt(struct isp_sensor_opt *p_opt)
{
    uint8  *addr        = (uint8 *)p_opt->data.addr;
    uint8  index        = 0;
    /* 0x25 = VTL_H, 0x24 = VTL_L;先写高字节,低字节落地时 16bit 值同时生效 */
    addr[index++]       = 0x25;
    addr[index++]       = p_opt->curr_length >> 8;
    addr[index++]       = 0x24;
    addr[index++]       = p_opt->curr_length & 0xff;
    p_opt->data.size    = index;
    p_opt->cmd_len      = 2;
}

const _Sensor_ISP_Init sv9598_isp_init = 
{
    .type         = ISP_INPUT_DAT_SRC_MIPI0,
    .pixel_h      = 720,
    .pixel_w      = 1280,
    .mirror       = 1,
    .reverse      = 1,
    .bayer_patten = ISP_BAYER_FORMAT_RGGB,
    .input_format = ISP_INPUT_DAT_FORMAT_RAW10,
    .adjust_func  = (isp_ae_func     )sv9598_ae_adjust,
    .p_blc        = (_Sensor_BLC    *)&sv9598_blc_init,
    .p_ccm        = (_Sensor_CCM    *)&sv9598_ccm_init,
    .p_awb        = (_Sensor_AWB    *)&sv9598_awb_init,
    .p_ae         = (_Sensor_AE     *)&sv9598_ae_init,
	.p_dpc        = (_Sensor_DPC    *)&sv9598_dpc_init,
	.p_csc        = (_Sensor_CSC    *)&sv9598_csc_init,
	.p_gic        = (_Sensor_GIC    *)&sv9598_gic_init,
    .p_csupp      = (_Sensor_CSUPP  *)&sv9598_csupp_init,
    .p_sharp      = (_Sensor_SHARP  *)&sv9598_sharp_init,
    .p_yuvnr      = (_Sensor_YUVNR  *)&sv9598_yuvnr_init,    
    .p_colenh     = (_Sensor_COLENH *)&sv9598_colenh_init,	
    .p_bv2nr      = (_Sensor_BV2NR  *)sv9598_bv2nr_init,
    .p_lsc        = (_Sensor_LSC    *)&sv9598_lsc_init,
	.p_lhs        = (_Sensor_LHS    *)sv9598_lhs_map,
	.p_ygamma     = (_Sensor_YGAMMA *)sv9598_ygamma_tbl,
	.p_wdr        = (_Sensor_WDR    *)&sv9598_wdr_init,
    .img_opt      = (sensor_img_opt  )sv9598_img_opt,
    .fps_opt      = (sensor_fps_opt  )sv9598_fps_opt,
};

/* Power-on sequence of this sensor: signal, level, delay(ms) */
static const pwr_step_t sv9598_pwr[] =
{
    { PWR_PDN, 0,  20 },
    { PWR_PDN, 1,  200 },
    PWR_END,
};

SENSOR_OP_SECTION const _Sensor_Adpt_ sv9598_cmd = 
{
	.pixelw = 1280,
	.pixelh = 720,
    .pwr    = sv9598_pwr,
	.init = (uint8 *)SV9598InitTable,
    .vts_reg = {0x25,0x24},
    .vts_reg_num = 2,
    .mipi_lane_num = 1,
    .sensor_isp = (_Sensor_ISP_Init *)&sv9598_isp_init,
};

const _Sensor_Ident_ sv9598_init =
{
	.id 		= 0x98,
	.w_cmd 		= 0x6C,//ID_SEL : GND
	.r_cmd 		= 0x6D,
//	.w_cmd 		= 0x2C,//ID_SEL : VCC
//	.r_cmd 		= 0x2C,
	.addr_num 	= 0x01,
	.data_num 	= 0x01,
	.id_reg 	= 0x1e,
};
#endif

