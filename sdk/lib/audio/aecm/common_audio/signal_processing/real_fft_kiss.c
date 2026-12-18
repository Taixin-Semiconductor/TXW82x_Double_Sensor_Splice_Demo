/*
 *  Copyright (c) 2012 The WebRTC project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

#include "real_fft_kiss.h"

#include <stdlib.h>
#include <string.h>

#define KISS_FIXED_POINT 16
#include "../kissfft/kiss_fft.h"
#include "../kissfft/kiss_fftr.h"
#include "real_fft_kiss.h"
#include "real_fft.h"

struct RealFFT {
    int order;
    int nfft;
    kiss_fftr_cfg forward_cfg;
    kiss_fftr_cfg inverse_cfg;
};

static int16_t SaturateToInt16(int32_t value) {
    if (value > 32767) {
        return 32767;
    }
    if (value < -32768) {
        return -32768;
    }
    return (int16_t)value;
}

struct RealFFT *WebRtcSpl_CreateRealFFTKiss(int order) {
    struct RealFFT *self = NULL;

    if (order > kMaxFFTOrder || order < 0) {
        return NULL;
    }

    self = (struct RealFFT *)malloc(sizeof(struct RealFFT));
    if (self == NULL) {
        return NULL;
    }

    self->order = order;
    self->nfft = 1 << order;
    self->forward_cfg = NULL;
    self->inverse_cfg = NULL;

    if (self->nfft > 1) {
        self->forward_cfg = kiss_fftr_alloc(self->nfft, 0, NULL, NULL);
        self->inverse_cfg = kiss_fftr_alloc(self->nfft, 1, NULL, NULL);
        if (self->forward_cfg == NULL || self->inverse_cfg == NULL) {
            if (self->forward_cfg != NULL) {
                kiss_fftr_free(self->forward_cfg);
            }
            if (self->inverse_cfg != NULL) {
                kiss_fftr_free(self->inverse_cfg);
            }
            free(self);
            return NULL;
        }
    }

    return self;
}

void WebRtcSpl_FreeRealFFTKiss(struct RealFFT *self) {
    if (self != NULL) {
        if (self->forward_cfg != NULL) {
            kiss_fftr_free(self->forward_cfg);
        }
        if (self->inverse_cfg != NULL) {
            kiss_fftr_free(self->inverse_cfg);
        }
        free(self);
    }
}

int WebRtcSpl_RealForwardFFTKiss(struct RealFFT *self,
                                 const int16_t *real_data_in,
                                 int16_t *complex_data_out) {
    int i = 0;
    int n = 0;
    kiss_fft_scalar time_buffer[1 << kMaxFFTOrder];
    kiss_fft_cpx freq_buffer[(1 << kMaxFFTOrder) / 2 + 1];

    if (self == NULL || real_data_in == NULL || complex_data_out == NULL) {
        return -1;
    }

    n = self->nfft;
    if (n == 1) {
        complex_data_out[0] = real_data_in[0];
        complex_data_out[1] = 0;
        complex_data_out[2] = 0;
        return 0;
    }

    for (i = 0; i < n; ++i) {
        time_buffer[i] = (kiss_fft_scalar)real_data_in[i];
    }

    kiss_fftr(self->forward_cfg, time_buffer, freq_buffer);

    complex_data_out[0] = SaturateToInt16((int32_t)freq_buffer[0].r);
    complex_data_out[1] = 0;
    for (i = 1; i < n / 2; ++i) {
        complex_data_out[2 * i] = SaturateToInt16((int32_t)freq_buffer[i].r);
        complex_data_out[2 * i + 1] = SaturateToInt16((int32_t)freq_buffer[i].i);
    }
    complex_data_out[n] = SaturateToInt16((int32_t)freq_buffer[n / 2].r);
    complex_data_out[n + 1] = 0;

    return 0;
}

int WebRtcSpl_RealInverseFFTKiss(struct RealFFT *self,
                                 const int16_t *complex_data_in,
                                 int16_t *real_data_out) {
    int i = 0;
    int n = 0;
    kiss_fft_scalar time_buffer[1 << kMaxFFTOrder];
    kiss_fft_cpx freq_buffer[(1 << kMaxFFTOrder) / 2 + 1];

    if (self == NULL || complex_data_in == NULL || real_data_out == NULL) {
        return -1;
    }

    n = self->nfft;
    if (n == 1) {
        real_data_out[0] = complex_data_in[0];
        return 0;
    }

    freq_buffer[0].r = (kiss_fft_scalar)complex_data_in[0];
    freq_buffer[0].i = 0;
    for (i = 1; i < n / 2; ++i) {
        freq_buffer[i].r = (kiss_fft_scalar)complex_data_in[2 * i];
        freq_buffer[i].i = (kiss_fft_scalar)complex_data_in[2 * i + 1];
    }
    freq_buffer[n / 2].r = (kiss_fft_scalar)complex_data_in[n];
    freq_buffer[n / 2].i = 0;

    kiss_fftri(self->inverse_cfg, freq_buffer, time_buffer);

    for (i = 0; i < n; ++i) {
        real_data_out[i] = SaturateToInt16((int32_t)time_buffer[i]);
    }

    return self->order;
}
