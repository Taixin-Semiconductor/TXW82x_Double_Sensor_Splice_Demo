#ifndef _AEC_PROCESS_H_
#define _AEC_PROCESS_H_

#include "../modules/audio_processing/aecm/echo_control_mobile.h"

extern void *aecmInst;

int aecm_init(uint32_t sampleRate, int16_t nMode);
int aecm_push_farbuf(int16_t *data, unsigned int samplesCount, uint32_t sampleRate);
int aecm_process(int16_t *near_frame, uint32_t inSampleCount, int16_t msInSndCardBuf, uint32_t sampleRate);
int aecm_deinit(void);

#endif
