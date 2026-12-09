/* SPDX-License-Identifier: MPL-2.0 */
#pragma once
#include <stdint.h>
#define SMP_RATE 22050u
#define SMP_N 8u
typedef struct { const int16_t *data; uint32_t len; const char *name; } smp_t;
extern const smp_t SMP[SMP_N];
