/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Additional terms under GPLv3 section 7: see LICENSE. */
/* The integer gain: against double precision, saturation, unity. */
#include "audio/gain.h"
#include "audio/pcm.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "test_util.h"

/* 32 bits to 16 with dither (a DAC that takes 16 bits only, Bluetooth): a
 * sample already 16 bits goes through as it is; a level between two steps
 * comes out right on average (cut off, a quarter step was 0 for ever); never
 * more than a step off; full scale clips, never wraps. */
static void dither_checks(void)
{
    uint32_t rng = 1;
    int same = 1;
    for (int v = -32768; v < 32768; v += 7) same &= pcm_to16_dither((int32_t)((uint32_t)v << 16), &rng) == v;
    CHECK(same);
    for (int k = 1; k < 4; k++) {
        double sum = 0;
        int worst = 0;
        for (int i = 0; i < 100000; i++) {
            int o = pcm_to16_dither(1000 << 16 | k << 14, &rng);           /* 1000 and k quarters of a step */
            sum += o;
            if (abs(o - 1000) > worst) worst = abs(o - 1000);
        }
        CHECKF(fabs(sum / 100000 - (1000 + k / 4.0)) < 0.01 && worst <= 2, "dither of %d.%02d: mean %.3f, %d steps off",
               1000, k * 25, sum / 100000, worst);
    }
    CHECK(pcm_to16_dither(INT32_MAX, &rng) == 32767 && pcm_to16_dither(INT32_MIN, &rng) == -32768);
    CHECK(pcm_to16_dither(INT32_MAX - 0x7fff, &rng) >= 32766);
}

int main(void)
{
    dither_checks();
    enum { N = 100000 };
    static int32_t s[N], o[N];
    srand(7);
    for (int i = 0; i < N; i++) o[i] = (int32_t)(((uint32_t)rand() << 17) ^ ((uint32_t)rand() << 2) ^ (uint32_t)rand());
    const double gains[] = {0.5, 0.0316227766, 0.891250938, 1.0, 1.258925412, 3.16227766};   /* -30 .. +10 dB */
    for (size_t g = 0; g < sizeof gains / sizeof gains[0]; g++) {
        for (int i = 0; i < N; i++) s[i] = o[i];
        gain_run(s, N, gain_q28(gains[g]));
        double worst = 0;
        long clipped = 0;
        for (int i = 0; i < N; i++) {
            double want = o[i] * gains[g];
            if (want >= 2147483647.0 || want <= -2147483648.0) {
                clipped++;
                CHECKF(s[i] == (want > 0 ? INT32_MAX : INT32_MIN), "gain %.3f: %d clipped to %d", gains[g], o[i], s[i]);
                continue;
            }
            /* the product's rounding (half a step), plus the gain's own: Q28 holds it to
             * 2^-29, which moves a sample by up to |input| * 2^-29 (a level change of
             * at most 0.0000005 dB at -30 dB) */
            double err = fabs(s[i] - want), allow = 0.5 + fabs((double)o[i]) * ldexp(1.0, -29) + 1e-6;
            if (err > worst) worst = err;
            CHECKF(err <= allow, "gain %.6f: %d -> %d, want %.1f", gains[g], o[i], s[i], want);
        }
        printf("gain %8.5f: worst error %.2f of a 32-bit step, %ld clipped\n", gains[g], worst, clipped);
    }
    for (int i = 0; i < N; i++) s[i] = o[i];
    gain_run(s, N, gain_q28(1.0));
    int same = 1;
    for (int i = 0; i < N; i++) same &= s[i] == o[i];
    CHECKF(same, "unity isn't bit for bit");

    /* the balance: each channel its own gain, the left untouched */
    for (int i = 0; i < N; i++) s[i] = o[i];
    gain_run2(s, N / 2, gain_q28(1.0), gain_q28(0.5));
    int left = 1, right = 1;
    for (int i = 0; i + 1 < N; i += 2) {
        left &= s[i] == o[i];
        right &= fabs(s[i + 1] - o[i + 1] * 0.5) <= 0.5 + 1e-6;
    }
    CHECKF(left && right, "balance: left %d, right %d", left, right);
    return t_result();
}
