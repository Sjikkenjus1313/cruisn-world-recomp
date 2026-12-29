/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Cruis'n World Recomp — In-process Mupen64Plus RSP-HLE Audio ABI1 Adapter */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "hle_external.h"
#include "hle_internal.h"
#include "memory.h"
#include "ucodes.h"

static uint32_t s_dmem[0x1000 / 4];
static unsigned int s_done_bits = 0;
static unsigned int s_warn_count = 0;

void HleWarnMessage(void* user, const char* fmt, ...) {
    (void)user;
    if (s_warn_count < 16) {
        va_list ap;
        va_start(ap, fmt);
        fprintf(stderr, "[RSP-HLE Audio Warn] ");
        vfprintf(stderr, fmt, ap);
        fputc('\n', stderr);
        fflush(stderr);
        va_end(ap);
    }
    ++s_warn_count;
}

void rsp_break(struct hle_t* hle, unsigned int setbits) {
    (void)hle;
    s_done_bits |= setbits;
}

int cw_rsp_audio_process(uint8_t* rdram, uint32_t dl_phys, uint32_t dl_size) {
    if (!rdram || dl_size == 0 || dl_size > 0x10000u || (dl_phys & 7u) != 0) {
        return -1;
    }
    if ((dl_phys + dl_size) > 0x00800000u) {
        return -2;
    }

    s_done_bits = 0;
    memset(s_dmem, 0, sizeof(s_dmem));

    struct hle_t hle;
    memset(&hle, 0, sizeof(hle));
    hle.dram = rdram;
    hle.dmem = (unsigned char*)s_dmem;
    hle.hle_aud = 1;

    s_dmem[TASK_DATA_PTR / 4]  = dl_phys;
    s_dmem[TASK_DATA_SIZE / 4] = dl_size;

    alist_process_audio(&hle);
    return (s_done_bits & SP_STATUS_TASKDONE) ? 0 : -3;
}
