/*
 *  Copyright (c) 2012 The WebRTC project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

#ifndef AECM_REAL_FFT_KISS_H_
#define AECM_REAL_FFT_KISS_H_

#include <stdint.h>


struct RealFFT;

#ifdef __cplusplus
extern "C" {
#endif

struct RealFFT *WebRtcSpl_CreateRealFFTKiss(int order);
void WebRtcSpl_FreeRealFFTKiss(struct RealFFT *self);
int WebRtcSpl_RealForwardFFTKiss(struct RealFFT *self,
                                 const int16_t *real_data_in,
                                 int16_t *complex_data_out);
int WebRtcSpl_RealInverseFFTKiss(struct RealFFT *self,
                                 const int16_t *complex_data_in,
                                 int16_t *real_data_out);

#ifdef __cplusplus
}
#endif

#endif  // AECM_REAL_FFT_KISS_H_
